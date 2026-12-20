#include "virion/ti2_classic.hpp"
#include "virion/ti2_classic_controls.hpp"
#include "virion/ti2_pitch_controls.hpp"
#include "virion/ti2_unison.hpp"
#include <cstdlib>
#include <iostream>
namespace {
void check(bool value, const char *message) {
    if (!value) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}
// Authored, deliberately distinct X/Y memories. No captured source words.
struct CrossingMemory {
    std::array<int32_t, 128> x{}, y{};
    int32_t readX(int p) { return x.at(unsigned(p)); }
    int32_t readY(int p) { return y.at(unsigned(p)); }
    void writeX(int p, int32_t v) { x.at(unsigned(p)) = v; }
    void writeY(int p, int32_t v) { y.at(unsigned(p)) = v; }
};
void spectralParallelLoadTest() {
    using namespace virion::ti2::classic_detail;
    CrossingMemory memory;
    memory.x[21] = 0x200000;
    memory.x[22] = 16;
    memory.x[40] = 0x20000;
    memory.y[40] = 0x10000;
    ClassicSpectralLoop<CrossingMemory> loop(memory);
    loop.r = {60, 20, 0, 0, 80, 40, 0, 0};
    loop.spectralSecondCrossing();
    check(memory.y[40] == 0x50000 && word(loop.a) == 0x14000,
          "spectral parallel load reads X, not Y, and retains old multiplier input");
    check(loop.r[1] == 19 && loop.r[5] == 34 && !loop.pendingSecond,
          "spectral crossing preserves register and deferred-update continuation");

    // A real crossing with an authored triangle history distinguishes the
    // legacy default path from the explicitly selected spectral path.
    CrossingMemory triangle;
    triangle.x[21] = 0x200000;
    triangle.x[22] = 16;
    triangle.x[40] = 0x20000;
    triangle.x[41] = 7;
    triangle.y[40] = 0x10000;
    auto spectral = triangle;
    ClassicSpectralLoop<CrossingMemory> legacy(triangle), selected(spectral);
    legacy.r = selected.r = {60, 20, 0, 0, 80, 40, 0, 0};
    legacy.x0 = legacy.x1 = selected.x0 = selected.x1 = LO;
    selected.spectralSecond = true;
    legacy.secondPhase();
    selected.secondPhase();
    check(legacy.secondCrosses == 1 && word(legacy.a) == 0x14007,
          "default OSC2 crossing retains the triangle history transform");
    check(selected.secondCrosses == 1 && word(selected.a) == 0x14000,
          "explicit spectral OSC2 crossing uses the spectral transform");

    // A nonzero pre-load y1 distinguishes old operand use from loading X early.
    CrossingMemory fractional;
    fractional.x[21] = 0x200000;
    fractional.y[21] = 0x4000;
    fractional.x[22] = 16;
    fractional.x[40] = 0x20000;
    fractional.y[40] = 0x10000;
    ClassicSpectralLoop<CrossingMemory> parallel(fractional);
    parallel.r = {60, 20, 0, 0, 80, 40, 0, 0};
    parallel.spectralSecondCrossing();
    check(parallel.r[2] == 10,
          "spectral MAC consumes old Y before the parallel X load");
}
} // namespace
int main() {
    using namespace virion::ti2;
    spectralParallelLoadTest();
    // Authored impulses check the output filter's level, polarity, state and
    // clipping.
    ClassicSpectralBlock block;
    block.output[0] = 0x200000;
    block.postProcess(0x400000, 0x7fffff, 0x7fffff);
    check(block.output[0] == 0x300000 && block.output[1] == -0x100000 && block.output[2] == 0,
          "output impulse and history polarity");
    block.output.fill(0);
    block.output.back() = 0x200000;
    block.postProcess(0x400000, 0x7fffff, 0x7fffff);
    check(block.output.back() == 0x300000 && block.state.voiceX[14] == 0x200000, "save raw final sample");
    block.output.fill(0);
    block.postProcess(0x400000, 0x7fffff, 0x7fffff);
    check(block.output[0] == -0x100000 && block.output[1] == 0, "history crosses block boundaries");
    block.output.fill(0);
    block.state.voiceX[14] = -0x800000;
    block.postProcess(0x7fffff, 0, 0);
    check(block.output[0] == 0x7fffff, "coefficient extension and output saturation");
    block.state.workY[2] = -1;
    block.state.workY[4] = 123;
    block.state.workY[7] = 456;
    block.finish();
    check(block.state.voiceY[14] == -1 && block.state.voiceX[16] == 123 && block.state.voiceY[16] == 456,
          "commit phase residue and gain mirrors");
    classic_setup::State state;
    state.voiceX.fill(123);
    state.voiceY.fill(-123);
    classic_setup::resetNote(state, 0x10000, 1);
    check(state.voiceX[5] == 0x7fffff && state.voiceY[11] == -0x7e0000 && state.voiceX[2] == 0x400000 &&
              state.voiceX[8] == 0x400000,
          "fixed phase seed");
    for (unsigned i : {0u, 1u, 3u, 4u, 9u})
        check(state.voiceX[i] == 0 && state.voiceY[i] == 0, "clear actual residual histories");
    state.voiceX[5] = 17;
    state.voiceY[11] = -19;
    state.voiceX[2] = 23;
    state.voiceX[8] = -29;
    classic_setup::resetNote(state, 0, 7);
    check(state.voiceX[5] == 17 && state.voiceY[11] == -19 && state.voiceX[2] == 23 && state.voiceX[8] == -29,
          "zero phase preserves caller-owned phase state");
    check(state.voiceX[14] == 0 && state.voiceY[14] == 7, "reset previous raw output and carry reset flag");
    // A deliberately linear synthetic table isolates the within-block coefficient
    // ramp.
    std::array<int32_t, 36> powers{};
    std::array<int32_t, 65> shape{};
    classic_setup::PitchTables tables{powers.data(), shape.data()};
    shape[3] = 0x400000;
    classic_setup::Pitch pitch{0, 0, 0x400000, 0};
    classic_setup::sourceCoefficients(state, 6, tables, pitch, 0x400000, 0, 0x400000, 0, 17, 6);
    check(state.voiceY[6] == 0x200000 && state.voiceY[7] == 0x44000, "fractional ramp advances at sample17");
    check(state.voiceX[7] == -0x88000, "coefficient ramp retains sub-block fraction");
    check(classicKeyfollowCorrection(64) == -0x80000 && classicKeyfollowCorrection(96) == 0 &&
              classicKeyfollowCorrection(126) == 0x78000 && classicKeyfollowCorrection(127) == 0x80000,
          "keyfollow endpoint remap preserves zero and full tracking");
    std::array<int32_t, 12> linearTuning{};
    for (unsigned i = 0; i < 12; ++i)
        linearTuning[i] = int32_t(i * 65536u);
    check(classicTuningWord(0, linearTuning) == -0x600000 &&
              classicTuningWord(63, linearTuning) == -0x20000 &&
              classicTuningWord(65, linearTuning) == 0x20000 &&
              classicTuningWord(127, linearTuning) == 0x600000,
          "coarse tuning uses floor octave division and its own endpoint clamp");
    constexpr int64_t pitchUnit = int64_t{1} << 24;
    const auto edge = classicPitchAttenuation(0xb8000 * pitchUnit - pitchUnit / 4);
    check(edge.attenuation == 16 && classicPitchAttenuation(0xb8000 * pitchUnit).attenuation == 0,
          "attenuation retains sub-word pitch at the upper edge");
    check(classicPitchAttenuation(0).pitch == 0xc000 * pitchUnit &&
              classicPitchAttenuation(0).attenuation == 0x7fffff,
          "pitch lower clamp and full attenuation ceiling");
    // Authored allocation words make constructor consumption and lazy wrap
    // observable.
    OscillatorTables authored;
    for (unsigned i = 0; i < 16; ++i)
        authored.phaseAllocation[i] = int32_t(100 + i);
    PitchAllocation allocation;
    allocation.initialize(authored);
    check(allocation.cursor == 7 && allocation.next(authored, 0) == 107,
          "55 constructor allocations advance the original 16-position cursor");
    const auto cursor = allocation.cursor;
    check(allocation.next(authored, 127) == 127 * 65536 && allocation.cursor == cursor,
          "fixed phase bypasses allocation consumption");
    allocation.cursor = 15;
    const auto five = allocation.allocate(authored, 0, 5);
    check(five[0] == 115 && five[1] == 100 && five[2] == 100 && five[3] == 101 && five[4] == 101 &&
              allocation.cursor == 2,
          "odd unison allocates singleton then shared pairs with lazy wrap");
    const auto four = allocation.allocate(authored, 0, 4);
    check(four[0] == 102 && four[1] == 102 && four[2] == 103 && four[3] == 103,
          "even unison shares each pair allocation");
    check(rawUnisonIndex(1, 0) == 0 && rawUnisonIndex(3, 0) == 0 && rawUnisonIndex(3, 1) == 0x7ffffe &&
              rawUnisonIndex(3, 2) == -0x7ffffe && rawUnisonIndex(4, 0) == 0x3ffffe &&
              rawUnisonIndex(4, 1) == -0x3ffffe && rawUnisonIndex(4, 2) == 0x7ffffc &&
              rawUnisonIndex(4, 3) == -0x7ffffc,
          "unison index singleton and signed pair ordering");
    check(rawTransposeWord(0) == -0x800000 && rawTransposeWord(64) == 0 &&
              rawTransposeWord(127) == 0x7e0000 && rawTransposeWord(128) == 0x7e0000,
          "raw transpose retains its distinct endpoint rule");
    authored.hasRawPitch = authored.hasClassicPitch = true;
    authored.classicCoarseTune = linearTuning;
    authored.noteScaleExtended.fill(0x400000);
    authored.classicProfile = {{0, 0, 0x200001, 0}};
    RawPitchInputs inputs;
    inputs.allocationWord = 0x10004;
    RawPitchFrame neutral, changed;
    check(prepareRawPitch(authored, inputs, neutral), "authored raw pitch profile accepted");
    inputs.coarse[0] = 65;
    check(prepareRawPitch(authored, inputs, changed) && changed.source[0] != neutral.source[0] &&
              changed.source[1] == neutral.source[1] && changed.advanced[1] == neutral.advanced[1],
          "source1 tuning cannot leak into source2 shared pitch");
    inputs.coarse = {{64, 65}};
    check(prepareRawPitch(authored, inputs, changed) && changed.source[0] == neutral.source[0] &&
              changed.source[1] != neutral.source[1],
          "source2 tuning cannot leak into source1");
    inputs.commonOffset = std::numeric_limits<double>::infinity();
    const auto before = changed.source;
    check(!prepareRawPitch(authored, inputs, changed) && changed.source == before,
          "invalid raw pitch input fails without partially committing output");
    check(rawPanWord(0) == -0x800000 && rawPanWord(1) == -0x7e0000 && rawPanWord(63) == -0x20000 &&
              rawPanWord(64) == 0 && rawPanWord(65) == 0x20000 && rawPanWord(126) == 0x7c0000 &&
              rawPanWord(127) == 0x7ffffe,
          "Panorama endpoint expansion and even marker bit differ from a generic bipolar control");
    const auto fullAmplitude = int64_t{0x400000} * pitchUnit + pitchUnit / 2;
    check(unisonAmplitude(fullAmplitude, 4) == 0x400000 && unisonAmplitude(fullAmplitude, -4) == 0x400000,
          "unison taper retains the incoming fraction before feedback truncation");
    check(unisonAmplitude(int64_t{0x400000} * pitchUnit, 0x400000) == 0x380000 &&
              unisonAmplitude(int64_t{0x400000} * pitchUnit, -0x400000) == 0x380000,
          "unison signed half-index taper is symmetric");
    const auto centerPan = unisonPan(0, 0, 0);
    const auto leftPan = unisonPan(-0x800000, 0, 0);
    const auto rightPan = unisonPan(0x7fffff, 0, 0);
    check(centerPan.left == centerPan.right && leftPan.left == 0x7fffff && leftPan.right == 0 &&
              rightPan.left <= 1 && rightPan.right == 0x7fffff,
          "piecewise pan preserves center symmetry and hard-pan endpoints");
    const auto spreadPan = unisonPan(0, 127 * 66052, 0x7ffffe);
    check(spreadPan.position == 0x7fffff && spreadPan.left <= 1,
          "doubled unison spread saturates outer lanes before the pan law");
    std::cout << "PASS: native classic reset, fractional control ramp, output "
                 "compensation and continuation\n";
}
