// Optional, research-only active classic spectral source capture.
// Uses the pinned TI2 interpreter and temporary research accessor.
// Keep all generated memory/register snapshots private and ignored.
// The fixed state address selects oscillator1 of the documented authored probes.
#include "dsp56kEmu/dsp.h"
#include "virion/virus_sysex.hpp"
#include "virusLib/device.h"
#include <atomic>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
int main(int argc, char **argv) {
    try {
        if (argc < 4 || argc > 5)
            throw std::runtime_error(
                "Usage: ti2-classic-loop-capture firmware.bin patch.syx private/output-prefix [note]");
        const int note = argc == 5 ? std::stoi(argv[4]) : 69;
        if (note < 0 || note > 127)
            throw std::runtime_error("Invalid MIDI note");
        synthLib::DeviceCreateParams p;
        p.romName = argv[1];
        std::ifstream firmware(argv[1], std::ios::binary);
        if (!firmware)
            throw std::runtime_error("Cannot read firmware");
        p.romData.assign(std::istreambuf_iterator<char>(firmware), {});
        p.hostSamplerate = p.preferredSamplerate = 48000;
        p.customData = static_cast<uint32_t>(virusLib::DeviceModel::TI2);
        std::ifstream f(argv[2], std::ios::binary);
        std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(f), {}};
        virion::VirusSingle patch;
        std::string error;
        if (!virion::decodeVirusSingle(bytes, patch, &error))
            throw std::runtime_error(error);
        patch.bank = 0;
        patch.program = 0x40;
        std::vector<uint8_t> staged;
        if (!virion::encodeVirusSingle(patch, staged, &error))
            throw std::runtime_error(error);
        virusLib::Device device(p, false);
        device.setNonRealtime(true);
        if (!device.setSamplerate(48000) || dsp56k::g_useJIT)
            throw std::runtime_error("Requires TI2 interpreter");
        std::array<float, 256> l{}, r{}, zero{};
        synthLib::TAudioInputs in{};
        in.fill(zero.data());
        synthLib::TAudioOutputs out{};
        out[0] = l.data();
        out[1] = r.data();
        std::vector<synthLib::SMidiEvent> events, response;
        const auto render = [&](unsigned frames) {
            for (unsigned i = 0; i < frames;) {
                auto count = std::min(256u, frames - i);
                response.clear();
                device.process(in, out, count, events, response);
                events.clear();
                i += count;
            }
        };
        const std::filesystem::path prefix(argv[3]);
        if (!prefix.parent_path().empty())
            std::filesystem::create_directories(prefix.parent_path());
        render(48000);
        synthLib::SMidiEvent load(synthLib::MidiEventSource::Host);
        load.sysex.assign(staged.begin(), staged.end());
        events.push_back(load);
        render(48000);
        auto &wrapper = device.virionResearchDsp();
        auto &core = wrapper.getDSP();
        auto &memory = wrapper.getMemory();
        unsigned captures = 0;
        bool armed = false;
        std::atomic<bool> done{false};
        const auto dump = [&](const std::string &label) {
            for (auto area : {dsp56k::MemArea_P, dsp56k::MemArea_X, dsp56k::MemArea_Y}) {
                std::vector<uint32_t> words(0x100000);
                for (unsigned a = 0; a < 0x80000; ++a)
                    words[a] = memory.get(area, a);
                std::ofstream output(prefix.string() + label +
                                         (area == dsp56k::MemArea_P   ? "-p.bin"
                                          : area == dsp56k::MemArea_X ? "-x.bin"
                                                                      : "-y.bin"),
                                     std::ios::binary);
                output.write(reinterpret_cast<const char *>(words.data()), words.size() * 4);
            }
            // Raw registers are only replayable with the same local emulator ABI.
            const auto regs = core.readRegs();
            std::ofstream raw(prefix.string() + label + "-regs.bin", std::ios::binary);
            raw.write(reinterpret_cast<const char *>(&regs), sizeof(regs));
            std::ofstream meta(prefix.string() + label + "-regs.json");
            meta << "{\"register_abi_bytes\":" << sizeof(regs) << ",\"pc\":" << regs.pc.var
                 << ",\"sr\":" << regs.sr.var << ",\"sp\":" << regs.sp.var << ",\"r\":[";
            for (unsigned j = 0; j < 8; ++j)
                meta << (j ? "," : "") << regs.r[j].var;
            meta << "],\"n\":[";
            for (unsigned j = 0; j < 8; ++j)
                meta << (j ? "," : "") << regs.n[j].var;
            meta << "],\"m\":[";
            for (unsigned j = 0; j < 8; ++j)
                meta << (j ? "," : "") << regs.m[j].var;
            meta << "],\"frames\":" << memory.get(dsp56k::MemArea_Y, 0x55fd9)
                 << ",\"inner_count\":" << memory.get(dsp56k::MemArea_Y, 0x46a5c)
                 << ",\"outer_count\":" << memory.get(dsp56k::MemArea_Y, 0x46a5d)
                 << ",\"single_or_coupled\":" << memory.get(dsp56k::MemArea_Y, 0x46a52) << "}\n";
        };
        wrapper.runOnDspThread([&] {
            for (unsigned steps = 0; steps < 4000000; ++steps) {
                auto pc = core.getPC().var;
                if (pc == 0x566c6)
                    armed = true;
                if (armed && pc == 0x46a && core.readRegs().r[0].var == 0x67 &&
                    memory.get(dsp56k::MemArea_Y, 0x46a5c) == 2 &&
                    memory.get(dsp56k::MemArea_Y, 0x55fd9) == 64) {
                    const auto label = "-block" + std::to_string(captures);
                    dump(label + "-entry");
                    const auto stack = core.readRegs().sp.var;
                    unsigned n = 0;
                    do {
                        core.execInterpreter();
                    } while (++n < 200000 && !(core.getPC().var == 0x4ab && core.readRegs().sp.var == stack));
                    if (n >= 200000)
                        throw std::runtime_error("Classic loop exit not found");
                    dump(label + "-exit");
                    std::cout << "CAPTURED " << captures << " r0=" << std::hex << core.readRegs().r[0].var
                              << " terminal=" << core.getPC().var << std::dec << " outersteps=" << n << '\n';
                    if (++captures == 4) {
                        done.store(true);
                        return;
                    }
                }
                core.execInterpreter();
            }
            done.store(true);
        });
        events.emplace_back(synthLib::MidiEventSource::Host, 0x90, note, 100);
        unsigned pump = 0;
        while (!done.load() && pump++ < 4096)
            render(256);
        if (!done.load() || captures != 4)
            throw std::runtime_error("Incomplete captures");
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
