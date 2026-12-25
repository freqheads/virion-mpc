#include "virion/engine.hpp"
#include "virion/preset_io.hpp"
#include "virion/presets.hpp"
#include "patch_files.hpp"
#include <chrono>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

int main(int argc, char** argv) {
    try {
        const auto number = [](const char* value, int low, int high) {
            const std::string text(value);
            if (text.empty() || text.find_first_not_of("0123456789") != std::string::npos)
                throw std::runtime_error("Expected integer");
            const int result = std::stoi(text);
            if (result < low || result > high) throw std::runtime_error("Argument outside range");
            return result;
        };
        std::string envelopePath,filterPath,wavePath,oscillatorPath;
        std::string wavetableBackend="scalar";bool explicitWavetableBackend=false;
        int firstNote=48,unisonOverride=0;bool explicitFirstNote=false;
        bool sharedFilter=false, adaptivePolyphony=false;
        const auto toggle = [](const char* value) {
            const std::string text(value);
            if (text == "0") return false;
            if (text == "1") return true;
            throw std::runtime_error("Expected 0 or 1");
        };
        while(argc>=3) {
            const std::string flag(argv[argc-2]);
            if(flag=="--wavetable-backend"&&!explicitWavetableBackend) {
                wavetableBackend=argv[argc-1];explicitWavetableBackend=true;
                if(wavetableBackend!="scalar"&&wavetableBackend!="vital-float4")
                    throw std::runtime_error("Wavetable backend must be scalar or vital-float4");
                if(wavetableBackend=="vital-float4"&&!virion::wavetableBackendAvailable(virion::WavetableBackend::vitalFloat4))
                    throw std::runtime_error("Vital wavetable backend is not compiled in");
            }
            else if(flag=="--shared-filter") sharedFilter=toggle(argv[argc-1]);
            else if(flag=="--adaptive-polyphony") adaptivePolyphony=toggle(argv[argc-1]);
            else if(flag=="--first-note"&&!explicitFirstNote){firstNote=number(argv[argc-1],0,127);explicitFirstNote=true;}
            else if(flag=="--unison"&&!unisonOverride)unisonOverride=number(argv[argc-1],1,int(virion::Engine::maxUnisonVoicesPerNote));
            else if(flag=="--ti2-envelopes" && envelopePath.empty())envelopePath=argv[argc-1];
            else if(flag=="--ti2-oscillators" && oscillatorPath.empty())oscillatorPath=argv[argc-1];
            else if(flag=="--ti2-waves" && wavePath.empty())wavePath=argv[argc-1];
            else if(flag=="--ti2-filters" && filterPath.empty())filterPath=argv[argc-1];
            else break;
            argc-=2;
        }
        if (argc < 7 || argc > 11) throw std::runtime_error(
            "Usage: benchmark factory-name|preset|bank rate block notes seconds trials [arp-library|-] [wavetable-library|-] [classic-library|-] [patch-index] [--ti2-envelopes private-resource] [--ti2-filters private-resource] [--ti2-waves private-resource] [--ti2-oscillators private-resource] [--first-note midi-note] [--unison 1..8] [--wavetable-backend scalar|vital-float4] [--shared-filter 0|1] [--adaptive-polyphony 0|1]");
        const int rate = number(argv[2], 8000, 192000), block = number(argv[3], 1, 65536);
        const int voices = number(argv[4], 0, 16), seconds = number(argv[5], 1, 600), trials = number(argv[6], 1, 30);
        if(voices&&firstNote+voices-1>127)throw std::runtime_error("Requested note range exceeds MIDI127");
        virion::Patch patch;
        double tempo=120;
        const auto selected = argc>=11 ? static_cast<std::size_t>(number(argv[10],0,4095)) : 0;
        const std::string name(argv[1]);
        if (std::find(virion::presets::names.begin(), virion::presets::names.end(), name) != virion::presets::names.end()) {
            if(selected) throw std::runtime_error("Factory preset index must be zero");
            patch = virion::presets::make(name);
        } else {
            std::string error;std::vector<std::string> warnings;
            if(!cli::patch(name,selected,patch,tempo,warnings,error)) throw std::runtime_error(error);
            for(const auto& warning:warnings) std::cerr << "Import: " << warning << '\n';
        }
        virion::ArpPatternLibrary arpPatterns; virion::WavetableLibrary wavetables; virion::ClassicWaveLibrary classicWaves;
        bool haveArp = false, haveWaves = false, haveClassic = false;
        if (argc >= 8 && std::string(argv[7]) != "-") {
            std::ifstream library(argv[7]); std::string error;
            if (!virion::loadArpPatterns(library, arpPatterns, &error)) throw std::runtime_error(error);
            haveArp = true;
        }
        if (argc >= 9 && std::string(argv[8]) != "-") {
            std::ifstream library(argv[8], std::ios::binary); std::string error;
            if (!virion::loadWavetables(library, wavetables, &error)) throw std::runtime_error(error);
            haveWaves = true;
        }
        if (argc >= 10 && std::string(argv[9]) != "-") {
            std::ifstream library(argv[9], std::ios::binary); std::string error;
            if (!virion::loadClassicWaveforms(library, classicWaves, &error)) throw std::runtime_error(error);
            haveClassic = true;
        }
        virion::ti2::EnvelopeTables envelopeTables;virion::ti2::FilterTables filterTables;
        if(!envelopePath.empty()) {
            std::ifstream resource(envelopePath);std::string error;
            if(!virion::ti2::loadEnvelopeTables(resource,envelopeTables,&error)||!envelopeTables.hasSustainSlope)
                throw std::runtime_error("TI2 envelope resource requires valid version 2 tables: "+error);
        }
        if(!filterPath.empty()) {
            std::ifstream resource(filterPath);std::string error;
            if(!virion::ti2::loadFilterTables(resource,filterTables,&error))
                throw std::runtime_error("TI2 filter resource: "+error);
        }
        virion::ti2::OscillatorTables oscillatorTables;
        if(!oscillatorPath.empty()) {
            std::ifstream resource(oscillatorPath);std::string error;
            if(!virion::ti2::loadOscillatorTables(resource,oscillatorTables,&error))throw std::runtime_error(error);
        }
        virion::ti2::WaveLibrary originalWaves;
        if(!wavePath.empty()) {
            std::ifstream resource(wavePath);std::string error;
            if(!virion::ti2::loadWaveLibrary(resource,originalWaves,&error))throw std::runtime_error(error);
        }
        const auto originalUnison=patch.unison;
        if(unisonOverride)patch.unison=virion::UnisonCount(unisonOverride);
        std::vector<float> left(static_cast<std::size_t>(block)), right(static_cast<std::size_t>(block));
        std::cout<<std::setprecision(17);
        std::cout << "{\"engine\":\"virion\",\"rate\":" << rate << ",\"block\":" << block
                  << ",\"unison_lanes_per_note\":" << static_cast<int>(patch.unison) << ",\"voices\":" << voices << ",\"audio_seconds\":" << seconds << ",\"first_note\":" << firstNote
                  << ",\"requested_notes\":"<<voices<<",\"original_unison\":"<<int(originalUnison)
                  << ",\"unison_override\":"<<unisonOverride
                  << ",\"wavetable_backend\":\"" << wavetableBackend << '"'
                  << ",\"ti2_oscillator_resource\":" << (!oscillatorPath.empty()?"true":"false")
                  << ",\"ti2_oscillator_resource_version\":" << (oscillatorPath.empty()?0:oscillatorTables.hasRawPitch?9:oscillatorTables.hasClassicPitch?8:oscillatorTables.hasOutputHighpass?7:oscillatorTables.hasMix?6:oscillatorTables.hasGrain?5:oscillatorTables.hasPitchWarp?4:oscillatorTables.hasClassic?3:oscillatorTables.hasSubMix?2:1)
                  << ",\"ti2_wave_resource\":" << (!wavePath.empty()?"true":"false")
                  << ",\"ti2_envelope_resource\":" << (!envelopePath.empty()?"true":"false")
                  << ",\"ti2_filter_resource_version\":" << (filterPath.empty()?0:filterTables.hasParallelMix?3:filterTables.hasAnalog?2:1)
                  << ",\"shared_filter\":" << (sharedFilter?"true":"false")
                  << ",\"adaptive_polyphony\":" << (adaptivePolyphony?"true":"false")
                  << ",\"trials\":[";
        for (int trial = 0; trial < trials; ++trial) {
            virion::Engine engine(static_cast<double>(rate));
            if (!engine.setSharedUnisonFilter(sharedFilter) ||
                !engine.setAdaptivePolyphony(adaptivePolyphony))
                throw std::runtime_error("Unable to configure the benchmark voice policies");
            if(!engine.setWavetableBackend(wavetableBackend=="scalar"?virion::WavetableBackend::scalar:virion::WavetableBackend::vitalFloat4))
                throw std::runtime_error("Wavetable backend selection failed");
            if (haveArp) engine.setArpPatterns(&arpPatterns);
            if (haveWaves) engine.setWavetables(&wavetables);
            if (haveClassic) engine.setClassicWaveforms(&classicWaves);
            if(!oscillatorPath.empty() && !engine.setTI2OscillatorTables(oscillatorTables))throw std::runtime_error("Incompatible TI2 oscillator resource/rate");
            if(!wavePath.empty() && !engine.setTI2Waves(originalWaves))throw std::runtime_error("Incompatible TI2 wave resource");
            if(!envelopePath.empty() && !engine.setTI2EnvelopeTables(envelopeTables))
                throw std::runtime_error("TI2 envelope resource/rate is incompatible");
            if(!filterPath.empty() && !engine.setTI2FilterTables(filterTables))
                throw std::runtime_error("TI2 filter resource/rate is incompatible");
            if (!engine.setPatch(patch)) throw std::runtime_error("Required patch resource missing");
            engine.setTempo(tempo);
            engine.prepare(static_cast<double>(rate));
            for (int i = 0; i < voices; ++i) engine.noteOn(firstNote + i, 100);
            // One second of sounding warmup outside the measured region.
            for (int frame = 0; frame < rate;) {
                const int count = std::min(block, rate - frame);
                engine.render(left.data(), right.data(), static_cast<std::size_t>(count)); frame += count;
            }
            const auto cpuStart = std::clock();
            const auto wallStart = std::chrono::steady_clock::now();
            double checksum = 0;
            for (int frame = 0; frame < rate * seconds;) {
                const int count = std::min(block, rate * seconds - frame);
                engine.render(left.data(), right.data(), static_cast<std::size_t>(count));
                checksum += left[0] + right[static_cast<std::size_t>(count - 1)]; frame += count;
            }
            const auto wallEnd = std::chrono::steady_clock::now();
            const auto cpuEnd = std::clock();
            const double wall = std::chrono::duration<double>(wallEnd - wallStart).count();
            const double cpu = static_cast<double>(cpuEnd - cpuStart) / CLOCKS_PER_SEC;
            double peak = 0.0;
            for (const auto* channel : {&left, &right})
                for (const auto value : *channel) peak = std::max(peak, std::abs(static_cast<double>(value)));
            if (voices && peak < 1e-8) throw std::runtime_error("Silent native benchmark; use a sustaining patch");
            if (!std::isfinite(checksum)) throw std::runtime_error("Nonfinite benchmark output");
            if (trial) std::cout << ',';
            std::cout << "{\"wall_seconds\":" << wall << ",\"cpu_seconds\":" << cpu
                      << ",\"core_percent\":" << cpu / seconds * 100 << ",\"realtime_load_percent\":"
                      << wall / seconds * 100 << ",\"active_voices\":" << engine.activeVoices()
                      << ",\"active_notes\":" << engine.activePolyphonicNotes()
                      << ",\"active_synthesis_voices\":" << engine.activeSynthesisVoices()
                      << ",\"patch_complexity\":" << engine.patchComplexity()
                      << ",\"estimated_adaptive_voice_limit\":" << engine.adaptiveVoiceLimit()
                      << ",\"peak_final_block\":" << peak << ",\"checksum\":" << checksum << '}';
        }
        std::cout << "]}\n";
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
