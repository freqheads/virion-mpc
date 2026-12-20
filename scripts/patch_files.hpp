#pragma once
#include "virion/preset_io.hpp"
#include "virion/virus_import.hpp"
#include <charconv>
#include <filesystem>
#include <fstream>
#include <system_error>

namespace cli {
inline bool index(const char* text, std::size_t& result) {
    const std::string value(text);
    const auto parsed = std::from_chars(value.data(), value.data() + value.size(), result);
    return !value.empty() && parsed.ec == std::errc{} && parsed.ptr == value.data() + value.size();
}
inline bool distinct(const std::string& input, const std::string& output) {
    std::error_code error;
    const auto a = std::filesystem::weakly_canonical(input, error);
    if (error) return false;
    const auto b = std::filesystem::weakly_canonical(output, error);
    if (error || a == b) return false;
    const bool same = std::filesystem::equivalent(input, output, error);
    return error || !same;
}
inline bool bank(const std::string& path, virion::VirusBank& output, std::string& error) {
    std::ifstream input(path, std::ios::binary);
    if (!input) { error = "Cannot open input file"; return false; }
    return virion::loadVirusBank(input, output, &error);
}
inline bool patch(const std::string& path, std::size_t selected, virion::Patch& output, double& tempo,
    std::vector<std::string>& warnings, std::string& error) {
    std::ifstream input(path, std::ios::binary);
    if (!input) { error = "Cannot open input file"; return false; }
    char marker[4]{}; input.read(marker, 4); input.clear(); input.seekg(0);
    if (std::string(marker,4) == "Viri") {
        if (selected) { error = "Native preset contains one patch; index must be zero"; return false; }
        return virion::loadPreset(input, output, &error);
    }
    virion::VirusBank patches;
    if (!virion::loadVirusBank(input, patches, &error)) return false;
    if (selected >= patches.patches.size()) { error = "Patch index out of range"; return false; }
    const auto converted = virion::importVirusSingle(patches.patches[selected]);
    output = converted.patch; tempo = converted.tempo; warnings = converted.warnings;
    warnings.push_back(std::to_string(converted.unmappedParameters.size()) + " parameter bytes retained in source but not mapped to native controls.");
    return true;
}
} // namespace cli
