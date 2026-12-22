#include "virion/preset_io.hpp"
#include "virion/presets.hpp"
#include "patch_files.hpp"
#include "virion/virus_bank.hpp"
#include <fstream>
#include <iostream>

int main(int argc, char** argv) {
    if (argc >= 3 && (std::string(argv[1]) == "list-virus" || std::string(argv[1]) == "report-virus" ||
        std::string(argv[1]) == "convert-virus" || std::string(argv[1]) == "extract-virus")) {
        const std::string action = argv[1];
        if ((action == "list-virus" && argc != 3) || (action == "report-virus" && argc != 4) ||
            ((action == "convert-virus" || action == "extract-virus") && argc != 5)) {
            std::cerr << "Usage: preset-tool list-virus FILE | report-virus FILE INDEX | convert-virus FILE INDEX OUT.virion | extract-virus FILE INDEX OUT.syx\n";
            return 1;
        }
        virion::VirusBank bank; std::string error;
        if (!cli::bank(argv[2], bank, error)) { std::cerr << error << '\n'; return 1; }
        if (action == "list-virus") {
            for (std::size_t i = 0; i < bank.patches.size(); ++i) {
                const auto& patch = bank.patches[i];
                std::cout << i << '\t' << patch.name() << "\tbank=" << static_cast<unsigned>(patch.bank)
                    << " program=" << static_cast<unsigned>(patch.program) << " parameters=" << patch.parameterCount << '\n';
            }
            std::cerr << "Ignored non-single messages: " << bank.ignoredMessages << '\n'; return 0;
        }
        std::size_t selected = 0;
        if (!cli::index(argv[3], selected) || selected >= bank.patches.size()) { std::cerr << "Invalid patch index\n"; return 1; }
        const auto converted = virion::importVirusSingle(bank.patches[selected]);
        if (action != "extract-virus") {
            for (const auto& warning : converted.warnings) std::cerr << "Import: " << warning << '\n';
            std::cerr << "Unmapped parameter bytes retained in source: " << converted.unmappedParameters.size() << '\n';
            std::cerr << "Source patch tempo: " << converted.tempo << " BPM (native .virion settings do not store host tempo)\n";
        }
        if (action == "report-virus") return 0;
        if (!cli::distinct(argv[2], argv[4])) { std::cerr << "Output must differ from source bank\n"; return 1; }
        std::ofstream output(argv[4], std::ios::binary);
        bool success = false;
        if (action == "convert-virus") success = virion::saveSparsePreset(output, converted.patch);
        else {
            std::vector<std::uint8_t> bytes;
            if (virion::encodeVirusSingle(converted.source, bytes, &error)) {
                output.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
                success = static_cast<bool>(output);
            }
        }
        output.close();
        if (!success || !output) { std::cerr << "Output write failed\n"; return 1; }
        if (action == "convert-virus") std::cerr << "Converted native controls only. Keep the original SysEx for unhandled parameters and exact export.\n";
        return 0;
    }
    if (argc == 2 && std::string(argv[1]) == "list") {
        for (const auto name : virion::presets::names) std::cout << name << '\n';
        return 0;
    }
    if (argc == 4 && std::string(argv[1]) == "save") {
        const std::string name = argv[2];
        if (std::find(virion::presets::names.begin(), virion::presets::names.end(), name) == virion::presets::names.end()) {
            std::cerr << "Unknown factory patch\n"; return 1;
        }
        std::ofstream output(argv[3]);
        const bool saved = virion::saveSparsePreset(output, virion::presets::make(name)); output.close();
        if (!saved || !output) { std::cerr << "Preset write failed\n"; return 1; }
        return 0;
    }
    if (argc == 3 && std::string(argv[1]) == "bank-info") {
        std::ifstream input(argv[2], std::ios::binary); std::vector<virion::VirusPreset> presets; std::string error;
        if (!virion::loadVirusBank(input, presets, &error)) { std::cerr << error << '\n'; return 1; }
        for (const auto& preset : presets) std::cout << static_cast<int>(preset.program) << '\t' << preset.name << '\n';
        std::cout << presets.size() << " validated TI presets; native sound mapping pending\n"; return 0;
    }
    if (argc == 3 && std::string(argv[1]) == "validate") {
        std::ifstream input(argv[2]); virion::Patch patch; std::string error;
        if (!virion::loadPreset(input, patch, &error)) { std::cerr << error << '\n'; return 1; }
        std::cout << "Valid Virion native preset\n"; return 0;
    }
    std::cerr << "Usage: preset-tool list | save NAME FILE | validate FILE | bank-info MIDI_OR_SYSEX | list-virus FILE | report-virus FILE INDEX | convert-virus FILE INDEX OUT.virion | extract-virus FILE INDEX OUT.syx\n"; return 1;
}
