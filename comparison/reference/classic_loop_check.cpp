// Research-only interpreter replay of an active classic oscillator loop.
// Snapshot payloads and the reference emulator stay outside the native engine.
#include "dsp56kEmu/dsp.h"
#include <array>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
using namespace dsp56k;
namespace {
constexpr unsigned memoryWords = 0x100000, mappedWords = 0x80000;
template <class T> void readExact(const std::string &path, T *data, std::size_t count) {
    std::ifstream input(path, std::ios::binary);
    if (!input.read(reinterpret_cast<char *>(data), std::streamsize(count * sizeof(T))) ||
        input.peek() != EOF)
        throw std::runtime_error("Invalid snapshot size: " + path);
}
std::vector<uint32_t> memoryWordsFrom(const std::string &path) {
    std::vector<uint32_t> words(memoryWords);
    readExact(path, words.data(), words.size());
    for (auto word : words)
        if (word > 0xffffff)
            throw std::runtime_error("Non-24-bit memory word: " + path);
    return words;
}
DspRegs registersFrom(const std::string &path) {
    DspRegs value;
    readExact(path, &value, 1);
    return value;
}
} // namespace
int main(int argc, char **argv) {
    try {
        if (argc != 2)
            throw std::runtime_error("Usage: ti2-classic-loop-check private/capture-blockN");
        if (g_useJIT)
            throw std::runtime_error("Build this checker with DSP56K_FORCE_INTERPRETER");
        const std::string prefix = argv[1];
        const auto initial = registersFrom(prefix + "-entry-regs.bin");
        const auto expected = registersFrom(prefix + "-exit-regs.bin");
        if (initial.pc.var != 0x46a || expected.pc.var != 0x4ab || initial.r[0].var != 0x67)
            throw std::runtime_error("Expected the documented active classic loop boundary/state layout");
        DefaultMemoryValidator validator;
        Peripherals56362 px;
        Peripherals56367 py;
        Memory memory(validator, memoryWords, memoryWords, 0x20000);
        DSP core(memory, &px, &py);
        for (auto area : {MemArea_P, MemArea_X, MemArea_Y}) {
            const std::string suffix = area == MemArea_P ? "p" : area == MemArea_X ? "x" : "y";
            const auto words = memoryWordsFrom(prefix + "-entry-" + suffix + ".bin");
            for (unsigned address = 0; address < mappedWords; ++address)
                memory.set(area, address, words[address]);
        }
        if (memory.get(MemArea_Y, 0x46a5c) != 2 || memory.get(MemArea_Y, 0x46a5d) != 64)
            throw std::runtime_error("Expected two internal iterations and 64 physical outputs");
        core.regs() = initial;
        core.writeReg(Reg_SR, initial.sr);
        core.setPC(initial.pc);
        const auto instructions = core.getInstructionCounter();
        unsigned steps = 0;
        // Original interpreter DO handles both nested loops, without manual PC/count edits.
        do {
            core.execInterpreter();
            ++steps;
        } while (steps < 200000 &&
                 !(core.getPC().var == expected.pc.var && core.readRegs().sp.var == expected.sp.var));
        if (steps == 200000)
            throw std::runtime_error("Replay did not reach loop exit");
        unsigned outputDifferences = 0, stateDifferences = 0, otherMemoryDifferences = 0;
        for (auto area : {MemArea_X, MemArea_Y}) {
            const auto words = memoryWordsFrom(prefix + "-exit-" + (area == MemArea_X ? "x" : "y") + ".bin");
            for (unsigned address = 0; address < mappedWords; ++address)
                if (memory.get(area, address) != words[address]) {
                    if (area == MemArea_Y && address >= 0xc00 && address < 0xc40)
                        ++outputDifferences;
                    else if ((address >= 0x64 && address <= 0x74) || (address >= 0xb1c && address < 0xb28))
                        ++stateDifferences;
                    else
                        ++otherMemoryDifferences;
                }
        }
        const auto actual = core.readRegs();
        unsigned registerDifferences = 0;
        const auto compare = [&](auto a, auto b) {
            if (a.var != b.var)
                ++registerDifferences;
        };
        compare(actual.a, expected.a);
        compare(actual.b, expected.b);
        compare(actual.x, expected.x);
        compare(actual.y, expected.y);
        compare(actual.sr, expected.sr);
        compare(actual.pc, expected.pc);
        compare(actual.sp, expected.sp);
        compare(actual.sc, expected.sc);
        compare(actual.la, expected.la);
        compare(actual.lc, expected.lc);
        for (unsigned i = 0; i < 8; ++i) {
            if (i != 7)
                compare(actual.r[i], expected.r[i]);
            compare(actual.n[i], expected.n[i]);
            compare(actual.m[i], expected.m[i]);
        }
        // R7, stack storage and scratch memory can differ with peripheral interrupts.
        // They are reported/excluded explicitly; this does not assert complete chip state equality.
        std::cout << "output_differences=" << outputDifferences
                  << " oscillator_state_differences=" << stateDifferences
                  << " working_register_differences=" << registerDifferences
                  << " other_memory_differences=" << otherMemoryDifferences
                  << " instructions=" << (core.getInstructionCounter() - instructions) << '\n';
        return outputDifferences || stateDifferences || registerDifferences ? 1 : 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 2;
    }
}
