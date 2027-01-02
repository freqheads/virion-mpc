#pragma once

#include <cstdlib>
#include <filesystem>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shlobj.h>
#endif

namespace virion::desktop {

inline std::filesystem::path contentOverride() {
#if defined(_WIN32)
    if (const auto* value = _wgetenv(L"VIRION_VST3_CONTENT_DIR"); value && *value) return value;
#else
    if (const auto* value = std::getenv("VIRION_VST3_CONTENT_DIR"); value && *value)
        return std::filesystem::u8path(value);
#endif
    return {};
}

inline std::filesystem::path userPresetFolder() {
#if defined(_WIN32)
    if (const auto* value = _wgetenv(L"VIRION_VST3_PRESET_DIR"); value && *value) return value;
    PWSTR documents = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, KF_FLAG_DONT_VERIFY, nullptr, &documents))) {
        const auto folder = std::filesystem::path(documents) / L"Virion" / L"Patches";
        CoTaskMemFree(documents);
        return folder;
    }
#else
    if (const auto* value = std::getenv("VIRION_VST3_PRESET_DIR"); value && *value)
        return std::filesystem::u8path(value);
    if (const auto* home = std::getenv("HOME"); home && *home)
        return std::filesystem::u8path(home) / "Documents" / "Virion" / "Patches";
#endif
    return {};
}

} // namespace virion::desktop
