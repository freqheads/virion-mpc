// Native fixed-size state checker; no emulator dependency or runtime firmware.
#include "virion/ti2_classic.hpp"
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>
using namespace virion::ti2;
std::vector<uint32_t> load(const std::string &p) {
    std::vector<uint32_t> w(0x100000);
    std::ifstream f(p, std::ios::binary);
    f.read((char *)w.data(), w.size() * 4);
    if (!f || f.peek() != EOF)
        throw std::runtime_error("Invalid memory snapshot: " + p);
    for (auto v : w)
        if (v > 0xffffff)
            throw std::runtime_error("Non-24-bit snapshot word");
    return w;
}
int main(int argc, char **argv) {
    try {
        if (argc != 4 && argc != 5)
            throw std::runtime_error(
                "Usage: ti2-classic-compact-check private/loop-prefix private/semantic-entry.txt "
                "private/oscillators.tables [private/full-call-prefix]");
        std::string prefix = argv[1];
        OscillatorTables t;
        std::ifstream f(argv[3]);
        if (!loadOscillatorTables(f, t) || !t.hasClassicPitch)
            throw std::runtime_error("Expected version-8 oscillator resources");
        auto x = load(prefix + "-entry-x.bin"), y = load(prefix + "-entry-y.bin");
        ClassicSpectralBlock b;
        for (unsigned i = 0; i < 17; ++i) {
            b.state.voiceX[i] = classic_setup::signedWord(x[0x65 + i]);
            b.state.voiceY[i] = classic_setup::signedWord(y[0x65 + i]);
        }
        for (unsigned i = 0; i < 12; ++i) {
            b.state.workX[i] = classic_setup::signedWord(x[0xb1c + i]);
            b.state.workY[i] = classic_setup::signedWord(y[0xb1c + i]);
        }
        for (unsigned i = 0; i < 28; ++i)
            b.controls[i] = classic_setup::signedWord(y[0x46a45 + i]);
        b.sourceSelector = classic_setup::signedWord(y[0xe]);
        std::ifstream in(argv[2]);
        uint64_t val = 0;
        for (unsigned i = 0; i < 14; ++i)
            in >> std::hex >> val;
        unsigned pending = 0;
        in >> pending;
        if (!in || pending > 1)
            throw std::runtime_error("Invalid semantic entry");
        bool valid = b.render(t, classic_setup::signedWord(y[0xb1b]), pending);
        if (argc == 5) {
            b.finish();
            b.postProcess(classic_setup::signedWord(x[0x48167]), classic_setup::signedWord(y[0x46a55]),
                          classic_setup::signedWord(y[0x46a56]));
            prefix = argv[4];
        }
        auto ex = load(prefix + "-exit-x.bin"), ey = load(prefix + "-exit-y.bin");
        unsigned od = 0, sd = 0;
        for (unsigned i = 0; i < 64; ++i)
            od += uint32_t(b.output[i] & 0xffffff) != ey[0xc00 + i];
        for (unsigned i = 0; i < 17; ++i) {
            sd += uint32_t(b.state.voiceX[i] & 0xffffff) != ex[0x65 + i];
            sd += uint32_t(b.state.voiceY[i] & 0xffffff) != ey[0x65 + i];
        }
        for (unsigned i = 0; i < 12; ++i) {
            sd += uint32_t(b.state.workX[i] & 0xffffff) != ex[0xb1c + i];
            sd += uint32_t(b.state.workY[i] & 0xffffff) != ey[0xb1c + i];
        }
        std::cout << "valid_compact_view=" << valid << " output_differences=" << od
                  << " persistent_differences=" << sd << '\n';
        return !valid || od || sd;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 2;
    }
}
