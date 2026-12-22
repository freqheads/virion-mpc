// Procedural Virion fixtures only: no TI2 firmware, extracted tables or audio.
// Default mode compiles against the frozen scalar revision as well as this tree.
#include <virion/engine.hpp>
#include <virion/preset_io.hpp>
#include <array>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
constexpr std::size_t tableSize = 256;
constexpr std::size_t epochSize = 2048;
constexpr unsigned epochCount = 4;

std::vector<std::vector<float>> frames(unsigned identity) {
    std::vector<std::vector<float>> result(3, std::vector<float>(tableSize));
    for (std::size_t f = 0; f < result.size(); ++f)
        for (std::size_t i = 0; i < tableSize; ++i) {
            const double angle = 2.0 * virion::pi * double(i) / tableSize;
            result[f][i] = static_cast<float>(.55 * std::sin(angle + .13 * f) +
                .19 * std::cos((3 + identity % 3) * angle + .31 * f) +
                .08 * std::sin((11 + identity % 7) * angle - .47 * f));
        }
    return result;
}

virion::Patch patch(bool classic) {
    virion::Patch p;
    p.oscillator1 = p.oscillator2 = classic ? virion::Waveform::classic : virion::Waveform::wavetable;
    p.wavetableIds = {{0, 1, 0}};
    p.wavetablePositions = {{.37, .68, .11}};
    p.classicWaveIds = {{2, 3, 2}};
    p.classicWaveBlends = {{.37, .42, 0}};
    p.classicShapes = {{.11, .18, 0}};
    p.oscillatorMix = .43;
    p.detuneCents = 3.25;
    p.amplitude = {.001, .005, .72, .015};
    p.filter1Mode = virion::FilterMode::lowpass12;
    p.cutoffHz = 3200;
    p.resonanceQ = .8;
    p.gain = .09;
    p.lfos[0].rateHz = 1.3;
    p.modulation[0] = {virion::ModSource::lfo1, virion::ModDestination::wavetablePosition1, .2};
    return p;
}

void select(virion::Engine& engine, const std::string& backend) {
    if (backend == "default") return;
#if defined(VIRION_ENABLE_VITAL) && VIRION_ENABLE_VITAL
    const auto value = backend == "scalar" ? virion::WavetableBackend::scalar :
        backend == "vital-float4" ? virion::WavetableBackend::vitalFloat4 :
        throw std::runtime_error("Unknown backend");
    if (!engine.setWavetableBackend(value)) throw std::runtime_error("Backend unavailable");
#else
    (void)engine;
    if (backend != "scalar") throw std::runtime_error("Vital backend not compiled");
#endif
}

void render(const std::string& backend, unsigned rate, unsigned block, bool classic, unsigned notes) {
    virion::WavetableLibrary waves;
    virion::ClassicWaveLibrary classics;
    for (unsigned i = 0; i < 2; ++i)
        if (!waves.tables[i].prepare(frames(i))) throw std::runtime_error("Wave preparation failed");
    for (unsigned i = 2; i < 5; ++i)
        if (!classics.tables[i].prepare(frames(i))) throw std::runtime_error("Classic preparation failed");
    virion::Engine engine(rate);
    select(engine, backend);
    auto p = patch(classic);
    if (!engine.setWavetables(&waves) || !engine.setClassicWaveforms(&classics) || !engine.setPatch(p))
        throw std::runtime_error("Procedural resource binding failed");
    engine.prepare(rate);
    std::vector<float> left(block), right(block), interleaved(2 * block);
    for (unsigned epoch = 0; epoch < epochCount; ++epoch) {
        if (epoch == 0 || epoch == 3) {
            if (epoch == 3) engine.panic();
            for (unsigned voice = 0; voice < notes; ++voice) engine.noteOn(48 + 7 * voice, 100 - voice);
        }
        if (epoch == 1) {
            p.wavetablePositions = {{.71, .13, .5}};
            p.wavetableInterpolation[1] = false;
            p.cutoffHz = 1800;
            if (!engine.setPatch(p)) throw std::runtime_error("Automation failed");
            engine.pitchBend(3.25);
        }
        if (epoch == 2)
            for (unsigned voice = 0; voice < notes; ++voice) engine.noteOff(48 + 7 * voice);
        for (std::size_t offset = 0; offset < epochSize;) {
            const auto count = std::min<std::size_t>(block, epochSize - offset);
            engine.render(left.data(), right.data(), count);
            for (std::size_t i = 0; i < count; ++i) {
                if (!std::isfinite(left[i]) || !std::isfinite(right[i])) throw std::runtime_error("Nonfinite output");
                interleaved[2 * i] = left[i];
                interleaved[2 * i + 1] = right[i];
            }
            if (std::fwrite(interleaved.data(), sizeof(float), 2 * count, stdout) != 2 * count)
                throw std::runtime_error("Output write failed");
            offset += count;
        }
    }
}

void little(std::ostream& stream, std::uint32_t word, unsigned bytes) {
    for (unsigned i = 0; i < bytes; ++i) stream.put(static_cast<char>((word >> (8 * i)) & 255));
}

void fixtures(const std::filesystem::path& destination) {
    std::filesystem::create_directories(destination);
    for (bool classic : {false, true}) {
        std::ofstream resource(destination / (classic ? "procedural-classic.bin" : "procedural-waves.bin"), std::ios::binary);
        resource.write(classic ? "VirionCW" : "VirionWT", 8);
        little(resource, 1, 4); little(resource, tableSize, 4); little(resource, classic ? 64 : 100, 4);
        for (unsigned identity = 0; identity < (classic ? 64u : 100u); ++identity) {
            const auto data = frames(identity);
            little(resource, identity, 2); little(resource, static_cast<unsigned>(data.size()), 2);
            for (const auto& frame : data)
                for (float sample : frame) {
                    std::uint32_t word;
                    std::memcpy(&word, &sample, sizeof(word));
                    little(resource, word, 4);
                }
        }
        std::ofstream preset(destination / (classic ? "procedural-classic.virion" : "procedural-waves.virion"));
        if (!resource || !virion::savePreset(preset, patch(classic)))
            throw std::runtime_error("Fixture write failed");
    }
}
}

int main(int argc, char** argv) {
    try {
        static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559, "IEEE float32 required");
        if (argc == 3 && std::string(argv[1]) == "fixtures") {
            fixtures(argv[2]);
            return 0;
        }
        if (argc == 1) {
            for (unsigned rate : {8000u, 44100u, 48000u, 96000u, 192000u})
                for (unsigned block : {1u, 37u, 128u, 511u})
                    for (bool classic : {false, true})
                        for (unsigned notes : {1u, 4u}) render("default", rate, block, classic, notes);
        } else if (argc == 6) {
            const std::string backend(argv[1]), mode(argv[4]);
            const unsigned rate = static_cast<unsigned>(std::stoul(argv[2]));
            const unsigned block = static_cast<unsigned>(std::stoul(argv[3]));
            const unsigned notes = static_cast<unsigned>(std::stoul(argv[5]));
            if (rate < 8000 || rate > 192000 || block < 1 || block > 65536 || notes < 1 || notes > 4 ||
                (mode != "classic" && mode != "wavetable")) throw std::runtime_error("Invalid cohort");
            render(backend, rate, block, mode == "classic", notes);
        } else throw std::runtime_error("Usage: probe [backend rate block wavetable|classic notes] | fixtures directory");
        if (std::fflush(stdout)) throw std::runtime_error("Output flush failed");
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
