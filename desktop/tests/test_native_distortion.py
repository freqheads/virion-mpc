"""Actual VST3 playback/state checks for Virion's retained distortion switch."""
import argparse
import json
from pathlib import Path

import numpy as np
from dsp_lab.hosts import load_plugin
from test_host import hosted_parameter, render, require, rms


def check(bundle, fixtures, rate):
    candidate = load_plugin(bundle, plugin_name="Virion")
    reference = load_plugin(bundle, plugin_name="Virion")
    mix = hosted_parameter(candidate, "FX Distortion Mix")
    drive = hosted_parameter(candidate, "FX Distortion Drive")
    cases = 0
    positive = {}
    deferred_readbacks = []
    def load_fixture(plugin, path):
        plugin.load_preset(str(path))
        direct = (float(getattr(plugin, drive)), float(getattr(plugin, mix)))
        # Exercise the same opaque host state API as the maintained core test.
        # Some hosts load a component-only .vstpreset without refreshing their
        # controller; synchronize before any queued default controls can render.
        state = plugin.raw_state
        plugin.raw_state = state
        require(plugin.raw_state == state, "Controller synchronization must preserve the exact opaque component state")
        restored = (float(getattr(plugin, drive)), float(getattr(plugin, mix)))
        require(restored == (64, 96),
                f"Opaque host state must restore Drive64/Mix96: direct={direct!r}, restored={restored!r}")
        if direct != restored:
            deferred_readbacks.append(dict(fixture=path.name, direct=direct, restored=restored))
    for expanded in (0, 1):
        load_fixture(reference, fixtures / f"native-0-{expanded}-1.vstpreset")
        dry = render(reference, rate)
        for selector in range(26):
            if selector == 4:
                continue
            load_fixture(candidate, fixtures / f"native-{selector}-{expanded}-0.vstpreset")
            load_fixture(reference, fixtures / f"native-{selector}-{expanded}-1.vstpreset")
            before_render = (float(getattr(candidate, drive)), float(getattr(candidate, mix)))
            actual, expected = render(candidate, rate), render(reference, rate)
            restored_mix, restored_drive = float(getattr(candidate, mix)), float(getattr(candidate, drive))
            require(restored_mix == 96 and restored_drive == 64,
                    f"The VST3 preset must restore Drive64/Mix96: selector={selector}, expanded={expanded}, "
                    f"before_render={before_render!r}, Drive={restored_drive!r}, Mix={restored_mix!r}, "
                    f"state_prefix={candidate.raw_state[:80]!r}")
            np.testing.assert_array_equal(actual, expected,
                                          err_msg=f"Saved switch changed native distortion{selector}, expanded{expanded}")
            require(rms(actual, rate, .20, .34) > 1e-6, "The comparison must contain audible note output")
            require(candidate.raw_state != reference.raw_state,
                    "The two host states must retain their distinct legacy switch values")
            reference.raw_state = candidate.raw_state
            np.testing.assert_array_equal(render(reference, rate), actual,
                                          err_msg="Native distortion recall changed audio")
            if expanded and selector in (2, 5, 6, 9, 15, 18, 20):
                difference = rms(actual - dry, rate, .20, .34)
                require(difference > 1e-9, f"Native family{selector} must affect audio relative to original Off")
                positive[str(selector)] = difference
            cases += 1
    return dict(sample_rate=rate, cases=cases, exact_switch_independence=True,
                exact_state_recall=True, representative_family_difference_rms=positive,
                direct_preset_readback_reconciliations=deferred_readbacks)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("bundle", type=Path)
    parser.add_argument("fixtures", type=Path)
    args = parser.parse_args()
    print(json.dumps(dict(checks=[check(args.bundle.resolve(strict=True),
                                        args.fixtures.resolve(strict=True), rate)
                                  for rate in (44100, 48000, 96000)],
                          scope="Native distortion control/state behavior; Hard4, full TI2 parity and hardware remain unqualified"),
                     indent=2))


if __name__ == "__main__":
    main()
