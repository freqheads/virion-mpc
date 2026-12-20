#pragma once
#include "ti2_classic_loop.hpp"
#include "ti2_classic_setup.hpp"
#include "ti2_oscillators.hpp"
namespace virion::ti2 {
// Compact adapter for the verified spectral-only, two-internal-step/64-output
// classic source. It accepts semantic native state and controls, never opcodes.
// Complete note-on seed and upstream control production are separate contracts.
struct ClassicSpectralBlock {
    classic_setup::State state;
    std::array<int32_t, 64> output{};
    std::array<int32_t, 28> controls{};
    int32_t sourceSelector = 0, priorWorkY = 0;
    bool valid = true;

    struct MemoryView {
        ClassicSpectralBlock &block;
        const OscillatorTables &tables;
        int32_t readX(int address) {
            if (address >= 0x65 && address <= 0x75)
                return block.state.voiceX[unsigned(address - 0x65)];
            if (address >= 0xb1c && address < 0xb28)
                return block.state.workX[unsigned(address - 0xb1c)];
            if (address >= 0x40082 && unsigned(address - 0x40082) < tables.classicSamples.size())
                return tables.classicSamples[unsigned(address - 0x40082)];
            block.valid = false;
            return 0;
        }
        int32_t readY(int address) {
            if (address == 0xb1b)
                return block.priorWorkY;
            if (address >= 0x65 && address <= 0x75)
                return block.state.voiceY[unsigned(address - 0x65)];
            if (address >= 0xb1c && address < 0xb28)
                return block.state.workY[unsigned(address - 0xb1c)];
            if (address >= 0xc00 && address < 0xc40)
                return block.output[unsigned(address - 0xc00)];
            if (address >= 0x469da && address < 0x469e0) {
                constexpr std::array<int32_t, 6> descriptor{0x555555, 0x469e0, 0xffff, 0x600000, 0x46a04, 18};
                return descriptor[unsigned(address - 0x469da)];
            }
            if (address >= 0x469e0 && address < 0x46a04)
                return tables.classicPitchPowers[unsigned(address - 0x469e0)];
            if (address >= 0x46a04 && address < 0x46a45)
                return tables.classicPitchShape[unsigned(address - 0x46a04)];
            if (address >= 0x46a45 && address <= 0x46a60)
                return block.controls[unsigned(address - 0x46a45)];
            if (address == 0xe)
                return block.sourceSelector;
            if (address == 0x55fda)
                return 6;
            block.valid = false;
            return 0;
        }
        void writeX(int address, int32_t value) {
            if (address >= 0x65 && address <= 0x75)
                block.state.voiceX[unsigned(address - 0x65)] = value;
            else if (address >= 0xb1c && address < 0xb28)
                block.state.workX[unsigned(address - 0xb1c)] = value;
            else
                block.valid = false;
        }
        void writeY(int address, int32_t value) {
            if (address >= 0x65 && address <= 0x75)
                block.state.voiceY[unsigned(address - 0x65)] = value;
            else if (address >= 0xb1c && address < 0xb28)
                block.state.workY[unsigned(address - 0xb1c)] = value;
            else if (address >= 0xc00 && address < 0xc40)
                block.output[unsigned(address - 0xc00)] = value;
            else if (address >= 0x46a45 && address <= 0x46a60)
                block.controls[unsigned(address - 0x46a45)] = value;
            else if (address == 0xe)
                block.sourceSelector = value;
            else
                block.valid = false;
        }
    };
    // State must be prepared by the verified beginBlock/seed contract first.
    bool render(const OscillatorTables &tables, int32_t priorWorkY, bool pendingSecond, bool saw = false) {
        if (!tables.hasClassicPitch || !tables.hasClassic)
            return false;
        valid = true;
        this->priorWorkY = priorWorkY;
        const auto primed = classic_setup::primeBlock(state, priorWorkY);
        MemoryView memory{*this, tables};
        classic_detail::ClassicSpectralLoop<MemoryView> loop(memory);
        loop.r = {0x67, 0xb20, 0, 0x6a, 0xb1c, 0x6a, 0xc00, 0};
        loop.a = primed.accumulatorA;
        loop.b = primed.accumulatorB;
        loop.x0 = primed.x0;
        loop.x1 = primed.x1;
        loop.y0 = primed.y0;
        loop.y1 = primed.y1;
        loop.e = primed.extension;
        loop.init = true;
        loop.pendingSecond = pendingSecond;
        // Only the validated OSC2 spectral control selects this crossing family.
        // Zero/default and triangle controls retain the original triangle path.
        loop.spectralSecond = controls[12] == 0x584;
        loop.render(saw);
        return valid;
    }
    // P4F7D2..4F7FE: output compensation, retaining the previous raw source word.
    void postProcess(int32_t coefficient, int32_t attenuation1, int32_t attenuation2) {
        constexpr int64_t unit = int64_t{1} << 24;
        const int64_t q = 0x7fffff - int64_t(std::max(attenuation1, attenuation2));
        const auto alpha = filterWord((int64_t(coefficient) + q) * unit);
        const auto beta = filterWord(std::max(int64_t{0}, int64_t(coefficient) - q) * unit);
        auto previous = state.voiceX[14];
        for (auto &sample : output) {
            const auto raw = sample;
            sample =
                filterWord(int64_t(raw) * unit + 2 * int64_t(beta) * raw - 2 * int64_t(alpha) * previous);
            previous = raw;
        }
        state.voiceX[14] = previous;
    }
    void finish() {
        state.voiceY[14] = state.workY[2];
        state.voiceX[16] = state.workY[4];
        state.voiceY[16] = state.workY[7];
    }
};
} // namespace virion::ti2
