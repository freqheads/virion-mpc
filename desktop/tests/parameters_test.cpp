#include "../DesktopParameters.hpp"
#include "virion/preset_io.hpp"
#include "virion/patch_equal.hpp"
#include "virion/presets.hpp"

#include <iostream>
#include <limits>
#include <sstream>
#include <set>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

const virion::desktop::Parameter& named(const char* title) {
    for (const auto& parameter : virion::desktop::mpcParameters)
        if (std::string_view(parameter.title) == title) return parameter;
    throw std::runtime_error(std::string("Missing MPC sound control: ") + title);
}
}

int main() {
    using namespace virion;
    using namespace virion::desktop;
    require(mpcParameters.size() >= 1070, "Every maintained MPC sound binding is represented");
    require(findParameter(1) && std::string_view(findParameter(1)->title) == "Patch Volume",
            "Published desktop automation IDs are preserved");
    require(!findParameter(1000) && !findParameter(1100), "Program and MIDI ID namespaces remain reserved");
    unsigned failures = 0;
    std::set<std::string_view> titles;
    for(const auto& parameter:mpcParameters) if(!parameter.legacyStorageOnly)
        require(titles.insert(parameter.title).second,"Visible desktop sound controls have unique host names");
    for (const auto& parameter : mpcParameters) {
        require(findParameter(parameter.id) == &parameter || findParameter(parameter.id)->id == parameter.id,
                "Sound controls can be addressed by stable ID");
        require(std::isfinite(parameter.toPlain(0.)) && std::isfinite(parameter.toPlain(1.)),
                "Host endpoints are finite");
        for (double value : {0., .37, 1.}) {
            auto patch = presets::make("init");
            const auto plain = parameter.toPlain(value);
            require(setParameter(patch, parameter.id, value), "Sound write accepted");
            const auto actual = parameter.read(patch);
            if (std::abs(actual - plain) > 2e-5 * std::max(1., std::abs(plain))) {
                std::cerr << parameter.title << ": wrote " << plain << ", read " << actual << '\n';
                ++failures;
            }
        }
    }
    require(failures == 0, "All MPC control endpoints and intermediate values round-trip");

    auto echo = presets::make("init");
    const auto beforeEcho = echo;
    for (std::uint32_t id : {40u, 10186u, 10013u, 14145u})
        require(applyHostParameter(echo, id, getParameter(echo, id)), "Host replay accepted");
    require(samePatch(echo, beforeEcho),
            "Unchanged host echoes preserve native-resource admission flags and authored patch state");

    auto patch = presets::make("init");
    const auto& sustainSlope = named("MPC Env Amp Slope");
    require(setParameter(patch, sustainSlope.id, .5), "Native amplitude sustain slope is editable");
    const auto& arpLength = named("MPC Arp user Length");
    setParameter(patch, arpLength.id, 1.);
    require(patch.arpeggiator.userLength == 32, "Desktop exposes every authored arp step");

    std::ostringstream saved;
    require(saveSparsePreset(saved, patch), "Extended desktop patch saves");
    Patch restored;
    std::istringstream input(saved.str());
    require(loadPreset(input, restored), "Extended desktop patch loads");
    for (const auto& parameter : mpcParameters)
        require(std::abs(getParameter(patch, parameter.id) - getParameter(restored, parameter.id)) < 1e-6,
                "Project patch serialization preserves the complete sound-control surface");
    const auto before = patch.gain;
    require(!setParameter(patch, 1, std::numeric_limits<double>::quiet_NaN()) && patch.gain == before,
            "Nonfinite automation cannot alter a patch");
    std::cout << "PASS " << mpcParameters.size()
              << " MPC sound controls, legacy IDs, endpoints, arpeggiator, and project recall\n";
}
