#include "virion/engine.hpp"
#include "virion/preset_io.hpp"
#include "allocation_probe.hpp"
#include <array>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <limits>
#include <memory>
#include <sstream>
#include <vector>

namespace {
using Backend=virion::WavetableBackend;
constexpr std::size_t frames=2048;
constexpr double lookupTolerance=2e-6;
void check(bool condition,const char* message) {
    if(!condition){std::cerr<<message<<'\n';std::exit(1);}
}
std::vector<std::vector<float>> materials(std::size_t size) {
    std::vector<std::vector<float>> result(3,std::vector<float>(size));
    for(std::size_t i=0;i<size;++i) {
        const double phase=2*virion::pi*i/size;
        result[0][i]=static_cast<float>(.75*std::sin(phase)+.125*std::sin(7*phase));
        result[1][i]=static_cast<float>(.4*std::cos(3*phase)-.25*std::sin(11*phase));
        result[2][i]=static_cast<float>(.6*std::sin(2*phase)+.1*std::cos(13*phase));
    }
    return result;
}
void lookupChecks(bool available) {
    virion::Wavetable empty;
    check(empty.sample(0,0,0)==0,"Empty table is silent");
    std::size_t differing=0;
    const double nan=std::numeric_limits<double>::quiet_NaN();
    const double infinity=std::numeric_limits<double>::infinity();
    const std::array<double,12> phases{{-2.37,-1,-.125,0,.000013,.125,.333333,.5,
        std::nextafter(1.0,0.0),1,4.123456,nan}};
    const std::array<double,10> increments{{0,.001,.45/128*.99999,.45/128*1.00001,
        .014731,.45,-.45,nan,infinity,-infinity}};
    const std::array<double,10> positions{{-1,0,.137,.25,.5,.99999,1,2,nan,infinity}};
    for(const auto size:{64u,256u,4096u}) {
        virion::Wavetable table;
        check(table.prepare(materials(size)),"Synthetic independent frames prepare");
        for(const auto phase:phases)for(const auto increment:increments)
            for(const auto position:positions)for(const auto interpolate:{false,true}) {
                const auto implicit=table.sample(phase,increment,position,interpolate);
                const auto scalar=table.sample(phase,increment,position,interpolate,Backend::scalar);
                check(std::memcmp(&implicit,&scalar,sizeof scalar)==0,"Explicit scalar preserves default lookup bits");
                if(available) {
                    const auto candidate=table.sample(phase,increment,position,interpolate,Backend::vitalFloat4);
                    check(std::isfinite(candidate),"Candidate handles bounded/nonfinite control inputs");
                    check(std::abs(candidate-scalar)<=lookupTolerance,"Float4 lookup exceeds declared synthetic absolute error bound");
                    differing+=candidate!=scalar;
                }
            }
        for(const auto backend:available?std::vector<Backend>{Backend::scalar,Backend::vitalFloat4}:
                                         std::vector<Backend>{Backend::scalar}) {
            check(table.sample(-.125,.01,.37,true,backend)==table.sample(.875,.01,.37,true,backend),"Negative phase wraps exactly");
            check(table.sample(.123,.01,.25,false,backend)==table.sample(.123,.01,0,false,backend),"Stepped frame selection keeps first frame");
            check(table.sample(nan,.01,.25,true,backend)==table.sample(0,.01,.25,true,backend),"Nonfinite phase uses zero");
            check(table.sample(.123,nan,.25,true,backend)==table.sample(.123,0,.25,true,backend),"Nonfinite increment uses zero");
            check(table.sample(.123,.01,nan,true,backend)==table.sample(.123,.01,0,true,backend),"Nonfinite frame position uses zero");
            allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
            volatile double checksum=0;
            for(unsigned i=0;i<4096;++i)checksum+=table.sample(i*.000173,.017,.37,true,backend);
            allocation_probe::trackAllocations=false;
            check(allocation_probe::allocations==0&&std::isfinite(checksum),"Lookup allocates no memory");
        }
        bool rejected=false;
        try{table.sample(.25,.01,.5,true,static_cast<Backend>(99));}
        catch(const std::invalid_argument&){rejected=true;}
        check(rejected,"Unknown explicit lookup backend is rejected");
        if(!available) {
            rejected=false;
            try{table.sample(.25,.01,.5,true,Backend::vitalFloat4);}
            catch(const std::invalid_argument&){rejected=true;}
            check(rejected,"Unavailable Vital lookup cannot silently fall back");
        }
    }
    if(available)check(differing>0,"Candidate must actually exercise float corner arithmetic");
    virion::Wavetable constant;
    check(constant.prepare({std::vector<float>(64,2.5f)}),"Single constant frame prepares");
    if(available)check(constant.sample(.37,.45,1,true,Backend::vitalFloat4)==2.5,"Coincident frame/mip corners preserve constant exactly");
}

virion::Patch patch(bool classic=false) {
    virion::Patch result;
    result.oscillator1=classic?virion::Waveform::classic:virion::Waveform::wavetable;
    result.oscillator2=virion::Waveform::sine;
    result.oscillatorMix=0;
    result.wavetableIds[0]=0;result.wavetablePositions[0]=.371;
    result.classicWaveIds[0]=2;result.classicShapes[0]=0;
    result.filter1Mode=result.filter2Mode=virion::FilterMode::bypass;
    result.filterEnvelopeOctaves=0;result.keyTracking=0;result.velocityToCutoff=0;
    result.gain=.1;result.subLevel=0;result.noiseLevel=0;
    result.amplitude={.001,.01,.7,.005};
    result.unison=virion::UnisonCount::three;result.unisonDetuneCents=7;result.unisonStereoSpread=.6;
    return result;
}
std::unique_ptr<virion::Engine> configured(const virion::WavetableLibrary& library,
                                         const virion::ClassicWaveLibrary& classics,
                                         Backend backend,bool classic=false) {
    auto result=std::make_unique<virion::Engine>(48000);
    check(result->setWavetables(&library)&&result->setClassicWaveforms(&classics),"Shared synthetic libraries bind");
    check(result->setPatch(patch(classic)),"Synthetic portable-table patch binds");
    check(result->setWavetableBackend(backend),"Selected engine backend is available");
    result->prepare(48000);
    check(result->wavetableBackend()==backend,"prepare preserves instance backend");
    return result;
}
struct Audio {std::vector<float> left=std::vector<float>(frames),right=std::vector<float>(frames);};
const std::array<virion::Event,6> events{{
    {0,virion::EventType::noteOn,60,100},{37,virion::EventType::modWheel,0,.7},
    {128,virion::EventType::pitchBend,0,.2},{511,virion::EventType::noteOn,67,81},
    {1001,virion::EventType::noteOff,60,0},{1499,virion::EventType::noteOff,67,0}}};
void render(virion::Engine& engine,Audio& audio,std::size_t block) {
    std::size_t next=0;
    bool valid=true;
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
    for(std::size_t position=0;position<frames;) {
        const auto count=std::min(block,frames-position);
        std::array<virion::Event,events.size()> local{};std::size_t used=0;
        while(next<events.size()&&events[next].offset<=position+count) {
            local[used]=events[next++];local[used++].offset-=position;
        }
        valid=engine.renderEvents(audio.left.data()+position,audio.right.data()+position,count,local.data(),used)&&valid;
        position+=count;
    }
    engine.panic();
    allocation_probe::trackAllocations=false;
    check(valid&&allocation_probe::allocations==0,"Event render and panic allocate no memory");
}
bool identical(const Audio& a,const Audio& b) {
    return std::memcmp(a.left.data(),b.left.data(),frames*sizeof(float))==0&&
           std::memcmp(a.right.data(),b.right.data(),frames*sizeof(float))==0;
}
void engineChecks(bool available) {
    virion::WavetableLibrary library;virion::ClassicWaveLibrary classics;
    check(library.tables[0].prepare(materials(256))&&classics.tables[2].prepare(materials(256)),"Portable table fixtures prepare");
    for(const auto classic:{false,true}) {
        auto implicit=configured(library,classics,Backend::scalar,classic);
        auto explicitScalar=configured(library,classics,Backend::scalar,classic);
        Audio reference,other;
        render(*implicit,reference,frames);render(*explicitScalar,other,128);
        check(identical(reference,other),"Scalar/default rendering retains block-consistent bits");
        double energy=0;for(const auto sample:reference.left)energy+=sample*sample;
        check(energy>.001,"Portable oscillator fixture must be audible");
        if(available) {
            auto candidate=configured(library,classics,Backend::vitalFloat4,classic);
            auto isolated=configured(library,classics,Backend::scalar,classic);
            check(isolated->wavetableBackend()==Backend::scalar,"Backend choice is instance-local for shared table resources");
            Audio whole,split;
            render(*candidate,whole,frames);
            for(const auto block:{1u,37u,128u,511u}) {
                // Preserve the engine's existing free-running clock lifetime:
                // compare equal fresh instances, not a reused clock after prepare.
                auto fragmented=configured(library,classics,Backend::vitalFloat4,classic);
                render(*fragmented,split,block);
                check(identical(whole,split),"Vital event output is invariant to callback size");
            }
            for(std::size_t i=0;i<frames;++i) {
                check(std::isfinite(whole.left[i])&&std::isfinite(whole.right[i]),"Candidate engine remains finite");
                check(std::abs(whole.left[i]-reference.left[i])<=lookupTolerance&&
                      std::abs(whole.right[i]-reference.right[i])<=lookupTolerance,"Candidate exceeds declared low-gain bypass-render error bound");
            }
            const auto selected=candidate->wavetableBackend();
            candidate->panic();check(candidate->wavetableBackend()==selected,"panic preserves backend selection");
        }
    }
    auto engine=std::make_unique<virion::Engine>();
    check(engine->wavetableBackend()==Backend::scalar,"New instances always default to scalar");
    const auto initial=engine->patch();
    check(!engine->setWavetableBackend(static_cast<Backend>(99))&&engine->wavetableBackend()==Backend::scalar,"Invalid backend leaves instance unchanged");
    check(engine->setWavetableBackend(Backend::vitalFloat4)==available,"Unavailable backend returns false");
    check(virion::samePatch(initial,engine->patch()),"Backend selection does not change canonical patch");
    std::ostringstream before;check(virion::savePreset(before,engine->patch()),"Preset serializes before backend toggle");
    check(engine->setWavetableBackend(Backend::scalar),"Scalar backend is always selectable while inactive");
    engine->noteOn(60,100);
    check(!engine->setWavetableBackend(Backend::vitalFloat4)&&engine->wavetableBackend()==Backend::scalar,"Cannot enable Vital while voices are active");
    engine->panic();
    if(available) {
        check(engine->setWavetableBackend(Backend::vitalFloat4),"Vital enables after panic");
        engine->noteOn(60,100);
        check(!engine->setWavetableBackend(Backend::scalar)&&engine->wavetableBackend()==Backend::vitalFloat4,"Cannot switch active backend");
        engine->panic();engine->prepare(44100);
        check(engine->wavetableBackend()==Backend::vitalFloat4,"Rate preparation retains backend selection");
    }
    std::ostringstream after;check(virion::savePreset(after,engine->patch()),"Preset serializes after backend toggle");
    check(before.str()==after.str(),"Backend choice is absent from preset state");
}
} // namespace

int main() {
    const bool available=virion::wavetableBackendAvailable(Backend::vitalFloat4);
    check(virion::wavetableBackendAvailable(Backend::scalar)&&
          !virion::wavetableBackendAvailable(static_cast<Backend>(99)),"Backend availability rejects unknown enum");
    lookupChecks(available);engineChecks(available);
    std::cout<<"PASS: "<<(available?"optional Vital float4":"default scalar-only")
             <<" lookup bounds, event/block consistency, zero allocations, setup guards and preset isolation\n";
}
