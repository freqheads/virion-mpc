#define VIRION_ADAPTER_TEST
#include "../mpc/Virion/src/Virion.cpp"
#include <filesystem>
#include <iostream>
#include <sstream>

namespace {
using namespace virion_adaptive_plot;
using namespace std::chrono_literals;
void check(bool condition,const char* message) {
    if(!condition){std::cerr<<"FAIL: "<<message<<'\n';std::exit(1);}
}

constexpr size_t scopeChunks=virion_plot_paths::scopeChunks;
constexpr size_t tableChunks=virion_plot_paths::tableChunks;
constexpr int scopeParameter(int osc,bool main,size_t chunk) {
    return virion_plot_paths::parameterAt(virion_plot_paths::scopeSlot(osc,main,chunk));
}

inline constexpr auto scopeAddresses=[] {
    std::array<int16_t,kParamCount> result{};
    for(auto& address:result)address=-1;
    for(int osc=0;osc<3;++osc)for(bool main:{false,true})for(size_t chunk=0;chunk<scopeChunks;++chunk) {
        result[size_t(scopeParameter(osc,main,chunk))]=int16_t((2*osc+int(main))*scopeChunks+chunk);
    }
    return result;
}();

using ScopeFrame=std::array<std::string,scopeChunks>;

struct ScopeReadbacks {
    std::atomic<unsigned> scalars{0},references{0},paths{0};
    std::array<ScopeFrame,2> displays;
};

std::string pathDisplay(AEffect* effect,int index) {
    std::array<char,33> text;
    text.fill('?');
    effect->dispatcher(effect,effGetParamDisplay,index,0,text.data(),0);
    const auto end=std::find(text.begin(),text.begin()+32,'\0');
    check(text.back()=='?' && end!=text.begin()+32,"Path output stays inside the display ABI");
    const std::string display(text.begin(),end);
    check(display.empty() || (display.rfind("m ",0)==0 && display.back()=='z'),
          "live adaptive plots publish closed paths accepted by the native renderer");
    return display;
}

struct Host {
    explicit Host(bool usePaths):adaptive(usePaths) {
        for(auto& count:envelopeUpdates)count.store(0);
    }
    bool adaptive;
    std::atomic<unsigned> filterUpdates{0},lfoUpdates{0},switches{0};
    std::atomic<unsigned> closedFilterUpdates{0};
    std::mutex scopesMutex;
    std::array<ScopeReadbacks,3> scopes;
    std::array<std::atomic<unsigned>,kEnvelopePlotBindings.size()*kEnvelopePathsPerView> envelopeUpdates;
    std::atomic<int> visibleLayer{0};

    static VstIntPtr callback(AEffect* effect,VstInt32 opcode,VstInt32 index,VstIntPtr,void*,float value) {
        if(opcode==audioMasterVersion)return 2400;
        if(opcode!=audioMasterAutomate || !effect || !effect->user)return 0;
        auto& self=*static_cast<Host*>(effect->user);
        const auto& plugin=*static_cast<Virion*>(effect->object);
        const int canonical=plugin.canonicalHostParameter(index);
        if(canonical<0)return 0;
        if(const int slot=Virion::envelopePathSlot(canonical);slot>=0) {
            ++self.envelopeUpdates[size_t(slot)];
            return 0;
        }
        if(canonical==kNativeFilterFrameIndex) {
            const int layer=int(std::lround(value*2));
            check(layer!=self.visibleLayer && (!self.adaptive || layer<2),"filter commits flip hidden layers");
            self.visibleLayer.store(layer);
            ++self.switches;
            return 0;
        }
        if(self.adaptive) {
            const int scope=scopeAddresses[size_t(canonical)];
            if(scope>=0) {
                const size_t viewport=size_t(scope)/scopeChunks;
                auto& readbacks=self.scopes[viewport/2];
                {
                    const std::lock_guard<std::mutex> lock(self.scopesMutex);
                    readbacks.displays[viewport%2][size_t(scope)%scopeChunks]=pathDisplay(effect,index);
                }
                ++readbacks.paths;
                return 0;
            }
            for(size_t osc=0;osc<self.scopes.size();++osc) {
                auto& readbacks=self.scopes[osc];
                const auto& references=kNativeTablePathParameters[osc];
                if(std::find(references.begin(),references.end(),canonical)!=references.end()) {
                    ++readbacks.references;
                    return 0;
                }
                const auto& table=kNativeTableParameters[osc];
                const auto& wave=virion_native_graph::parameters();
                const auto start=wave.begin()+virion_native_graph::offset(int(osc));
                if(std::find(table.begin(),table.end(),canonical)!=table.end() ||
                   std::find(start,start+virion_visual::wavePoints+1,canonical)!=start+virion_visual::wavePoints+1) {
                    ++readbacks.scalars;
                    return 0;
                }
            }
        }
        const auto address=addresses[size_t(canonical)];
        if(self.adaptive && address>=0) {
            check((address%filterCarriers)/filterStride!=self.visibleLayer,
                  "Path updates never modify the visible filter bank");
            if(!pathDisplay(effect,index).empty())++self.closedFilterUpdates;
            ++self.filterUpdates;
            return 0;
        }
        if(canonical==virion_native_graph::parameter(5,0) || canonical==virion_native_graph::parameter(6,0))
            ++self.lfoUpdates;
        if(!self.adaptive) {
            const auto& points=virion_native_graph::parameters();
            const auto first=points.begin()+virion_native_graph::offset(3);
            const auto last=points.begin()+virion_native_graph::offset(5);
            for(const auto& bank:kNativeFilterPreviewParameters)
                if(std::find(bank.begin(),bank.end(),canonical)!=bank.end()) {++self.filterUpdates;return 0;}
            if(std::find(first,last,canonical)!=last)++self.filterUpdates;
        }
        return 0;
    }
};

struct Fixture {
    Host host;
    AEffect* effect;
    Virion& plugin;
    std::array<std::array<float,128>,2> audio{};

    static Virion& instance(AEffect* effect) {
        check(effect && effect->object,"the wrapper accepts the graph profile and host permutation");
        return *static_cast<Virion*>(effect->object);
    }
    explicit Fixture(bool paths):host(paths),effect(createVirionEffect(Host::callback)),
        plugin(instance(effect)) { effect->user=&host; }
    ~Fixture(){effect->dispatcher(effect,effClose,0,0,nullptr,0);}

    void prepare(const virion::Patch& patch) {
        {
            Virion::ChoiceRestoreScope restore(plugin);
            const auto values=valuesForPatch(patch);
            for(int i=0;i<kParamCount;++i)plugin.set(i,values[size_t(i)]);
        }
        set(kEngineThreadIndex,0);
        effect->dispatcher(effect,effSetSampleRate,0,0,nullptr,48000);
        effect->dispatcher(effect,effSetBlockSize,0,128,nullptr,0);
        effect->dispatcher(effect,effMainsChanged,0,1,nullptr,0);
        // The SDK clears the pending preset reset on the first hosted audio block.
        float* outputs[]{audio[0].data(),audio[1].data()};
        effect->processReplacing(effect,nullptr,outputs,128);
    }
    int physical(int index) const {
        const int physical=plugin.hostParameter(index);
        check(physical>=0 && physical<effect->numParams &&
              plugin.canonicalHostParameter(physical)==index,
              "the host exposes a reversible binding for the control");
        return physical;
    }
    void set(int index,float value) {
        const float normal=plugin.isNativeEnvelopeSlope(index)?Virion::envelopeSlopeHostValue(int(value)):
            plugin.param(index).toNormalised(value);
        effect->setParameter(effect,physical(index),normal);
    }
    float normalised(int index) const {return effect->getParameter(effect,physical(index));}
    std::string pathDisplay(int canonical) const {
        return ::pathDisplay(effect,physical(canonical));
    }
    ScopeFrame scopeFrame(int osc,bool main) {
        const std::lock_guard<std::mutex> lock(host.scopesMutex);
        const auto& frame=host.scopes[size_t(osc)].displays[size_t(main)];
        for(size_t chunk=0;chunk<frame.size();++chunk)
            check(frame[chunk]==pathDisplay(scopeParameter(osc,main,chunk)),
                  "the host cache retains the current native Path for each viewport");
        return frame;
    }
    void render(const mpc::MidiEvent* event=nullptr) {
        float* outputs[]{audio[0].data(),audio[1].data()};
        mpc::ProcessContext context;
        context.outputs=outputs;context.numOutputs=2;context.sampleRate=48000;context.numFrames=128;
        context.midi=event;context.numMidiEvents=event?1:0;
        plugin.process(context);
    }
};

void checkPreservedBindings(const Fixture& baseline,const Fixture& candidate) {
    check(candidate.effect->numParams>=baseline.effect->numParams,
          "an adaptive profile preserves the layout of inherited slots");
    constexpr std::array<std::string_view,5> retireable{{
        "visual.filter.","visual.curve.","visual.lfo.","visual.table.surface.","visual.envelope."}};
    for(int host=0;host<baseline.effect->numParams;++host) {
        const int old=baseline.plugin.canonicalHostParameter(host);
        const int current=candidate.plugin.canonicalHostParameter(host);
        if(current==old)continue;
        if(old>=0) {
            const std::string_view identity=baseline.plugin.param(old).id;
            check(std::any_of(retireable.begin(),retireable.end(),[&](auto prefix) {
                return identity.rfind(prefix,0)==0;
            }),"only superseded plot carriers in the scalar comparison can change");
        }
        if(current>=0)
            check(scopeAddresses[size_t(current)]>=0 &&
                  !candidate.effect->dispatcher(candidate.effect,effCanBeAutomated,host,0,nullptr,0),
                  "a reused visual slot exposes only a read-only oscillator Path");
    }
    for(const auto& fade:kEnvelopeFadeBindings)
        check(candidate.physical(fade.level)==baseline.physical(fade.level),
              "the native envelope Fade readout keeps its existing host slot");
}

void checkEnvelopeViews(Fixture& candidate,Fixture& baseline) {
    using namespace virion_envelope_plot;
    for(const auto& view:kEnvelopePlotBindings) {
        for(int path=0;path<kEnvelopePathsPerView;++path) {
            const int canonical=view.first+path,host=candidate.physical(canonical);
            check(candidate.effect->dispatcher(candidate.effect,effCanBeAutomated,host,0,nullptr,0)==0,
                  "adaptive envelope geometry is read-only to the host");
            const auto value=candidate.effect->getParameter(candidate.effect,host);
            const auto geometry=candidate.pathDisplay(canonical);
            candidate.effect->setParameter(candidate.effect,host,value>.5f?.0f:.99f);
            char text[]="0.5";
            check(candidate.effect->dispatcher(candidate.effect,effString2Parameter,host,0,text,0)==0 &&
                  candidate.effect->getParameter(candidate.effect,host)==value &&
                  candidate.pathDisplay(canonical)==geometry,"host echoes cannot replace the adaptive envelope paths");
        }
        const auto write=[&](int canonical,float plain) {
            candidate.set(canonical,plain);baseline.set(canonical,plain);
        };
        const auto slot=size_t(Virion::envelopePathSlot(view.first));
        const auto beforeAttack=candidate.pathDisplay(view.first);
        const auto callbacks=candidate.host.envelopeUpdates[slot].load();
        const auto& control=candidate.plugin.param(view.attack);
        const float nextAttack=candidate.plugin.getNormalised(view.attack)<.59f?.63f:.53f;
        write(view.attack,control.toPlain(nextAttack));
        for(int attempt=0;attempt<500 && candidate.host.envelopeUpdates[slot].load()==callbacks;++attempt) {
            std::this_thread::sleep_for(4ms);
        }
        check(candidate.host.envelopeUpdates[slot].load()>callbacks,
              "the adaptive profile invalidates the live Attack mask when the control changes");
        const auto mask=candidate.pathDisplay(view.first);
        check(mask!=beforeAttack && mask.rfind("m 0 0 l ",0)==0 && mask.back()=='z',
              "the adaptive envelope exposes the updated closed linear Attack mask");
        const float attack=candidate.plugin.getNormalised(view.attack);
        for(int path=0;path<kEnvelopeAttackPathCount;++path) {
            std::string expected;
            check(formatAttack(view.width,view.height,view.handleSize,view.lineWidth,attack,path,expected) &&
                  !expected.empty() && candidate.pathDisplay(view.first+path)==expected,
                  "each adaptive envelope view mounts the mask and both straight Attack stroke tiles");
        }
        write(view.sustain,candidate.plugin.param(view.sustain).toPlain(.47f));
        const float sustain=candidate.plugin.getNormalised(view.sustain);
        const float decay=candidate.plugin.getNormalised(view.decay);
        std::string lastFade;
        for(int raw:{40,64,88}) {
            write(view.slope,float(raw));
            check(candidate.plugin.getInt(view.slope)==raw,"the adaptive slope keeps its exact native detent");
            const float slope=Virion::envelopeSlopeHostValue(raw);
            const auto line=correctedFade(view.width,view.height,view.handleSize,attack,decay,sustain,slope).line;
            check(raw<64?line.peak.y>line.start.y:raw>64?line.peak.y<line.start.y:line.peak.y==line.start.y,
                  "the Fade falls, holds or rises with its signed slope");
            std::string fade;
            for(int path=kEnvelopeAttackPathCount;path<kEnvelopePathsPerView;++path) {
                std::string expected;
                check(formatFade(view.width,view.height,view.handleSize,view.lineWidth,attack,decay,sustain,
                                 slope,path-kEnvelopeAttackPathCount,expected) &&
                      candidate.pathDisplay(view.first+path)==expected,"adaptive Fade tiles follow the live slope");
                fade+=expected;
            }
            check(!fade.empty() && fade!=lastFade && candidate.pathDisplay(view.first)==mask,
                  "changing the native slope updates the visible Fade while keeping Attack straight");
            lastFade=std::move(fade);
        }
    }
    check(baseline.plugin.internalSaveState()==candidate.plugin.internalSaveState(),
          "adaptive envelopes still save identical project state");
}

void checkClosedTriangle(uint64_t token) {
    std::string text;
    check(token && format(token,text) && text.size()<=31,"a filled triangle fits the VST display ABI");
    std::istringstream input(text);
    char move=0,line=0,close=0;
    Point start{},end{},edge{};
    check(bool(input>>move>>start.x>>start.y>>line>>end.x>>end.y>>edge.x>>edge.y>>close) &&
          move=='m' && line=='l' && close=='z',"the display describes a complete closed triangle");
    input>>std::ws;
    check(input.eof(),"no additional commands follow the filled triangle");
    check(start==virion_plot_paths::readPoint(token,0) && end==virion_plot_paths::readPoint(token,1),
          "the first edge follows the selected centerline");
    for(const auto point:{start,end,edge})
        check(point.x>=0 && point.x<=999 && point.y>=0 && point.y<=999,
              "the three vertices fit the MPC coordinate range");
    check((end.x-start.x)*(edge.y-start.y)!=(end.y-start.y)*(edge.x-start.x),
          "the filled triangle has a nonzero area");
}

void checkScopeFrame(Fixture& baseline,Fixture& candidate,int osc) {
    std::array<float,scopeChunks+1> samples{};
    for(size_t sample=0;sample<samples.size();++sample)
        samples[sample]=baseline.plugin.get(virion_native_graph::parameter(osc,int(sample)));
    for(bool main:{false,true}) {
        const auto frame=candidate.scopeFrame(osc,main);
        std::array<uint64_t,scopeChunks> expected{};
        virion_plot_paths::scope(samples.data(),osc,main,expected);
        for(size_t chunk=0;chunk<frame.size();++chunk) {
            std::string display;
            check(format(expected[chunk],display) && !display.empty() && display==frame[chunk],
                  "the native oscillator Path preserves the original waveform in each viewport");
            const int host=candidate.physical(scopeParameter(osc,main,chunk));
            check(candidate.effect->dispatcher(candidate.effect,effCanBeAutomated,host,0,nullptr,0)==0,
                  "oscillator Path carriers are read-only");
        }
    }
}

void testGeometry() {
    std::array<uint64_t,8> chunks{};
    const std::array<Point,3> straight{{{0,0},{217,110},{434,220}}};
    check(build(straight.data(),int(straight.size()),1,chunks)==1,
          "a straight filter interval uses one closed triangle");
    checkClosedTriangle(chunks[0]);
    const std::array<Point,3> peak{{{0,220},{217,0},{434,220}}};
    check(build(peak.data(),int(peak.size()),1,chunks)==2 &&
          virion_plot_paths::readPoint(chunks[0],1)==peak[1] &&
          virion_plot_paths::readPoint(chunks[1],0)==peak[1],
          "a sharp resonance pivot keeps its peak and a continuous edge");
    checkClosedTriangle(chunks[0]);checkClosedTriangle(chunks[1]);
    checkClosedTriangle(virion_plot_paths::segment({994,994},{999,999}));

    std::array<float,kNativeTablePoints> waveform{};
    for(size_t i=0;i<waveform.size();++i)waveform[i]=float(i)/float(waveform.size()-1);
    std::array<uint64_t,virion_plot_paths::scopeChunks> tablePaths{};
    constexpr size_t seam=12,secondPeriod=seam+1;
    static_assert(tableChunks==25);
    for(bool main:{true,false})for(float focus:{0.f,.27f,1.f}) {
        virion_plot_paths::table(waveform.data(),focus,main,tablePaths);
        for(size_t tile=0;tile<tableChunks;++tile)checkClosedTriangle(tablePaths[tile]);
        for(size_t tile=0;tile+1<tableChunks;++tile) {
            auto end=virion_plot_paths::readPoint(tablePaths[tile],1);
            auto next=virion_plot_paths::readPoint(tablePaths[tile+1],0);
            if(tile==seam && !main)next.x+=2*virion_plot_paths::detailTableSecondOrigin;
            check(end==next,"both periods and the seam form a single continuous curve");
        }
        check(virion_plot_paths::readPoint(tablePaths[0],0).y==
                  virion_plot_paths::readPoint(tablePaths[secondPeriod],0).y &&
              virion_plot_paths::readPoint(tablePaths[seam],0).y!=
                  virion_plot_paths::readPoint(tablePaths[seam],1).y,
              "a nonperiodic reference keeps its vertical seam between identical periods");
    }
    waveform.back()=waveform.front();
    virion_plot_paths::table(waveform.data(),.27f,false,tablePaths);
    check(tablePaths[seam]==0,"a periodic reference omits its zero-length seam");
}

}

int main(int argc,char** argv) {
    testGeometry();
    check(argc==4,"expected a profile marker, adaptive projection and disposable scalar fixture");
    namespace fs=std::filesystem;
    const auto content=fs::path(argv[3])/"Content";
    const auto target=content/"virion-adaptive-plot-paths.profile";
    check(!fs::exists(target),"baseline fixture starts in scalar mode");
    setenv("MPC_PLUGIN_FOLDER",argv[3],1);
    Fixture baseline(false);
    fs::copy_file(argv[1],target);
    fs::copy_file(argv[2],content/"virion-mpc-parameters.profile",fs::copy_options::overwrite_existing);
    Fixture candidate(true);
    checkPreservedBindings(baseline,candidate);
    virion::Patch patch;
    patch.oscillator1=patch.oscillator2=patch.oscillator3=virion::Waveform::classic;
    patch.oscillator3Routing=virion::Oscillator3Routing::classic;
    patch.classicShapes={.1,.45,.8};
    patch.cutoffHz=650;patch.resonanceQ=1.2;
    patch.filter1Mode=patch.filter2Mode=virion::FilterMode::lowpass12;
    patch.ti2ClassicFilters=false;
    patch.ti2ClassicSourceGain=true;
    baseline.prepare(patch);candidate.prepare(patch);
    const auto render=[&](const mpc::MidiEvent* event=nullptr) {
        baseline.render(event);candidate.render(event);
        check(baseline.audio==candidate.audio,"renderer selection preserves exact stereo PCM");
    };
    const auto both=[&](int index,float plain){baseline.set(index,plain);candidate.set(index,plain);};
    const auto requestGraph=[&](size_t page) {
        const int request=kUIGraphRequestParameters[page];
        const float next=candidate.normalised(request)==0.f?1.f:0.f;
        // The hosted picker and graph request share a nonblocking edit gate.
        for(int attempt=0;attempt<100 && candidate.normalised(request)!=next;++attempt) {
            candidate.set(request,next);
            if(candidate.normalised(request)!=next)std::this_thread::sleep_for(2ms);
        }
        check(candidate.normalised(request)==next,"the adapter accepts the page's graph request");
        // The scalar profile has no host slot for this UI action, but both
        // profiles serialize its switch bit. Match it for the state oracle.
        baseline.plugin.setNormalised(request,next);
    };
    const auto settle=[&] {
        for(int i=0;i<2500;++i) {
            render();
            if(baseline.plugin.visualsReady() && candidate.plugin.visualsReady())return;
            std::this_thread::sleep_for(4ms);
        }
        check(false,"both renderer profiles publish the latest detailed input");
    };
    settle();
    check(candidate.host.switches.load()>=2 && candidate.host.closedFilterUpdates.load()>0,
          "adaptive filter delivered a preview and complete detailed frame");
    const auto beforeScalar=baseline.host.filterUpdates.load(),beforePaths=candidate.host.filterUpdates.load();
    mpc::MidiEvent note{};
    note.size=3;note.data[0]=0x90;note.data[1]=60;note.data[2]=100;
    render(&note);
    for(int i=0;i<8;++i) {
        both(kFilterBaseCutoffParameters[0],float(350+410*i));
        both(kFilterBaseQParameters[0],.8f+.15f*float(i));
        settle();
    }
    const auto scalar=baseline.host.filterUpdates.load()-beforeScalar;
    const auto paths=candidate.host.filterUpdates.load()-beforePaths;
    check(paths>0 && paths<scalar,"same cutoff and resonance sequence publishes fewer Path updates");
    const auto filterCount=candidate.host.filterUpdates.load();
    const auto lfoCount=candidate.host.lfoUpdates.load();
    requestGraph(5);
    const int wave=candidate.plugin.getInt(kLfoWaveBindings[0].editor)==2?3:2;
    both(kLfoWaveBindings[0].editor,float(wave));
    both(kFilterBaseCutoffParameters[0],2560);
    const auto observationEnd=std::chrono::steady_clock::now()+400ms;
    render();
    while(candidate.host.lfoUpdates.load()==lfoCount && std::chrono::steady_clock::now()<observationEnd)
        std::this_thread::sleep_for(4ms);
    if(candidate.host.lfoUpdates.load()==lfoCount || candidate.host.filterUpdates.load()!=filterCount)
        std::cerr<<"LFO callbacks "<<lfoCount<<" -> "<<candidate.host.lfoUpdates.load()
                 <<", filter callbacks "<<filterCount<<" -> "<<candidate.host.filterUpdates.load()<<'\n';
    check(candidate.host.lfoUpdates.load()>lfoCount && candidate.host.filterUpdates.load()==filterCount,
          "LFO interest delivers the cached waveform and defers hidden filter work");
    for(int i=0;i<500 && candidate.host.filterUpdates.load()==filterCount;++i) {
        render();std::this_thread::sleep_for(4ms);
    }
    settle();
    check(candidate.host.filterUpdates.load()>filterCount,"expired visual interest refreshes deferred inputs");
    check(baseline.plugin.internalSaveState()==candidate.plugin.internalSaveState(),"project state is byte-identical across plot profiles");
    checkEnvelopeViews(candidate,baseline);
    const auto* oscillatorTables=candidate.plugin.previewOscillatorTables();
    check(oscillatorTables && oscillatorTables->hasClassic &&
          candidate.plugin.previewStoredWavePlots().hasClassic(oscillatorTables),
          "the Classic endpoint regression uses the shipped oscillator tables and stored scope rows");
    constexpr size_t mainPage=0,oscPage=1;
    requestGraph(mainPage);
    settle();
    for(int osc=0;osc<3;++osc)checkScopeFrame(baseline,candidate,osc);
    for(int osc=0;osc<2;++osc) {
        both(kClassicUIShapeParameters[size_t(osc)],100);
        both(kClassicDualParameters[size_t(osc)],1);
        settle();
        const auto& audible=candidate.plugin.audiblePatch();
        check(audible.ti2ClassicSourceGain && audible.classicShapes[size_t(osc)]==1 &&
              (osc==0?audible.pulseWidth:audible.pulseWidth2)==0,
              "full Shape and Pulse Width reach the calibrated zero-duty patch");
        constexpr int levels=virion_native_graph::levels;
        constexpr float center=float(levels/2)/float(levels-1);
        for(int point=0;point<=virion_visual::wavePoints;++point)
            check(baseline.plugin.get(virion_native_graph::parameter(osc,point))==center,
                  "the Classic reference stays centered at zero duty");
        checkScopeFrame(baseline,candidate,osc);
        both(kClassicDualParameters[size_t(osc)],.5);
        settle();
        unsigned high=0,low=0;
        for(int point=0;point<virion_visual::wavePoints;++point) {
            const float sample=baseline.plugin.get(virion_native_graph::parameter(osc,point));
            if(sample==1)++high;
            if(sample==0)++low;
        }
        check(high==virion_visual::wavePoints/4 && low==3*virion_visual::wavePoints/4,
              "reopening Pulse Width restores two flat levels at the selected pulse duty");
        checkScopeFrame(baseline,candidate,osc);
    }
    const auto classic=candidate.scopeFrame(0,false);
    both(kOscillatorTypeParameters[0],1);
    settle();
    check(candidate.scopeFrame(0,false)!=classic,"HyperSaw replaces the Classic scope geometry");
    checkScopeFrame(baseline,candidate,0);
    both(kOscillator3ModeIndex,1);
    settle();
    const auto slave=candidate.scopeFrame(2,false);
    both(kClassicUIShapeParameters[1],62);
    settle();
    check(candidate.scopeFrame(2,false)!=slave,"OSC 3 Slave follows OSC 2 waveform edits");
    checkScopeFrame(baseline,candidate,2);
    both(kOscillator3ModeIndex,0);
    settle();
    checkScopeFrame(baseline,candidate,2);

    requestGraph(oscPage);
    for(size_t osc=0;osc<2;++osc) {
        both(kOscillatorTypeParameters[osc],2);
        both(kWavetableIdParameters[osc],1);
    }
    settle();
    for(size_t osc=0;osc<2;++osc) {
        const int position=kWavetablePositionParameters[osc];
        const int physical=candidate.physical(position);
        const auto link=std::find_if(kSharedKnobs.begin(),kSharedKnobs.end(),[&](const auto& binding) {
            return binding.selector==kOscillatorTypeParameters[osc] && binding.modes[2].target==position &&
                candidate.plugin.isNativePageQLink(binding.knob) && candidate.plugin.hostParameter(binding.knob)>=0;
        });
        check(link!=kSharedKnobs.end(),"Position has a native Screen Q-Link binding");
        const int physicalLink=candidate.physical(link->knob);
        const auto& readbacks=candidate.host.scopes[osc];
        const auto& references=kNativeTablePathParameters[osc];
        check(candidate.normalised(kNativeTableAvailableParameters[osc])==1 &&
              candidate.normalised(kNativeTableSingleParameters[osc])==0,
              "the test loads a multi-frame wavetable in both views");
        const auto referenceValues=std::array{candidate.normalised(references[0]),
                                              candidate.normalised(references[1])};
        const auto referenceUpdates=readbacks.references.load();
        check(referenceUpdates>0,"the pre-rendered references publish their selection when loaded");
        const auto normalise=[&](float value){return candidate.plugin.param(position).toNormalised(value);};
        const auto tableHighlight=[&](float value,bool single=false) {
            const auto& parameters=kNativeTableParameters[osc];
            std::array<float,kNativeTablePoints> samples{};
            for(size_t sample=0;sample<samples.size();++sample)
                samples[sample]=baseline.plugin.get(parameters[virion_native_graph::tableActiveStart+sample]);
            constexpr float depthSteps=kNativeTableFocusLayouts-1;
            const float depth=baseline.plugin.get(parameters[virion_native_graph::tableFocusDepth]);
            check(depth==(single?.5f:std::round(normalise(value)*depthSteps)/depthSteps),
                  "the reference highlight uses the selected Position depth");
            std::array<ScopeFrame,2> result;
            for(bool main:{false,true}) {
                auto& frame=result[size_t(main)];
                frame=candidate.scopeFrame(int(osc),main);
                std::array<uint64_t,scopeChunks> expected{};
                virion_plot_paths::table(samples.data(),depth,main,expected);
                for(size_t chunk=0;chunk<tableChunks;++chunk) {
                    std::string display;
                    check(format(expected[chunk],display) && frame[chunk]==display,
                          "the closed Path highlight matches the selected scalar reference in each viewport");
                }
            }
            return result;
        };
        const auto turn=[&](bool qlink,int stepsPerBurst,std::chrono::milliseconds interval) {
            const int input=qlink?physicalLink:physical;
            const auto set=[&](float normal){candidate.effect->setParameter(candidate.effect,input,normal);};
            const auto burst=[&](int from,int to) {
                const auto before=readbacks.paths.load();
                for(int step=1;step<=stepsPerBurst;++step) {
                    const float value=float(from+(to-from)*step/stepsPerBurst);
                    const float normalized=normalise(value);
                    baseline.set(position,value);
                    set(normalized);
                    check(candidate.effect->getParameter(candidate.effect,input)==normalized &&
                          candidate.normalised(position)==normalized,
                          "Position is immediately readable during a turn");
                    render();
                    check(std::abs(candidate.plugin.audiblePatch().wavetablePositions[osc]-normalized)<1e-6,
                          "each Position edit reaches the next audio block during a turn");
                    std::this_thread::sleep_for(interval);
                }
                const auto duringTurn=readbacks.paths.load()-before;
                check(duringTurn>0 && duringTurn<=unsigned(stepsPerBurst)*2*tableChunks,
                      "both turn bursts send live Path highlights with bounded callbacks");
                return duringTurn;
            };
            both(position,0);
            settle();
            const auto first=tableHighlight(0);
            constexpr int middlePosition=40;
            constexpr int finalPosition=80;
            const auto firstBurst=burst(0,middlePosition);
            std::this_thread::sleep_for(240ms);
            settle();
            const auto middle=tableHighlight(middlePosition);
            check(first!=middle,"the highlight settles at the stop position");
            const auto secondBurst=burst(middlePosition,finalPosition);
            settle();
            const auto final=tableHighlight(finalPosition);
            check(middle!=final,"the highlight follows the resumed turn");

            both(position,0);
            settle();
            const auto before=readbacks.paths.load();
            both(position,finalPosition);
            // A single edit and its host echoes should publish at most one frame per view.
            for(int i=0;i<125 && !candidate.plugin.visualsReady();++i) {
                set(normalise(finalPosition));
                render();
                std::this_thread::sleep_for(8ms);
            }
            settle();
            const auto oneEdit=readbacks.paths.load()-before;
            check(oneEdit>0 && oneEdit<=2*tableChunks && tableHighlight(finalPosition)==final,
                  "one edit and its echoes update at most the 25 active Path tiles per viewport");
            check(readbacks.scalars.load()==0 && readbacks.references.load()==referenceUpdates &&
                  referenceValues==std::array{candidate.normalised(references[0]),candidate.normalised(references[1])},
                  "Position leaves both baked references alone and emits no old scalar samples or depth");
            std::cout<<"OSC "<<osc+1<<" Position "<<(qlink?"Q-Link":"touch")<<": "
                     <<firstBurst<<" Path callbacks turning, "<<secondBurst<<" after restarting the turn, "
                     <<oneEdit<<" for one edit, zero scalar callbacks\n";
        };
        turn(false,20,8ms);
        turn(true,6,115ms);

        requestGraph(oscPage);
        constexpr float revisitedPosition=47;
        both(position,revisitedPosition);
        settle();
        const auto selected=tableHighlight(revisitedPosition);
        const auto& parameters=kNativeTableParameters[osc];
        const auto first=virion_native_graph::tableActiveStart;
        const float sample=baseline.plugin.get(parameters[first]);
        check(std::any_of(parameters.begin()+first+1,parameters.begin()+first+kNativeTablePoints,
                          [&](int parameter){return baseline.plugin.get(parameter)!=sample;}),
              "the selected wavetable highlight is not flat before switching pages");
        const auto published=readbacks.paths.load();
        for(const size_t page:{mainPage,oscPage}) {
            // Ask for the plotted page, then simulate zero-valued host echoes on its output-only geometry.
            requestGraph(page);
            for(size_t chunk=0;chunk<tableChunks;++chunk) {
                const int parameter=scopeParameter(int(osc),page==mainPage,chunk);
                const float before=candidate.normalised(parameter);
                candidate.effect->setParameter(candidate.effect,candidate.physical(parameter),0.f);
                check(candidate.normalised(parameter)==before,"host echoes leave the Path invalidation value intact");
            }
            check(tableHighlight(revisitedPosition)==selected,
                  "reopening a view cannot overwrite its selected wavetable geometry with zeros");
            settle();
            check(tableHighlight(revisitedPosition)==selected && readbacks.paths.load()==published &&
                  readbacks.scalars.load()==0 && readbacks.references.load()==referenceUpdates,
                  "MAIN and OSC keep the selected highlight without republishing unchanged table geometry");
        }
        both(kWavetableIdParameters[osc],0);
        settle();
        check(candidate.normalised(kNativeTableAvailableParameters[osc])==1 &&
              candidate.normalised(kNativeTableSingleParameters[osc])==1,
              "the Path also carries a single-frame wavetable");
        tableHighlight(revisitedPosition,true);
        both(kOscillatorTypeParameters[osc],0);
        settle();
        check(candidate.normalised(kNativeTableAvailableParameters[osc])==0,
              "leaving wavetable mode restores the ordinary oscillator scope");
        checkScopeFrame(baseline,candidate,int(osc));
    }
    for(const auto& scope:candidate.host.scopes)
        check(scope.scalars.load()==0,"native oscillator displays never publish the retired scalar geometry");
    check(baseline.plugin.internalSaveState()==candidate.plugin.internalSaveState(),"table edits save identical project state");
    const int programs=baseline.plugin.numPrograms();
    check(programs==257 && candidate.plugin.numPrograms()==programs,"both hosts expose Init and every EDM preset");
    for(int program=0;program<programs;++program) {
        baseline.plugin.setProgram(program);candidate.plugin.setProgram(program);
        baseline.plugin.reset();candidate.plugin.reset();
        render(&note);
        check(baseline.plugin.ready() && candidate.plugin.ready(),"every factory preset has its native resources");
        check(baseline.plugin.currentProgram()==program && candidate.plugin.currentProgram()==program &&
              virion::samePatch(baseline.plugin.audiblePatch(),candidate.plugin.audiblePatch()),
              "factory preset recall preserves the selected program and native patch fields");
        for(const auto& name:kSoftKnobNameWords)for(int index:name)
            check(baseline.plugin.getNormalised(index)==candidate.plugin.getNormalised(index),
                  "factory preset recall preserves stored Soft Knob names");
    }
    std::cout<<"Both oscillators retain their native Path highlights across MAIN and OSC requests and host echoes.\n";
    std::cout<<"Classic, HyperSaw, OSC 3 Slave/Off, and single-frame wave Paths passed with packaged resources.\n";
    std::cout<<"Eight filter edits: "<<scalar<<" scalar callbacks, "<<paths
        <<" adaptive callbacks; exact edit state, "<<programs
        <<" matching factory patches and PCM; visibility expiry and six linear Attack/signed Fade views passed\n";
}
