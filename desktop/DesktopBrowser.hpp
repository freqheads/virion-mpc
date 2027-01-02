#pragma once

#include "DesktopContent.hpp"
#include <set>
#include <string_view>
#include <iomanip>
#include <sstream>
#include <cmath>
#include <optional>
#include <iterator>

namespace virion::desktop {

// Browser filtering runs on the editor thread. A favorite uses a stable source
// identity rather than a list index, so adding another bank cannot retarget it.
struct BrowserSettings {
    std::string search;
    std::array<std::string,3> softNames{};
    unsigned category = 0;
    std::uint32_t selectedCategories=0;
    std::set<std::string> favorites;
};

struct BrowserState {
    BrowserSettings settings;
    double page = 0.;
};

inline constexpr std::size_t maximumBrowserStateBytes = 8 * 1024 * 1024;

inline constexpr const char* browserCategories[]{
    "All", "User", "Favorites", "Uncategorized", "Lead", "Bass", "Pad", "Decay", "Pluck", "Acid", "Classic",
    "Arpeggiator", "Effects", "Drums", "Percussion", "Input", "Vocoder", "Favourite 1", "Favourite 2", "Favourite 3",
    "Organ", "Piano", "String", "FM", "Digital", "Atomizer"
};

inline std::string browserSearchKey(std::string text) {
    for (auto& character : text) character = char(std::tolower(static_cast<unsigned char>(character)));
    return text;
}

inline std::vector<std::size_t> browserMatches(const std::vector<Program>& programs,
                                               const BrowserSettings& settings) {
    const auto query = browserSearchKey(settings.search);
    std::vector<std::size_t> matches;
    for (std::size_t index = 0; index < programs.size(); ++index) {
        const auto& program = programs[index];
        if (!query.empty() && browserSearchKey(program.name).find(query) == std::string::npos) continue;
        const auto categories=settings.selectedCategories ? settings.selectedCategories :
            settings.category ? (1u<<settings.category) : 0u;
        bool accepted=categories==0;
        if ((categories&(1u<<1)) && program.user) accepted=true;
        if ((categories&(1u<<2)) && settings.favorites.count(program.favoriteKey)) accepted=true;
        for (unsigned choice=3;choice<std::size(browserCategories);++choice) if (categories&(1u<<choice)) {
            const auto category=choice-3;
            if (category==0 ? program.categories[0]==0 && program.categories[1]==0 :
                program.categories[0]==category || program.categories[1]==category) accepted=true;
        }
        if (!accepted) continue;
        matches.push_back(index);
    }
    return matches;
}

inline std::string encodeBrowserState(const BrowserSettings& settings, double page) {
    if (!std::isfinite(page) || page < 0. || page > 1. || settings.category >= std::size(browserCategories) ||
        settings.search.size() > 48 || settings.favorites.size() > 8192 || settings.selectedCategories >= (1u<<std::size(browserCategories)) || (settings.selectedCategories&1u)) return {};
    std::ostringstream state;
    for (const auto& name : settings.softNames) if (name.size() > 31) return {};
    state << "VirionEditorState 3\n" << std::setprecision(17) << page << ' ' << settings.category << '\n'
          << std::quoted(settings.search) << '\n' << settings.favorites.size() << '\n';
    for (const auto& favorite : settings.favorites) {
        if (favorite.empty() || favorite.size() > 8192) return {};
        state << std::quoted(favorite) << '\n';
    }
    for (const auto& name : settings.softNames) state << std::quoted(name) << '\n';
    state << settings.selectedCategories << '\n';
    const auto bytes = state.str();
    return bytes.size() <= maximumBrowserStateBytes ? bytes : std::string{};
}

inline std::optional<BrowserState> decodeBrowserState(std::string_view bytes) {
    if (bytes.empty() || bytes.size() > maximumBrowserStateBytes) return {};
    std::istringstream stream{std::string(bytes)};
    std::string tag;
    std::size_t count = 0;
    BrowserState result;
    if (!std::getline(stream, tag) || (tag != "VirionEditorState 1" && tag != "VirionEditorState 2" && tag != "VirionEditorState 3") ||
        !(stream >> result.page >> result.settings.category >> std::quoted(result.settings.search) >> count) ||
        !std::isfinite(result.page) || result.page < 0. || result.page > 1. ||
        result.settings.category >= std::size(browserCategories) || result.settings.search.size() > 48 || count > 8192) return {};
    for (std::size_t i = 0; i < count; ++i) {
        std::string key;
        if (!(stream >> std::quoted(key)) || key.empty() || key.size() > 8192 ||
            !result.settings.favorites.insert(std::move(key)).second) return {};
    }
    if (tag != "VirionEditorState 1") for (auto& name : result.settings.softNames)
        if (!(stream >> std::quoted(name)) || name.size() > 31) return {};
    if (tag == "VirionEditorState 3" && (!(stream >> result.settings.selectedCategories) ||
        result.settings.selectedCategories >= (1u<<std::size(browserCategories)) || (result.settings.selectedCategories&1u))) return {};
    stream >> std::ws;
    return stream.eof() ? std::optional<BrowserState>(std::move(result)) : std::nullopt;
}

} // namespace virion::desktop
