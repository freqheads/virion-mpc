#include "../DesktopBrowser.hpp"
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
}

int main() {
    using namespace virion::desktop;
    std::vector<Program> programs{
        {"Bright Pad", {}, {{3, 1}}, "factory:pad", false},
        {"USER Deep Bass", {}, {{2, 0}}, "user:deep", true},
        {"USER Neutral", {}, {}, "user:neutral", true}
    };
    BrowserSettings settings;
    require(browserMatches(programs, settings).size() == 3, "All presets are discoverable");
    settings.search = "PAD";
    require(browserMatches(programs, settings) == std::vector<std::size_t>{0}, "Search ignores ASCII case");
    settings.search.clear();
    settings.category = 1;
    require(browserMatches(programs, settings) == std::vector<std::size_t>({1, 2}), "User filter excludes factory entries");
    settings.category = 4;
    require(browserMatches(programs, settings) == std::vector<std::size_t>{0}, "A patch matches its second category");
    settings.category = 3;
    require(browserMatches(programs, settings) == std::vector<std::size_t>{2}, "Uncategorized excludes either nonzero category");
    settings.favorites.insert("user:deep");
    settings.category = 2;
    require(browserMatches(programs, settings) == std::vector<std::size_t>{1}, "Favorites use source identities");
    programs.insert(programs.begin(), {"New Factory", {}, {}, "factory:new", false});
    require(browserMatches(programs, settings) == std::vector<std::size_t>{2}, "New banks do not retarget favorites");
    settings.selectedCategories=(1u<<1)|(1u<<4);
    require(browserMatches(programs,settings).size()==3,"Multiple categories use the MPC any-selected-category union");
    settings.selectedCategories=0;
    settings.search = "\"Deep\\Bass\"";
    settings.favorites.insert("user:C:\\Patches\\name \"one\"");
    const double page = 3. / 7.;
    settings.softNames={"Brightness","Colour",""};
    const auto encoded = encodeBrowserState(settings, page);
    const auto decoded = decodeBrowserState(encoded);
    require(decoded && decoded->page == page && decoded->settings.category == settings.category &&
            decoded->settings.search == settings.search && decoded->settings.favorites == settings.favorites &&
            decoded->settings.softNames==settings.softNames && decoded->settings.selectedCategories==settings.selectedCategories,
            "Project state preserves page, category, search and escaped favorite identities");
    require(!decodeBrowserState(encoded + "garbage"), "Trailing invalid state cannot partly restore");
    require(!decodeBrowserState("VirionEditorState 1\n0 0\n\"\"\n8193\n"), "Oversized favorite counts are rejected");
    require(!decodeBrowserState("VirionEditorState 1\n0 0\n\"\"\n2\n\"same\"\n\"same\"\n"),
            "Duplicate favorite records are rejected");
    require(!decodeBrowserState(std::string(maximumBrowserStateBytes + 1, 'x')), "Oversized state input is rejected");
    std::cout << "PASS desktop search, User/category/Favorites filtering, stable source identities and project browser-state validation\n";
}
