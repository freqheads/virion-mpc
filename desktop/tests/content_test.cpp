#include "../DesktopContent.hpp"
#include "../DesktopPaths.hpp"

#include <iostream>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
}

int main(int argc, char** argv) {
    require(argc == 2, "Pass a DSP Lab-owned test workspace");
    namespace fs = std::filesystem;
    const auto folder = fs::u8path(argv[1]) / "Personal Patches";
    fs::create_directories(folder / "Nested");
    {
        auto patch = virion::presets::make("init");
        patch.arpeggiator.userLength = 17;
        patch.modulationEnvelopeSlopes[1] = 91;
        std::ofstream file(folder / "My Patch.virion");
        require(virion::saveSparsePreset(file, patch), "Write personal native patch fixture");
    }
    {
        std::ofstream file(folder / "Nested" / "Another.VIRION");
        auto patch = virion::presets::make("init");
        patch.gain = .12;
        require(virion::saveSparsePreset(file, patch), "Write nested playable patch fixture");
    }
    {
        std::ofstream file(folder / "Needs Resources.virion");
        require(virion::saveSparsePreset(file, virion::presets::make("bass")), "Write resource-dependent fixture");
    }
    { std::ofstream file(folder / "Broken.syx"); file << "not a Virus bank"; }
    { std::ofstream file(folder / "Ignored.txt"); file << "unrelated"; }
    const virion::desktop::Content library({}, folder);
    require(library.programs().size() == virion::presets::names.size() + 2,
            "Personal patches are loaded recursively without EDM resources");
    require(library.rejectedUserFiles() == 2,
            "A corrupt bank and a resource-dependent patch are rejected without hiding valid patches");
    bool found = false;
    for (const auto& program : library.programs()) {
        if (program.name == "USER My Patch") {
            found = true;
            require(program.patch.arpeggiator.userLength == 17 && program.patch.modulationEnvelopeSlopes[1] == 91,
                    "Personal patch controls retain their authored values");
        }
    }
    require(found, "Personal patch has a readable program-list name");
    const virion::desktop::Content independent({}, folder / "Missing");
    require(independent.programs().size() == virion::presets::names.size(),
            "A missing optional library does not disable factory sounds");
    std::cout << "PASS native personal library, recursion, case-insensitive extensions, bad-bank isolation and factory retention\n";
}
