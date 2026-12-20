// Native kernel checker against private captured source buffers and state.
// This executable has no reference-emulator dependency.
#include "virion/ti2_classic_loop.hpp"
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
using namespace virion::ti2::classic_detail;
struct CapturedMemory {
    std::vector<uint32_t> x, y;
    int32_t readX(int p) const { return int32_t(s24(x.at(unsigned(p)))); }
    int32_t readY(int p) const { return int32_t(s24(y.at(unsigned(p)))); }
    void writeX(int p, int32_t v) { x.at(unsigned(p)) = uint32_t(v) & 0xffffff; }
    void writeY(int p, int32_t v) { y.at(unsigned(p)) = uint32_t(v) & 0xffffff; }
};
std::vector<uint32_t> load(const std::string &path) {
    std::vector<uint32_t> words(0x100000);
    std::ifstream input(path, std::ios::binary);
    if (!input.read(reinterpret_cast<char *>(words.data()), words.size() * sizeof(uint32_t)) ||
        input.peek() != EOF)
        throw std::runtime_error("Invalid memory snapshot: " + path);
    for (auto word : words)
        if (word > 0xffffff)
            throw std::runtime_error("Non-24-bit snapshot word");
    return words;
}
int main(int argc, char **argv) {
    try {
        if (argc != 3)
            throw std::runtime_error(
                "Usage: ti2-classic-native-check private/capture-blockN private/semantic-entry.txt");
        std::string base = argv[1], init = argv[2];
        CapturedMemory memory;
        ClassicSpectralLoop<CapturedMemory> n(memory);
        memory.x = load(base + "-entry-x.bin");
        memory.y = load(base + "-entry-y.bin");
        std::ifstream f(init);
        uint64_t pc, sr, ar, br, xr, yr;
        f >> std::hex >> pc >> sr >> ar >> br >> xr >> yr;
        n.a = I(ar) >> 8;
        n.b = I(br) >> 8;
        n.x0 = s24(xr);
        n.x1 = s24(xr >> 24);
        n.y0 = s24(yr);
        n.y1 = s24(yr >> 24);
        for (auto &v : n.r)
            f >> std::hex >> v;
        int pending = 0;
        f >> pending;
        if (!f || pc != 0x46c || (pending != 0 && pending != 1))
            throw std::runtime_error("Invalid semantic entry fixture");
        n.pendingSecond = pending;
        n.e = sr & 32;
        n.init = true;
        n.render();
        auto ex = load(base + "-exit-x.bin"), ey = load(base + "-exit-y.bin");
        unsigned od = 0, sd = 0;
        for (int i = 0; i < 64; ++i)
            if (memory.y[0xc00 + i] != ey[0xc00 + i]) {
                if (od < 8)
                    std::cerr << "output " << i << ' ' << std::hex << memory.y[0xc00 + i] << ' '
                              << ey[0xc00 + i] << std::dec << '\n';
                ++od;
            }
        for (int i = 0x50; i < 0x80; ++i)
            for (int k = 0; k < 2; ++k)
                if ((k ? memory.y[i] : memory.x[i]) != (k ? ey[i] : ex[i])) {
                    if (sd < 24)
                        std::cerr << "state " << k << ' ' << std::hex << i << ' '
                                  << (k ? memory.y[i] : memory.x[i]) << ' ' << (k ? ey[i] : ex[i]) << std::dec
                                  << '\n';
                    ++sd;
                }
        for (int i = 0xb1c; i < 0xb28; ++i)
            for (int k = 0; k < 2; ++k)
                if ((k ? memory.y[i] : memory.x[i]) != (k ? ey[i] : ex[i])) {
                    std::cerr << "history " << k << ' ' << std::hex << i << ' '
                              << (k ? memory.y[i] : memory.x[i]) << ' ' << (k ? ey[i] : ex[i]) << std::dec
                              << '\n';
                    ++sd;
                }
        std::cout << "outputs_differ " << od << " persistent_differ " << sd << " cross " << n.crosses
                  << " secondCross " << n.secondCrosses << " skip " << n.skips << '\n';
        return od || sd;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 2;
    }
}
