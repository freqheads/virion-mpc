#include <virion/ti2_canonical_memory.hpp>
#include <virion/ti2_oscillators.hpp>
#include <virion/ti2_wave_cache_fft.hpp>
#include <virion/ti2_wave_cache_resources.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace ti2 = virion::ti2;
namespace cache = ti2::wave_cache;
namespace memory = ti2::canonical_memory;
namespace fft = cache::fft;
namespace resource = ti2::resource_completion;

namespace {

constexpr unsigned heapBase = 0x80000;
constexpr unsigned heapLength = memory::Owner::end - heapBase;

std::unique_ptr<cache::Resources> loadPackedSpectra(const char* path) {
    std::ifstream input(path, std::ios::binary);
    // Keep the large packed data and parsed image off the stack while the
    // original decoder's bounded write journal is active.
    using Bytes = std::array<std::uint8_t, cache::Resources::byteSizeWithIndex>;
    const auto bytes = std::make_unique<Bytes>();
    if (!input.read(reinterpret_cast<char*>(bytes->data()), bytes->size()) ||
        input.peek() != std::char_traits<char>::eof() || input.bad())
        throw std::runtime_error("Expected packed TI2 wave data with index sharpness");
    auto parsed = cache::Resources::parse(bytes->data(), bytes->size());
    if (!parsed || !parsed->indexSharpness)
        throw std::runtime_error("Expected packed TI2 wave data with index sharpness");
    return std::make_unique<cache::Resources>(std::move(*parsed));
}

// One isolated, zero-initialized offline work arena. Live memory, the cache
// budget and DMA events belong to playback and are outside this bank compiler.
class BankDecoder {
public:
    explicit BankDecoder(const cache::Resources& source) {
        if (memory_.prepare(nullptr, 0) != memory::Status::applied)
            throw std::runtime_error("Could not prepare wavetable workspace");
        for (unsigned at = 0; at < 0xa00; ++at) {
            memory_.write(memory::Area::x, at, 0);
            memory_.write(memory::Area::y, at, 0);
        }
        for (unsigned at = 0x5f786; at <= cache::Resources::packedEnd; ++at)
            if (const auto value = source.bootWord(cache::Space::x, at))
                memory_.write(memory::Area::x, at, *value);
        for (unsigned at = heapBase; at < heapBase + heapLength; ++at)
            memory_.write(memory::Area::x, at, 0);
        // The decoder's final packed prefetch does not contribute a word to
        // the spectrum. This is initialized backing in the offline arena.
        memory_.write(memory::Area::x, cache::Resources::packedEnd, 0);
        memory_.write(memory::Area::y, 0x16, 1);
        for (unsigned at = 0x5fb99; at <= 0x5fdb0; ++at)
            memory_.write(memory::Area::x, at, 0);
    }

    ti2::WaveTable decode(unsigned id) {
        auto* heap = memory_.initializedSpan(memory::Area::x, heapBase, heapLength);
        std::fill_n(heap, heapLength, 0);
        for (auto area : {memory::Area::x, memory::Area::y})
            std::fill_n(memory_.initializedSpan(area, 0x200, 0x800), 0x800, 0);

        resource::State manager;
        manager.configured = true;
        manager.heap = {heap, heapBase, heapLength};
        manager.free.base = 0x53983;
        manager.free.end = 0x53985;
        manager.free.limit = 0x53b03;
        manager.free.total = heapLength;
        manager.free.entries[0] = {heapBase, heapLength};
        const auto read = [this](cache::Space area, unsigned at) { return memory_.read(area, at); };
        const auto apply = [&](cache::Status status, const char* stage) {
            check(status, id, stage);
            publish(plan_->writes);
            manager = plan_->manager;
        };

        // P5FC06 and P5FC2A bring the actual packed header into the decoder.
        const auto slot = 0x5ff2c + 2 * id;
        memory_.write(memory::Area::x, slot, 0x5fb90);
        cache::Pending pending;
        check(cache::selectPending(read, plan_->writes, pending), id, "packed selector");
        if (!pending.found || pending.slot != slot) throw std::runtime_error("Unexpected pending wave row");
        publish(plan_->writes);
        apply(cache::saveWorkspace(read, manager, *plan_), "FFT workspace");
        cache::Spectrum spectrum;
        apply(cache::decodeSpectrum(read, manager, *plan_, spectrum), "packed spectrum");
        cache::Metadata metadata;
        apply(cache::buildMetadata(read, manager, *plan_, metadata), "band metadata");

        const auto base = metadata.first;
        const auto wordAt = [this](unsigned at) { return memory_.read(memory::Area::x, at).value(); };
        ti2::WaveTable table;
        table.frames = unsigned(wordAt(base + 2)) + 1;
        table.resample = wordAt(base + 3) != 0;
        table.stride = unsigned(wordAt(base + 4));

        fft::Registers registers;
        registers.m.fill(0xffffffu);
        registers.r[3] = metadata.bandRecipe;
        for (unsigned frame = 0; frame < table.frames; ++frame) {
            fft::FrameResult result;
            check(fft::produceFrame(read, registers, 0, *scratch_, *frame_, result), id, "waveform IFFT");
            publish(frame_->writes);
            registers = frame_->registers;
            const bool more = frame + 1 < table.frames;
            if (result.nextEntry != (more ? 0x5fca1u : 0x5fd06u) ||
                result.outputCursor != base + 45 + (frame + 1) * table.stride)
                throw std::runtime_error("Unexpected decoded frame boundary for wave " + std::to_string(id));
        }

        unsigned start = base + metadata.allocationWords;
        unsigned end = base;
        for (unsigned index = 0; index < 10; ++index) {
            const auto row = base + 5 + 4 * index;
            const auto center = unsigned(wordAt(row));
            const auto scale = wordAt(row + 1);
            const auto upper = wordAt(row + 3);
            if (scale <= 0 || center < base + unsigned(scale) || center >= base + metadata.allocationWords)
                throw std::runtime_error("Invalid decoded band geometry for wave " + std::to_string(id));
            table.bands.push_back({upper, scale, center, wordAt(row + 2) != 0});
            start = std::min(start, center - unsigned(scale));
            end = std::max(end, center + unsigned(scale) + 1);
            if (upper == 0x7fffff) break;
        }
        end += (table.frames - 1) * table.stride;
        if (end != base + metadata.allocationWords || start >= end)
            throw std::runtime_error("Invalid decoded bank extent for wave " + std::to_string(id));
        const auto* samples = memory_.initializedSpan(memory::Area::x, start, end - start);
        if (!samples) throw std::runtime_error("Decoded bank samples are unavailable");
        table.samples.assign(samples, samples + (end - start));
        for (auto& band : table.bands) band.center -= start;
        if (!table.valid()) throw std::runtime_error("Invalid decoded wave " + std::to_string(id));
        memory_.write(memory::Area::x, slot, 0);
        return table;
    }

private:
    static void check(cache::Status status, unsigned id, const char* stage) {
        if (status != cache::Status::applied)
            throw std::runtime_error("Wave " + std::to_string(id) + " failed at " + stage +
                                     " (status " + std::to_string(unsigned(status)) + ")");
    }

    template<class Writes>
    void publish(const Writes& writes) {
        if (memory_.publish(writes) != memory::Status::applied)
            throw std::runtime_error("Could not publish wavetable workspace writes");
    }

    memory::Owner memory_;
    std::unique_ptr<cache::Plan> plan_ = std::make_unique<cache::Plan>();
    std::unique_ptr<fft::Scratch> scratch_ = std::make_unique<fft::Scratch>();
    std::unique_ptr<fft::Plan> frame_ = std::make_unique<fft::Plan>();
};

void writeBank(std::ostream& output, const ti2::WaveLibrary& bank) {
    const auto writeWords = [&](const auto& words) {
        for (std::size_t i = 0; i < words.size(); ++i) {
            if (i != 0) output << ' ';
            output << words[i];
        }
        output << '\n';
    };
    output << "VirionTI2Waves 2 " << bank.waves.size() << "\nindexSharpness\n";
    writeWords(bank.indexSharpness);
    for (unsigned id = 0; id < bank.waves.size(); ++id) {
        const auto& wave = bank.waves[id];
        output << "wave " << id << ' ' << wave.frames << ' ' << wave.stride << ' ' << wave.resample
               << ' ' << wave.bands.size() << ' ' << wave.samples.size() << '\n';
        for (const auto& band : wave.bands)
            output << band.ceiling << ' ' << band.scale << ' ' << band.center << ' ' << band.resample << '\n';
        writeWords(wave.samples);
    }
    if (!output) throw std::runtime_error("Could not write decoded wavetable bank");
}

void verifyBank(const ti2::WaveLibrary& bank, std::istream& reference) {
    ti2::WaveLibrary expected;
    if (!ti2::loadWaveLibrary(reference, expected)) throw std::runtime_error("Could not read captured bank");
    if (expected.indexSharpness != bank.indexSharpness) throw std::runtime_error("Index sharpness curve differs");
    std::size_t samples = 0;
    unsigned bands = 0;
    for (unsigned id = 0; id < bank.waves.size(); ++id) {
        const auto& a = bank.waves[id];
        const auto& b = expected.waves[id];
        if (a.frames != b.frames || a.stride != b.stride || a.resample != b.resample || a.bands.size() != b.bands.size())
            throw std::runtime_error("Header differs for wave " + std::to_string(id));
        for (unsigned i = 0; i < a.bands.size(); ++i) {
            const auto& first = a.bands[i];
            const auto& second = b.bands[i];
            if (first.center != second.center || first.ceiling != second.ceiling ||
                first.scale != second.scale || first.resample != second.resample)
                throw std::runtime_error("Band differs for wave " + std::to_string(id));
            ++bands;
        }
        const auto difference = std::mismatch(a.samples.begin(), a.samples.end(), b.samples.begin(), b.samples.end());
        if (difference.first != a.samples.end() || difference.second != b.samples.end())
            throw std::runtime_error("Decoded samples differ for wave " + std::to_string(id) +
                                     " at index " + std::to_string(difference.first - a.samples.begin()));
        samples += a.samples.size();
    }
    std::cout << "PASS 100 decoded waves, " << bands << " bands, " << samples << " exact samples\n";
}

} // namespace

int main(int argc, char** argv) {
    const bool check = argc == 4 && std::string_view(argv[2]) == "--check";
    const bool withTables = argc == 5 && std::string_view(argv[3]) == "--oscillator-tables";
    if (argc != 3 && !check && !withTables) {
        std::cerr << "Usage: decode-ti2-wave-bank PACKED_DATA OUTPUT.t2w [--oscillator-tables TABLES]\n"
                     "       decode-ti2-wave-bank PACKED_DATA --check CAPTURED.t2w\n";
        return 2;
    }
    try {
        if (withTables) {
            std::ifstream input(argv[4]);
            ti2::OscillatorTables tables;
            std::string error;
            if (!ti2::loadOscillatorTables(input, tables, &error))
                throw std::runtime_error(error + ": " + argv[4]);
        }
        const auto source = loadPackedSpectra(argv[1]);
        BankDecoder decoder(*source);
        ti2::WaveLibrary bank;
        bank.indexSharpness = *source->indexSharpness;
        bank.waves.front() = source->sourceZero().value();
        for (unsigned id = 1; id < bank.waves.size(); ++id) bank.waves[id] = decoder.decode(id);
        if (!bank.valid()) throw std::runtime_error("Invalid decoded TI2 wavetable bank");
        if (check) {
            std::ifstream captured(argv[3]);
            verifyBank(bank, captured);
        } else {
            if (std::filesystem::exists(argv[2])) throw std::runtime_error("Use a fresh output path");
            std::ofstream output(argv[2]);
            writeBank(output, bank);
            output.close();
            if (!output) throw std::runtime_error("Could not close decoded wavetable bank");
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
