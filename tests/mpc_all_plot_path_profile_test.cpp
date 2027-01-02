#define VIRION_ADAPTER_TEST
#include "../mpc/Virion/src/Virion.cpp"
#include <filesystem>
#include <iostream>
#include <sstream>

namespace {
using namespace virion_plot_paths;

void check(bool condition,const char* message) {
    if(!condition){std::cerr<<"FAIL: "<<message<<'\n';std::exit(1);}
}

constexpr size_t filterCount(bool main) {
    return main?mainFilterChunks:detailFilterChunks;
}

std::string display(AEffect* effect,int index) {
    std::array<char,33> buffer;
    buffer.fill('?');
    effect->dispatcher(effect,effGetParamDisplay,index,0,buffer.data(),0);
    check(buffer.back()=='?' && std::find(buffer.begin(),buffer.begin()+32,'\0')!=buffer.begin()+32,
          "Path text is terminated inside the VST display ABI");
    return buffer.data();
}

std::vector<Point> centerline(const std::string& text) {
    if(text.empty())return {};
    std::istringstream input(text);
    char move=0,line=0,close=0;
    Point start{},end{},edge{};
    check(bool(input>>move>>start.x>>start.y>>line>>end.x>>end.y>>edge.x>>edge.y>>close) &&
          move=='m' && line=='l' && close=='z',
          "Path text describes one closed triangle with an explicit move and line");
    input>>std::ws;
    check(input.eof(),"the Path display ends after the closing command");
    for(const auto point:{start,end,edge})
        check(point.x>=0 && point.x<=999 && point.y>=0 && point.y<=999,
              "every triangle vertex fits the encoded coordinate domain");
    const int run=end.x-start.x,rise=end.y-start.y;
    const int area=run*(edge.y-start.y)-rise*(edge.x-start.x);
    check(!(start==end) && run>=0 && area!=0,"each triangle preserves a nondegenerate, ordered centerline");
    check(std::abs(area)==3*coordinateScale*std::max(run,std::abs(rise)),
          "the filled edge is offset by three logical pixels along its chosen axis");
    return {start,end};
}

struct Carrier {
    int layer=-1;
};

constexpr auto carriers=[] {
    std::array<Carrier,storageCount> result{};
    for(int graph:{3,4})for(bool main:{false,true})
        for(size_t layer=0;layer<filterLayers;++layer)
            for(size_t chunk=0;chunk<filterCount(main);++chunk)
                result[filterSlot(graph,main,layer,chunk)].layer=int(layer);
    return result;
}();

struct Host {
    std::mutex mutex;
    std::array<std::string,storageCount> paths{};
    std::atomic<unsigned> commits{0},pathCallbacks{0},envelopeCallbacks{0};
    int visibleLayer=0;
    const bool usesPaths;

    explicit Host(bool enabled):usesPaths(enabled) {}

    static VstIntPtr callback(AEffect* effect,VstInt32 opcode,VstInt32 index,VstIntPtr,void*,float value) {
        if(opcode==audioMasterVersion)return 2400;
        if(opcode!=audioMasterAutomate || !effect || !effect->user || !effect->object)return 0;
        auto& host=*static_cast<Host*>(effect->user);
        if(!host.usesPaths)return 0;
        const auto& plugin=*static_cast<Virion*>(effect->object);
        const int canonical=plugin.canonicalHostParameter(index);
        check(canonical>=0 && canonical<kParamCount,"every callback maps to a canonical host parameter");
        if(Virion::envelopePathSlot(canonical)>=0) {
            host.envelopeCallbacks.fetch_add(1,std::memory_order_release);
            return 0;
        }
        const std::lock_guard<std::mutex> lock(host.mutex);
        if(canonical==kNativeFilterFrameIndex) {
            const int layer=int(std::lround(value*2));
            check(layer>=0 && size_t(layer)<filterLayers && layer!=host.visibleLayer,
                  "the filter chooses a distinct target layer");
            for(int graph:{3,4})for(bool main:{false,true})
                for(size_t chunk=0;chunk<filterCount(main);++chunk) {
                    const size_t position=filterSlot(graph,main,size_t(layer),chunk);
                    const int physical=plugin.hostParameter(parameterAt(position));
                    check(physical>=0 && host.paths[position]==display(effect,physical),
                          "both filter views and channels reach the host before the selector commits");
                }
            host.visibleLayer=layer;
            host.commits.fetch_add(1,std::memory_order_release);
            return 0;
        }
        const int position=positions[size_t(canonical)];
        if(position>=0) {
            const int layer=carriers[size_t(position)].layer;
            check(layer<0 || layer!=host.visibleLayer,"publication never writes a visible filter layer");
            host.paths[size_t(position)]=display(effect,index);
            centerline(host.paths[size_t(position)]);
            host.pathCallbacks.fetch_add(1,std::memory_order_relaxed);
        }
        return 0;
    }
};

struct Fixture {
    explicit Fixture(bool paths):host(paths),effect(createVirionEffect(Host::callback)),
        plugin(*checkedEffect(effect)) {effect->user=&host;}

    ~Fixture(){effect->dispatcher(effect,effClose,0,0,nullptr,0);}

    static Virion* checkedEffect(AEffect* effect) {
        check(effect && effect->object,"the VST effect starts with the selected plot profile");
        return static_cast<Virion*>(effect->object);
    }

    void prepare(const virion::Patch& patch) {
        const auto values=valuesForPatch(patch);
        {
            Virion::ChoiceRestoreScope restore(plugin);
            for(int parameter=0;parameter<kParamCount;++parameter)plugin.set(parameter,values[size_t(parameter)]);
        }
        plugin.prepare(48000,128);
        plugin.set(kEngineThreadIndex,0);
    }

    int physical(int canonical) const {
        const int index=plugin.hostParameter(canonical);
        check(index>=0 && index<effect->numParams && plugin.canonicalHostParameter(index)==canonical,
              "the plot or sound control has a live physical parameter");
        return index;
    }

    void set(int canonical,float plain) {
        const int index=physical(canonical);
        effect->setParameter(effect,index,plugin.param(canonical).toNormalised(plain));
    }

    void render(const mpc::MidiEvent* event=nullptr) {
        float* outputs[]{output[0].data(),output[1].data()};
        mpc::ProcessContext context;
        context.outputs=outputs;context.numOutputs=2;context.numFrames=128;context.sampleRate=48000;
        context.midi=event;context.numMidiEvents=event?1:0;
        plugin.process(context);
    }

    std::vector<uint8_t> save(int preset) {
        void* data=nullptr;
        const auto size=effect->dispatcher(effect,effGetChunk,preset,0,&data,0);
        check(size>0 && data,"the effect serializes state");
        const auto* first=static_cast<const uint8_t*>(data);
        return {first,first+size};
    }

    void restore(std::vector<uint8_t>& chunk,int preset) {
        check(effect->dispatcher(effect,effSetChunk,preset,VstIntPtr(chunk.size()),chunk.data(),0)==1,
              "the effect restores canonical state");
    }

    template<class Slot>
    std::vector<std::string> snapshot(size_t count,Slot slot) {
        const std::lock_guard<std::mutex> lock(host.mutex);
        std::vector<std::string> result;
        for(size_t chunk=0;chunk<count;++chunk) {
            const size_t position=slot(chunk);
            const auto& cached=host.paths[position];
            if(!cached.empty())check(cached==display(effect,physical(parameterAt(position))),
                                    "the host cache contains current Path text");
            result.push_back(cached);
        }
        return result;
    }

    auto scopeView(int graph,bool main) {
        return snapshot(scopeChunks,[&](size_t chunk){return scopeSlot(graph,main,chunk);});
    }

    auto filterView(int graph,bool main) {
        return snapshot(filterCount(main),[&](size_t chunk){
            return filterSlot(graph,main,size_t(host.visibleLayer),chunk);
        });
    }

    Host host;
    AEffect* effect;
    Virion& plugin;
    std::array<std::array<float,128>,2> output{};
};

struct Pair {
    Fixture& baseline;
    Fixture& candidate;

    void set(int canonical,float plain) {
        baseline.set(canonical,plain);
        candidate.set(canonical,plain);
    }

    void render(const mpc::MidiEvent* event=nullptr) {
        baseline.render(event);
        candidate.render(event);
        check(baseline.output==candidate.output,"identical controls render equal stereo PCM in either plot profile");
    }

    template<class Ready>
    void settle(Ready ready) {
        for(int attempt=0;attempt<2000;++attempt) {
            render();
            if(baseline.plugin.visualsReady() && candidate.plugin.visualsReady() &&
               baseline.plugin.getInt(kNativeFilterFrameIndex)==0 &&
               candidate.plugin.getInt(kNativeFilterFrameIndex)==0 && ready())return;
            std::this_thread::sleep_for(std::chrono::milliseconds(4));
        }
        check(false,"the latest plot frame settles into the final detailed layer");
    }
};

// Path coordinates are in half-pixels. The baseline curve rounds a normalized
// height against the pixel span before placing the line on the pixel center.
int pixelLevel(float value,int height) {
    return 2*(height-1-int(std::ceil(float(height-1)*value)))+1;
}

template<class Frame>
std::vector<Point> continuousPath(const Frame& frame) {
    std::vector<Point> points;
    bool ended=false;
    for(const auto& text:frame) {
        const auto chunk=centerline(text);
        if(chunk.empty()){ended=true;continue;}
        check(!ended,"empty Path slots come only after the complete stroke");
        check(points.empty() || points.back()==chunk.front(),"adjacent Path chunks join without a gap");
        points.insert(points.end(),chunk.begin()+int(!points.empty()),chunk.end());
    }
    return points;
}

void checkScope(Pair& pair,int graph,bool main) {
    const int step=main?4:graph==2?8:6;
    const int height=main?152:graph==2?212:graph>=5?192:204;
    const auto frame=pair.candidate.scopeView(graph,main);
    for(size_t chunk=0;chunk<frame.size();++chunk) {
        const auto points=centerline(frame[chunk]);
        check(points.size()==2,"each oscillator or LFO tile contains one interval");
        for(size_t i=0;i<points.size();++i) {
            const int sample=virion_native_graph::parameter(graph,int(chunk+i));
            check(points[i]==Point{2*step*int(i),pixelLevel(pair.baseline.plugin.get(sample),height)},
                  "the Path tile reproduces its own viewport's baseline scalar geometry");
        }
    }
}

void checkFilters(Pair& pair) {
    for(int graph:{3,4})for(bool main:{false,true}) {
        const auto points=continuousPath(pair.candidate.filterView(graph,main));
        check(points.size()>2,"both filter responses have a nonflat visible stroke");
        check(points.front().x==0 && points.back().x==(main?480:864),
              "the filter Path spans the original response domain");
        size_t segment=0;
        for(const int bin:virion_native_graph::nativeFilterPoints) {
            if(main && bin%12!=0)continue;
            const int x=2*(main?bin*5/6:filterX(bin));
            while(segment+2<points.size() && points[segment+1].x<x)++segment;
            const auto first=points[segment],last=points[segment+1];
            check(first.x<=x && x<=last.x && first.x<last.x,"a filter segment covers the baseline bin");
            const double y=first.y+double(last.y-first.y)*(x-first.x)/(last.x-first.x);
            const int baseline=virion_native_graph::parameter(graph,bin);
            const int expected=pixelLevel(pair.baseline.plugin.get(baseline),main?58:112);
            check(std::abs(y-expected)<=(main?0.:2.000001),
                  "the Path preserves the original filter grid to its declared pixel tolerance");
        }
    }
}

void checkTable(Pair& pair,int source,bool main) {
    const auto frame=pair.candidate.scopeView(source,main);
    const auto& samples=kNativeTableParameters[size_t(source)];
    const float focus=pair.baseline.plugin.get(samples[virion_native_graph::tableFocusDepth]);
    const int depth=int(std::lround(focus*8));
    const double stride=(main?48.+2*depth:72.+3*depth)/4;
    const int first=int(std::nearbyint(stride));
    const int second=int(std::nearbyint(stride*2))-first;
    const int periodWidth=6*(first+second);
    const int left=(main?9:14)*(8-depth);
    const auto point=[&](int period,int step) {
        const int sample=samples[virion_native_graph::tableActiveStart+size_t(2*step)];
        return Point{2*(left+period*periodWidth+std::min(step,6)*first+std::max(0,step-6)*second),
                     pixelLevel(pair.baseline.plugin.get(sample),main?152:204)};
    };
    for(int period=0;period<2;++period)for(int step=0;step<12;++step) {
        const int slot=period*13+step;
        auto segment=centerline(frame[size_t(slot)]);
        if(period && !main)for(auto& vertex:segment)vertex.x+=576;
        check(segment==std::vector<Point>{point(period,step),point(period,step+1)},
              "the wavetable highlight matches the active baseline samples and focus");
    }
    const auto join=centerline(frame[12]);
    const auto firstEnd=point(0,12),secondStart=point(1,0);
    if(firstEnd==secondStart)check(join.empty(),"a continuous period needs no vertical join");
    else check(join==std::vector<Point>{firstEnd,secondStart},
               "a nonperiodic endpoint retains its vertical join");
    check(std::all_of(frame.begin()+25,frame.end(),[](const std::string& text){return text.empty();}),
          "the wavetable highlight clears its unused chunks");
}

void checkEnvelopeGeometry() {
    using namespace virion_envelope_plot;
    for(const int width:{280,1204}) {
        const bool summary=width==280;
        const int height=summary?70:112,handle=summary?1:24,lineWidth=summary?2:5;
        const auto attack=nativeAttack(width,height,handle,1.f);
        check(attack.peak.x==(summary?139:602) && attack.peak.y==handle,
              "the straight Attack meets the native Decay at its peak");
        std::string text="previous geometry";
        const float invalid=std::numeric_limits<float>::quiet_NaN();
        check(formatAttack(width,height,handle,lineWidth,invalid,0,text) && text.empty(),
              "nonfinite Attack clears its Path before converting geometry");
        check(formatFade(width,height,handle,lineWidth,.5f,.5f,invalid,.5f,0,text) && text.empty(),
              "nonfinite Sustain clears its Fade Path before converting geometry");
        for(int raw=0;raw<128;++raw)
            for(int part=0;part<kEnvelopeAttackPathCount;++part)
                check(formatAttack(width,height,handle,lineWidth,float(raw)/127.f,part,text) && text.size()<32,
                      "every Attack detent fits the native Path transport");
        for(int level=0;level<128;++level)for(int raw=0;raw<128;++raw) {
            const float sustain=float(level)/127.f,slope=Virion::envelopeSlopeHostValue(raw);
            for(float a:{0.f,.5f,1.f})for(float d:{0.f,.37f,1.f}) {
                const auto fade=correctedFade(width,height,handle,a,d,sustain,slope);
                const int dy=fade.line.peak.y-fade.line.start.y;
                const bool flat=raw==64 || (raw<64 && level==0) || (raw>64 && level==127);
                check(flat?dy==0:raw<64?dy>0:dy<0,
                      "every Fade detent follows its signed slope inside the envelope rails");
                check(fade.line.peak.y>=0 && fade.line.peak.y<=2*height &&
                      fade.line.peak.x<=4*fadeTileWidth(width),
                      "the Fade stays within the two native Path tiles");
                for(int part=0;part<kEnvelopePathsPerView-kEnvelopeAttackPathCount;++part)
                    check(formatFade(width,height,handle,lineWidth,a,d,sustain,slope,part,text) && text.size()<32,
                          "every Fade fits the native Path transport");
            }
        }
    }
}

void checkState(Fixture& baseline,Fixture& candidate,int preset) {
    const auto state=candidate.save(preset);
    check(state==baseline.save(preset),"live plots preserve durable project and preset state byte for byte");
    const std::string bytes(state.begin(),state.end());
    check(bytes.find("visual.")==std::string::npos,"Path carriers and selectors are absent from state records");
}
}

int main(int argc,char** argv) {
    using namespace virion;
    check(argc==3,"expected a packaged candidate and a disposable scalar fixture");
    checkEnvelopeGeometry();
    const auto candidateContent=std::filesystem::path(argv[1])/"Content";
    const auto baselineContent=std::filesystem::path(argv[2])/"Content";
    check(!std::filesystem::equivalent(candidateContent,baselineContent),"the scalar fixture is disposable");
    const auto marker="virion-all-plot-paths.profile";
    check(!std::filesystem::exists(baselineContent/marker),"the first instance starts with scalar graph semantics");
    for(const auto* profile:{"virion-wavetable-paths.profile","virion-mpc-parameters.profile"})
        std::filesystem::copy_file(candidateContent/profile,baselineContent/profile,std::filesystem::copy_options::overwrite_existing);
    setenv("MPC_PLUGIN_FOLDER",argv[2],1);
    Fixture baseline(false);
    // The SDK caches pluginFolder per process. Capture the first instance's
    // fixed profile before enabling Path transport for the second instance.
    std::filesystem::copy_file(candidateContent/marker,baselineContent/marker);
    Fixture candidate(true);
    Pair pair{baseline,candidate};

    check(baseline.effect->numParams==candidate.effect->numParams,"both roles use the exact same host projection");
    for(int index=0;index<candidate.effect->numParams;++index)
        check(baseline.plugin.canonicalHostParameter(index)==candidate.plugin.canonicalHostParameter(index),
              "Path transport leaves every physical parameter mapping intact");
    for(int parameter=0;parameter<kParamCount;++parameter)if(positions[size_t(parameter)]>=0) {
        const int index=candidate.physical(parameter);
        check(candidate.effect->dispatcher(candidate.effect,effCanBeAutomated,index,0,nullptr,0)==0,
              "no plot transport carrier is automatable");
    }

    Patch patch;
    patch.oscillator1=patch.oscillator2=patch.oscillator3=Waveform::classic;
    patch.classicShapes={.1,.45,.8};
    patch.oscillator3Routing=Oscillator3Routing::classic;
    patch.lfos[0].waveform=LfoWave::sine;
    patch.lfos[1].waveform=LfoWave::square;
    patch.filter1Mode=patch.filter2Mode=FilterMode::lowpass12;
    patch.filterCutoffLink=false;patch.cutoffHz=450;patch.cutoff2Hz=900;
    patch.resonanceQ=.8;patch.resonance2Q=1.3;patch.ti2ClassicFilters=false;
    baseline.prepare(patch);
    candidate.prepare(patch);
    pair.settle([&]{return candidate.host.commits.load()>=2;});
    for(int graph:{0,1,2})for(bool main:{false,true})checkScope(pair,graph,main);
    for(int graph:{5,6})checkScope(pair,graph,false);
    checkFilters(pair);
    auto project=baseline.save(0);
    checkState(baseline,candidate,0);
    checkState(baseline,candidate,1);

    const auto oldOsc1=candidate.scopeView(0,true);
    const auto oldOsc2=candidate.scopeView(1,false);
    pair.set(kClassicUIShapeParameters[0],84);
    pair.settle([&]{return candidate.scopeView(0,true)!=oldOsc1;});
    check(candidate.scopeView(1,false)==oldOsc2,"an OSC 1 shape edit leaves OSC 2 unchanged");
    for(bool main:{false,true})checkScope(pair,0,main);

    const auto classicMain=candidate.scopeView(0,true);
    const auto classicDetail=candidate.scopeView(0,false);
    pair.set(kOscillatorTypeParameters[0],1);
    pair.settle([&]{return candidate.scopeView(0,true)!=classicMain &&
                          candidate.scopeView(0,false)!=classicDetail;});
    for(bool main:{false,true})checkScope(pair,0,main);
    const auto hyperMain=candidate.scopeView(0,true);
    const auto hyperDetail=candidate.scopeView(0,false);
    pair.set(kHyperDensityParameters[0],100);
    pair.settle([&]{return candidate.scopeView(0,true)!=hyperMain &&
                          candidate.scopeView(0,false)!=hyperDetail;});
    for(bool main:{false,true})checkScope(pair,0,main);

    pair.set(kOscillator3ModeIndex,1);
    pair.settle([]{return true;});
    const auto slave=candidate.scopeView(2,false);
    pair.set(kClassicUIShapeParameters[1],90);
    pair.settle([&]{return candidate.scopeView(2,false)!=slave;});
    for(bool main:{false,true})checkScope(pair,2,main);
    pair.set(kOscillator3ModeIndex,0);
    pair.settle([]{return true;});
    for(bool main:{false,true}) {
        for(const auto& text:candidate.scopeView(2,main)) {
            const auto points=centerline(text);
            check(std::all_of(points.begin(),points.end(),[&](Point point){return point.y==points.front().y;}),
                  "an Off oscillator does not retain the previous waveform");
        }
    }

    pair.set(kOscillatorTypeParameters[0],2);
    pair.set(kWavetableIdParameters[0],1);
    pair.set(kWavetablePositionParameters[0],13);
    pair.settle([&]{return candidate.plugin.getBool(kNativeTableAvailableParameters[0]);});
    check(!candidate.plugin.getBool(kNativeTableSingleParameters[0]),"the authored table has multiple frames");
    for(bool main:{false,true})checkTable(pair,0,main);
    const auto table=candidate.scopeView(0,true);
    pair.set(kWavetablePositionParameters[0],86);
    pair.settle([&]{return candidate.scopeView(0,true)!=table;});
    for(bool main:{false,true})checkTable(pair,0,main);
    pair.set(kWavetableIdParameters[0],0);
    pair.settle([&]{return candidate.plugin.getBool(kNativeTableSingleParameters[0]);});
    for(bool main:{false,true})checkTable(pair,0,main);

    const auto sine=candidate.scopeView(5,false);
    const auto square=candidate.scopeView(6,false);
    pair.set(kLfoWaveBindings[0].editor,float(LfoWave::triangle));
    pair.settle([&]{return candidate.scopeView(5,false)!=sine;});
    checkScope(pair,5,false);
    const auto triangle=candidate.scopeView(5,false);
    int rate=0;
    while(rate<kParamCount && candidate.plugin.param(rate).id!="lfo0.rateHz")++rate;
    check(rate<kParamCount,"the first LFO rate control is available");
    pair.set(rate,2);
    pair.settle([]{return true;});
    check(candidate.scopeView(5,false)==triangle && candidate.scopeView(6,false)==square,
          "an LFO rate adjustment preserves the fixed-cycle plots on both channels");

    const auto initialFirst=candidate.filterView(3,true);
    const auto initialSecond=candidate.filterView(4,false);
    pair.set(kFilterBaseCutoffParameters[0],4500);
    pair.settle([&]{return candidate.filterView(3,true)!=initialFirst;});
    check(candidate.filterView(4,false)==initialSecond,"independent cutoff leaves the other filter unchanged");
    const auto first=candidate.filterView(3,true);
    for(int edit=0;edit<12;++edit) {
        pair.set(kFilterBaseQParameters[1],float(2+edit)/2.f);
        pair.render();
    }
    pair.settle([&]{return candidate.filterView(4,false)!=initialSecond;});
    check(candidate.filterView(3,true)==first,"resonance leaves the other filter unchanged");
    checkFilters(pair);
    checkState(baseline,candidate,0);
    checkState(baseline,candidate,1);
    baseline.restore(project,0);
    candidate.restore(project,0);
    pair.settle([&]{return candidate.scopeView(0,true)==oldOsc1 && candidate.scopeView(6,false)==square;});
    for(int graph:{0,1,2})for(bool main:{false,true})checkScope(pair,graph,main);
    checkFilters(pair);
    checkState(baseline,candidate,0);

    const auto counters=[&]{return std::array<uint64_t,4>{candidate.plugin.visualComputeCount(),
        candidate.host.commits.load(),candidate.host.pathCallbacks.load(),candidate.plugin.hostUpdateScanCount()};};
    const auto settled=counters();
    for(int visit=0;visit<50;++visit) {
        const int graph=visit%virion_native_graph::graphCount;
        if(graph==3 || graph==4) {
            for(bool main:{false,true})candidate.filterView(graph,main);
        } else {
            for(size_t chunk=0;chunk<scopeChunks;++chunk) {
                const size_t position=scopeSlot(graph,false,chunk);
                const int index=candidate.physical(parameterAt(position));
                const auto before=candidate.effect->getParameter(candidate.effect,index);
                centerline(display(candidate.effect,index));
                check(candidate.effect->getParameter(candidate.effect,index)==before,
                      "reading Path text does not mutate its invalidation value");
            }
        }
        const int index=candidate.physical(kFilterBaseCutoffParameters[0]);
        candidate.effect->setParameter(candidate.effect,index,candidate.effect->getParameter(candidate.effect,index));
        const auto tick=candidate.plugin.visualWorkerTick();
        pair.settle([&]{return candidate.plugin.visualWorkerTick()>=tick+2;});
        check(counters()==settled,"settled host revisits do not accumulate graph or notification work");
    }

    mpc::MidiEvent note{};
    note.size=3;note.data[0]=0x90;note.data[1]=60;note.data[2]=100;
    double energy=0;
    for(int block=0;block<48;++block) {
        pair.render(block==0?&note:nullptr);
        for(float sample:baseline.output[0]){check(std::isfinite(sample),"audio is finite");energy+=sample*sample;}
    }
    check(energy>0,"the equal stereo audio contains a sounding note");
    for(const auto& view:kEnvelopePlotBindings) {
        const auto inspect=[&](int part) {
            const int physical=candidate.physical(view.first+part);
            check(candidate.effect->dispatcher(candidate.effect,effCanBeAutomated,physical,0,nullptr,0)==0,
                  "envelope geometry is read-only to the host");
            char text[]="0.5";
            check(candidate.effect->dispatcher(candidate.effect,effString2Parameter,physical,0,text,0)==0,
                  "text entry cannot write envelope geometry");
            return display(candidate.effect,physical);
        };
        const auto current=candidate.host.envelopeCallbacks.load(std::memory_order_acquire);
        pair.set(view.attack,candidate.plugin.param(view.attack).toPlain(.63f));
        pair.settle([&]{return candidate.host.envelopeCallbacks.load(std::memory_order_acquire)>current;});
        const auto mask=inspect(0);
        check(mask.rfind("m 0 0 l ",0)==0 && mask.back()=='z',"the Attack mask stops at the live peak");
        pair.set(view.sustain,candidate.plugin.param(view.sustain).toPlain(.47f));
        for(int raw:{63,64,65}) {
            pair.set(view.slope,float(raw));
            const float sustain=candidate.plugin.getNormalised(view.sustain);
            const auto fade=virion_envelope_plot::correctedFade(view.width,view.height,view.handleSize,
                candidate.plugin.getNormalised(view.attack),candidate.plugin.getNormalised(view.decay),
                sustain,Virion::envelopeSlopeHostValue(raw));
            check(raw<64?fade.line.peak.y>fade.line.start.y:raw>64?fade.line.peak.y<fade.line.start.y:
                  fade.line.peak.y==fade.line.start.y,"Fade raster direction follows Slope and Hold is exactly level");
            bool visible=false;
            for(int part=kEnvelopeAttackPathCount;part<kEnvelopePathsPerView;++part) {
                const auto text=inspect(part);
                if(!text.empty()) { visible=true;check(text.front()=='m' && text.back()=='z',"Fade publishes closed Path geometry"); }
            }
            check(visible && inspect(0)==mask,"Fade redraw leaves the live straight Attack in place");
        }
    }
    checkState(baseline,candidate,0);
    std::cout<<"PASS: live MAIN and detail Paths for OSC 1-3, wavetable highlight, both LFOs and coherent filters; "
        "linear Attack, signed Fade, 50 quiet host revisits, exact stereo audio and durable state\n";
}
