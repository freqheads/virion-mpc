#define VIRION_ADAPTER_TEST
#include "../../mpc/Virion/src/Virion.cpp"
#include <charconv>
#include <iostream>
#include <iomanip>
#include <string_view>
static int emitDenseTableSamples(unsigned slices) {
    auto plugin=std::make_unique<Virion>(false);
    constexpr unsigned intervals=12;
    const virion::Patch reference;
    std::cout<<std::setprecision(9)<<'[';
    for(unsigned id=0;id<virion::WavetableLibrary::tableCount;++id) {
        const auto table=plugin->previewTableReference(id);
        if(id)std::cout<<',';
        if(table.frames()<=1){std::cout<<"null";continue;}
        std::cout<<'[';
        for(unsigned layer=0;layer<slices;++layer) {
            if(layer)std::cout<<',';
            std::cout<<'[';
            const double depth=double(layer)/(slices-1);
            for(unsigned point=0;point<=intervals;++point) {
                if(point)std::cout<<',';
                const double sample=table.sample(reference,0,double(point)/intervals,depth,true);
                const double level=virion_native_graph::tableProjection(sample,depth);
                constexpr int levels=virion_native_graph::levels;
                std::cout<<float(virion_visual::quantize(level,levels))/float(levels-1);
            }
            std::cout<<']';
        }
        std::cout<<']';
    }
    std::cout<<"]\n";
    return 0;
}

static int emitStoredWavePlots(const char* path) {
    using namespace virion_native_graph;
    using virion::Waveform;
    auto plugin=std::make_unique<Virion>(false);
    const auto* oscillators=plugin->previewOscillatorTables();
    const bool hyper=oscillators && oscillators->hasSubMix && oscillators->hasPitchWarp;
    std::ofstream output(path,std::ios::binary);
    output.write(StoredWavePlots::magic,sizeof(StoredWavePlots::magic));
    const auto word=[&](uint16_t value) {
        const unsigned char little[]{static_cast<unsigned char>(value),static_cast<unsigned char>(value>>8)};
        output.write(reinterpret_cast<const char*>(little),sizeof(little));
    };
    word(oscillators && oscillators->hasClassic);
    word(hyper);
    for(unsigned id=0;id<StoredWavePlots::tableCount;++id) {
        const auto source=plugin->previewTableReference(id);
        word(uint16_t(source.frames() | (source.decoded?512u:0u)));
    }
    for(unsigned id=0;id<StoredWavePlots::classicCount+2;++id) {
        for(unsigned point=0;point<StoredWavePlots::phases;++point) {
            const double phase=double(point)/StoredWavePlots::phases;
            const auto value=id<StoredWavePlots::classicCount?plugin->previewClassicSpectrum(id,phase):
                virion::Oscillator::raw(id==StoredWavePlots::classicCount?Waveform::sine:Waveform::triangle,phase,.5);
            word(StoredWavePlots::encode(value));
        }
    }
    if(hyper) {
        const auto raw=[](unsigned index){return std::min(index*StoredWavePlots::hyperStep,127u);};
        std::array<float,virion_visual::wavePoints+1> samples{};
        for(unsigned density=0;density<StoredWavePlots::hyperSize;++density)
            for(unsigned spread=0;spread<StoredWavePlots::hyperSize;++spread)
                for(unsigned sync=0;sync<StoredWavePlots::hyperSize;++sync) {
                    hyperSawScope(samples.data(),*oscillators,raw(density),raw(spread),raw(sync));
                    for(float sample:samples)word(uint16_t(virion_visual::quantize(sample,levels)));
                }
    }
    for(unsigned id=0;id<StoredWavePlots::tableCount;++id) {
        const auto source=plugin->previewTableReference(id);
        const unsigned count=unsigned(source.frames());
        const unsigned phases=count==1?StoredWavePlots::pwmPhases:StoredWavePlots::phases;
        for(unsigned frame=0;frame<count;++frame) {
            for(unsigned point=0;point<phases;++point) {
                const double phase=double(point)/phases;
                double value;
                if(source.decoded) {
                    const auto& table=source.decoded->waves[id];
                    auto controls=virion::ti2::waveControls(table,17,0,0);
                    // Store each frame on its own. Position supplies the blend at display time.
                    controls.blend=0;
                    controls.center+=frame*table.stride;
                    value=virion::ti2::waveSample(table,virion::ti2::oscillatorPhaseWord(phase),controls)/8388608.;
                } else {
                    const double position=count==1?0.:double(frame)/(count-1);
                    value=source.sample(virion::Patch{},0,phase,position,true);
                }
                word(StoredWavePlots::encode(value));
            }
        }
    }
    output.close();
    if(!output){std::cerr<<"Could not write oscillator plot samples\n";return 7;}
    return 0;
}

int main(int argc,const char* argv[]) {
    if(argc==3 && std::string_view(argv[1])=="--stored-wave-plots")return emitStoredWavePlots(argv[2]);
    if(argc==2 && std::string_view(argv[1])=="--lfo-plot-samples") {
        auto plugin=std::make_unique<Virion>(false);
        std::cout<<std::setprecision(9)<<'[';
        for(int wave=0;wave<virion_adaptive_plot::lfoChoices;++wave) {
            std::array<float,virion_visual::wavePoints+1> samples{};
            virion_native_graph::lfoScope(samples.data(),virion::LfoWave(wave),plugin->previewOscillatorTables());
            if(wave)std::cout<<',';
            std::cout<<'[';
            for(size_t i=0;i<samples.size();++i) {
                if(i)std::cout<<',';
                std::cout<<samples[i];
            }
            std::cout<<']';
        }
        std::cout<<"]\n";
        return 0;
    }
    if(argc>=2 && std::string_view(argv[1])=="--dense-table-samples") {
        unsigned slices=100;
        if(argc==3) {
            const std::string_view count=argv[2];
            const auto parsed=std::from_chars(count.data(),count.data()+count.size(),slices);
            if(parsed.ec!=std::errc{} || parsed.ptr!=count.data()+count.size() || slices<2)return 6;
        } else if(argc!=2) return 6;
        return emitDenseTableSamples(slices);
    }
    // Capture canonical graph samples by visiting the logical preview pages.
    auto plugin=std::make_unique<Virion>(false);plugin->prepare(48000,128);
    std::array<float,128> l{},r{};float* outputs[]{l.data(),r.data()};
    mpc::ProcessContext ctx;ctx.outputs=outputs;ctx.numOutputs=2;ctx.numFrames=128;ctx.sampleRate=48000;
    const auto capturePage=[&](int page) {
        plugin->set(kUIPageIndex,float(page));
        for(int n=0;n<400;++n) {
            plugin->process(ctx);
            if(plugin->visualsReady())return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        return false;
    };
    for(int program=0;program<plugin->numPrograms();++program) {
        plugin->setProgram(program);plugin->reset();plugin->process(ctx);
        if(!plugin->ready()){std::cerr<<"EDM preset resource failure: "<<plugin->programName(program)<<'\n';return 1;}
    }
    plugin->setProgram(0);plugin->reset();
    for(size_t osc=0;osc<3;++osc)for(int table=0;table<100;++table) {
        plugin->set(kWavetableIdParameters[osc],float(table));plugin->process(ctx);
        if(!plugin->ready() || plugin->getInt(kOscillatorModeParameters[osc])!=4){std::cerr<<"Wavetable selection failure\n";return 3;}
    }
    plugin->setProgram(0);plugin->reset();
    for(const int page:{1,6,10})if(!capturePage(page)){std::cerr<<"Visual frame did not settle\n";return 2;}
    std::cout<<"{\"presets_checked\":"<<plugin->numPrograms()
             <<",\"program\":"<<std::quoted(plugin->displayText(kBrowserCurrentIndex))
             <<",\"program_category\":"<<std::quoted(plugin->displayText(kBrowserCurrentCategoriesIndex))
             <<",\"program_user\":"<<(plugin->isUserPreset(plugin->currentProgram())?"true":"false")
             <<",\"browser_count\":"<<std::quoted(plugin->displayText(kBrowserCountIndex))
             <<",\"program_names\":[";
    for(int i=0;i<plugin->numPrograms();++i){if(i)std::cout<<',';std::cout<<std::quoted(plugin->programName(i));}
    std::cout<<"],\"program_categories\":[";
    for(int i=0;i<plugin->numPrograms();++i) {
        if(i)std::cout<<',';
        std::cout<<std::quoted(plugin->browserCategoryText(i));
    }
    std::cout<<"],\"program_users\":[";
    for(int i=0;i<plugin->numPrograms();++i) {
        if(i)std::cout<<',';
        std::cout<<(plugin->isUserPreset(i)?"true":"false");
    }
    std::cout<<"],\"program_favorites\":[";
    const auto favorites=plugin->previewPresetFavorites();
    for(size_t i=0;i<favorites.size();++i) {
        if(i)std::cout<<',';
        std::cout<<(favorites[i]?"true":"false");
    }
    std::cout<<"],\"values\":[";
    const auto eqBands=plugin->audibleEqualizerBands();
    const auto eqRate=plugin->audibleSampleRate();
    const auto eqResponse=virion_visual::equalizerResponse(eqBands,eqRate);
    for(int i=0;i<plugin->numParams();++i) {
        if(i)std::cout<<',';
        const float value=Virion::isEQResponse(i)?eqResponse[size_t(i-kFirstEQResponseParameter)]:plugin->get(i);
        std::cout<<std::setprecision(10)<<value;
    }
    std::cout<<"],\"eq_curve\":[";
    virion_visual::EqualizerPlot eqPlot;
    const auto paths=eqPlot.response(eqBands,eqRate);
    bool first=true;
    constexpr double pathScale=virion_editor_plot::coordinateScale;
    for(size_t i=0;i<paths.size();++i) {
        if(!paths[i])continue;
        const auto start=virion_editor_plot::readPoint(paths[i],0);
        const auto end=virion_editor_plot::readPoint(paths[i],1);
        const auto origin=i/virion_visual::eqSegmentsPerTile*virion_visual::eqTileWidth;
        if(!first)std::cout<<',';
        first=false;
        std::cout<<'['<<origin+start.x/pathScale<<','<<start.y/pathScale<<','
                 <<origin+end.x/pathScale<<','<<end.y/pathScale<<']';
    }
    std::cout<<"],\"soft_knobs\":[";
    plugin=std::make_unique<Virion>(true);plugin->prepare(48000,128);
    for(int slot=0;slot<virion_ti_soft::count;++slot) {
        if(slot)std::cout<<',';
        std::cout<<"{\"label\":"<<std::quoted(plugin->displayText(virion_ti_soft::caption(slot)))
                 <<",\"value\":"<<std::quoted(plugin->displayText(virion_ti_soft::readout(slot)))
                 <<",\"available\":"<<(plugin->previewSoftKnobEnabled(slot)?"true":"false")
                 <<",\"normal\":"<<plugin->previewSoftKnobNormal(slot)<<'}';
    }
    std::cout<<"],\"table_values\":[";
    const auto captureAutomatic=[&] {
        for(int n=0;n<400;++n) {
            plugin->process(ctx);
            if(plugin->visualsReady())return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        return false;
    };
    for(size_t osc=0;osc<3;++osc) {
        plugin->set(kWavetableIdParameters[osc],float(5+osc*20));
        plugin->set(kWavetablePositionParameters[osc],58.f);
    }
    if(!captureAutomatic())return 4;
    for(int i=0;i<plugin->numParams();++i){if(i)std::cout<<',';std::cout<<std::setprecision(10)<<plugin->get(i);}
    std::cout<<"],\"grain_values\":[";
    for(size_t osc=0;osc<3;++osc)plugin->set(kOscillatorTypeParameters[osc],float(osc<2?4+osc:7));
    if(!captureAutomatic())return 5;
    for(int i=0;i<plugin->numParams();++i){if(i)std::cout<<',';std::cout<<std::setprecision(10)<<plugin->get(i);}
    std::cout<<"]}\n";
}
