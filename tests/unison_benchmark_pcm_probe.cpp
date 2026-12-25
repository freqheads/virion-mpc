// Deterministic Virion fixtures for the exact authored native timing recipes.
// DSP Lab owns compilation, capture, byte comparison and temporary cleanup.
#include <virion/engine.hpp>
#include <virion/presets.hpp>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <memory>

namespace {
void check(bool value){if(!value)std::exit(2);}
}
int main() {
    for(const auto preset:{"init","brass","motion"})for(unsigned unison:{1u,8u})for(unsigned notes:{1u,16u}) {
        auto engine=std::make_unique<virion::Engine>(48000);
        auto patch=virion::presets::make(preset);patch.unison=virion::UnisonCount(unison);
        check(engine->setSharedUnisonFilter(true));check(engine->setAdaptivePolyphony(false));
        check(engine->setPatch(patch));engine->setTempo(120);engine->prepare(48000);
        for(unsigned note=0;note<notes;++note)engine->noteOn(48+int(note),100);
        std::array<float,128> left{},right{};
        for(unsigned first=0;first<48000;first+=128) {
            const auto frames=std::min(128u,48000-first);
            engine->render(left.data(),right.data(),frames);
        }
        for(unsigned first=0;first<48000*3;first+=128) {
            const auto frames=std::min(128u,48000*3-first);
            engine->render(left.data(),right.data(),frames);
            check(std::fwrite(left.data(),sizeof(float),frames,stdout)==frames);
            check(std::fwrite(right.data(),sizeof(float),frames,stdout)==frames);
        }
        const std::array<std::uint64_t,2> occupancy{{engine->activePolyphonicNotes(),engine->activeSynthesisVoices()}};
        check(occupancy[0]==notes && occupancy[1]==notes*unison);
        check(std::fwrite(occupancy.data(),sizeof(occupancy[0]),occupancy.size(),stdout)==occupancy.size());
    }
}
