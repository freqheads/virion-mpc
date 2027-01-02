"""In-memory synth smoke test for an explicitly built Virion VST3 bundle."""

import argparse
import json
import math
from pathlib import Path

import numpy as np
from dsp_lab.hosts import load_plugin
from dsp_lab.messages import pump_messages
from mido import Message
from pedalboard import VST3Plugin


DURATION = 1.25
NOTE_ON = 0.125
NOTE_OFF = 0.375


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def hosted_parameter(plugin, title):
    keys = [key for key, parameter in plugin.parameters.items() if parameter.name == title]
    require(len(keys) == 1, f"Expected one host parameter named {title!r}, found {keys!r}")
    return keys[0]


def render(plugin, rate, notes=True, controllers=()):
    midi = [
        Message("note_on", channel=0, note=60, velocity=100, time=NOTE_ON),
        Message("note_off", channel=0, note=60, velocity=64, time=NOTE_OFF),
    ] if notes else []
    audio = plugin.process(
        sorted([*midi, *controllers], key=lambda event: event.time),
        duration=DURATION,
        sample_rate=rate,
        num_channels=2,
        buffer_size=127,
        reset=True,
    )
    require(audio.shape == (2, round(rate * DURATION)), f"Wrong stereo frame count: {audio.shape}")
    require(audio.dtype == np.float32 and np.isfinite(audio).all(), "Audio must be finite float32")
    return audio


def rms(audio, rate, start, end):
    samples = audio[:, round(rate * start):round(rate * end)].astype(np.float64)
    return float(np.sqrt(np.mean(samples * samples)))


def check_rate(bundle, rate):
    synth = load_plugin(bundle, plugin_name="Virion")
    independent = load_plugin(bundle, plugin_name="Virion")
    require(synth.is_instrument and not synth.is_effect, "Virion must report an instrument")
    cutoff = hosted_parameter(synth, "Filter 1 Cutoff")
    volume = hosted_parameter(synth, "Patch Volume")
    initial_cutoff = float(getattr(independent, cutoff))
    initial_volume = float(getattr(independent, volume))

    silent = render(synth, rate, notes=False)
    require(not np.any(silent), "A fresh instance must be silent without MIDI")
    original = render(synth, rate)
    held = rms(original, rate, 0.20, 0.34)
    require(not np.any(original[:, :round(rate * NOTE_ON)]), "Audio began before Note On")
    require(held > 1e-4, "Note On produced no audible held signal")
    require(rms(original, rate, 0.39, 0.49) > 1e-5, "Note Off did not produce a release")
    require(rms(original, rate, 0.95, 1.20) < held * 1e-3, "Released note did not settle to silence")

    lower_volume = 8.0
    setattr(synth, volume, lower_volume)
    # Bulk alias notifications are serviced on the host's message thread.
    pump_messages(.05)
    require(math.isclose(float(getattr(synth, volume)), lower_volume, abs_tol=0.15),
            "Patch Volume host write failed its readback")
    quiet = render(synth, rate)
    quiet_held = rms(quiet, rate, 0.20, 0.34)
    require(0.0 < quiet_held < held * 0.65, "Patch Volume edit did not reduce the rendered level")
    mpc_volume = hosted_parameter(synth, "MPC Patch")
    require(math.isclose(float(getattr(synth, mpc_volume)), lower_volume, abs_tol=0.15),
            "The MPC volume alias did not refresh after a legacy desktop edit")
    setattr(synth, cutoff, 640.0)
    pump_messages(.05)
    require(math.isclose(float(getattr(synth, cutoff)), 640.0, abs_tol=3.0),
            "Filter 1 Cutoff host write failed its readback")
    mpc_cutoff = hosted_parameter(synth, "MPC Filter 1 Cutoff")
    require(math.isclose(float(getattr(synth, mpc_cutoff)), 640.0, abs_tol=3.0),
            "The MPC cutoff alias did not refresh after a legacy desktop edit")
    filtered = render(synth, rate)
    difference = rms(filtered - quiet, rate, 0.20, 0.34)
    require(difference > quiet_held * 0.02, "Filter 1 Cutoff edit did not alter the rendered waveform")

    require(math.isclose(float(getattr(independent, volume)), initial_volume, abs_tol=0.01),
            "Patch Volume leaked between instances")
    require(math.isclose(float(getattr(independent, cutoff)), initial_cutoff, abs_tol=0.01),
            "Filter 1 Cutoff leaked between instances")
    np.testing.assert_allclose(render(independent, rate), original, atol=1e-7, rtol=2e-6,
                               err_msg="An independent default instance changed sound")

    state_checked = hasattr(type(synth), "raw_state")
    if state_checked:
        state = synth.raw_state
        require(isinstance(state, bytes) and bool(state), "Host returned no VST3 state")
        independent.raw_state = state
        pump_messages(.05)
        require(math.isclose(float(getattr(independent, volume)), float(getattr(synth, volume)), abs_tol=0.15),
                "Patch Volume did not restore in the independent instance")
        require(math.isclose(float(getattr(independent, cutoff)), float(getattr(synth, cutoff)), abs_tol=3.0),
                "Filter 1 Cutoff did not restore in the independent instance")
        np.testing.assert_allclose(render(independent, rate), filtered, atol=1e-7, rtol=2e-6,
                                   err_msg="Restored component state rendered different audio")

    return {
        "sample_rate": rate,
        "frames": original.shape[1],
        "held_rms": held,
        "reduced_volume_rms": quiet_held,
        "cutoff_difference_rms": difference,
        "state_round_trip": state_checked,
    }


def check_midi_controllers(bundle):
    synth = load_plugin(bundle, plugin_name="Virion")
    rate = 48000
    plain = render(synth, rate)
    bent = render(synth, rate, controllers=[Message("pitchwheel", pitch=7400, time=0.24)])
    require(rms(bent - plain, rate, 0.26, 0.35) > 1e-3, "MIDI pitch bend did not reach the synth")
    sustained = render(synth, rate, controllers=[
        Message("control_change", control=64, value=127, time=0.30),
        Message("control_change", control=64, value=0, time=0.68),
    ])
    require(rms(sustained, rate, 0.55, 0.65) > 1e-3, "MIDI sustain did not keep the released note sounding")
    require(rms(sustained, rate, 1.10, 1.20) < 1e-5, "MIDI sustain release left a hanging note")
    original_reset = render(synth, rate, controllers=[
        Message("control_change", control=64, value=127, time=0.30),
        Message("control_change", control=121, value=0, time=0.45),
        Message("control_change", control=64, value=0, time=0.68),
    ])
    require(rms(original_reset, rate, 0.55, 0.65) > 1e-3,
            "CC121 must preserve the shared TI2/MPC no-op rule and the held sustain")
    killed = render(synth, rate, controllers=[Message("control_change", control=120, value=0, time=0.30)])
    require(rms(killed, rate, 0.55, 0.65) < 1e-5, "CC120 did not reach shared all-sound-off handling")


def check_edm(bundle):
    synth = load_plugin(bundle, plugin_name="Virion")
    preset = hosted_parameter(synth, "Preset")
    programs = synth.parameters[preset].valid_values
    require(len(programs) == 262, f"Expected six native and 256 EDM patches, found {len(programs)}")
    standalone = render(synth, 48000)
    setattr(synth, preset, programs[6])
    for rate in (44100, 48000, 96000):
        imported = render(synth, rate)
        require(rms(imported, rate, 0.20, 0.34) > 1e-4, f"The first EDM patch is silent at {rate} Hz")
        if rate == 48000:
            require(rms(imported - standalone, rate, 0.20, 0.34) > 1e-3,
                    "The EDM program selector did not change the engine's patch")


def check_native_equalizer(bundle, rate):
    synth = load_plugin(bundle, plugin_name="Virion")
    peer = load_plugin(bundle, plugin_name="Virion")
    controls = [hosted_parameter(synth, f"FX EQ {band} Gain") for band in ("Low", "Mid", "High")]
    for control in controls:
        for raw in range(128):
            setattr(synth, control, raw)
            require(float(getattr(synth, control)) == raw, f"Native EQ coordinate {raw} did not read back")
        setattr(synth, control, 64)
    baseline = render(synth, rate)
    require(rms(baseline, rate, 0.20, 0.34) > 1e-4, "Neutral native EQ is silent with its resource installed")
    differences = []
    for control in controls:
        setattr(synth, control, 96)
        changed = render(synth, rate)
        difference = rms(changed - baseline, rate, 0.20, 0.34)
        require(difference > 1e-6, f"Native EQ control {control} did not affect audio")
        differences.append(difference)
        setattr(synth, control, 64)
    for control, raw in zip(controls, (17, 96, 127)):
        setattr(synth, control, raw)
    reference = render(synth, rate)
    state_checked = hasattr(type(synth), "raw_state")
    if state_checked:
        peer.raw_state = synth.raw_state
        for control in controls:
            require(float(getattr(peer, control)) == float(getattr(synth, control)), "Native EQ state lost an original byte")
        np.testing.assert_allclose(render(peer, rate), reference, atol=1e-7, rtol=2e-6,
                                   err_msg="Restored native EQ state changed audio")
    return dict(sample_rate=rate, coordinates_checked=384, band_difference_rms=differences,
                state_round_trip=state_checked)


def check_native_phaser(bundle):
    rate = 48000
    synth = load_plugin(bundle, plugin_name="Virion")
    peer = load_plugin(bundle, plugin_name="Virion")
    mix = hosted_parameter(synth, "FX Phaser Mix")
    for raw in range(128):
        setattr(synth, mix, raw)
        require(float(getattr(synth, mix)) == raw, f"Native Phaser Mix {raw} did not read back")
    setattr(synth, mix, 0)
    baseline = render(synth, rate)
    setattr(synth, mix, 93)
    reference = render(synth, rate)
    difference = rms(reference - baseline, rate, 0.20, 0.34)
    require(difference > 1e-6, "Native Phaser Mix did not affect audio")
    state_checked = hasattr(type(synth), "raw_state")
    if state_checked:
        peer.raw_state = synth.raw_state
        require(float(getattr(peer, mix)) == 93, "Native Phaser state lost its Mix byte")
        np.testing.assert_allclose(render(peer, rate), reference, atol=1e-7, rtol=2e-6,
                                   err_msg="Restored native Phaser state changed audio")
    return dict(sample_rate=rate, coordinates_checked=128, difference_rms=difference,
                state_round_trip=state_checked)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("bundle", type=Path, help="Path to the built Virion.vst3 bundle")
    parser.add_argument("--edm", action="store_true", help="Test a qualified local EDM resource set")
    parser.add_argument("--native-eq", action="store_true", help="Test native EQ controls/audio/state; requires ti2-equalizer.bin")
    parser.add_argument("--native-phaser", action="store_true", help="Test native Phaser Mix/audio/state at 48 kHz; requires ti2-phaser.bin")
    args = parser.parse_args()
    bundle = args.bundle.resolve(strict=True)
    require(bundle.suffix.lower() == ".vst3", "Provide an explicit .vst3 bundle")
    discovered = VST3Plugin.get_plugin_names_for_file(str(bundle))
    require("Virion" in discovered, f"Virion was not discovered in {bundle}: {discovered!r}")
    results = []
    for rate in (44100, 48000, 96000):
        try:
            results.append(check_rate(bundle, rate))
        except Exception as error:
            raise RuntimeError(f"Virion VST3 smoke failed at {rate} Hz") from error
    check_midi_controllers(bundle)
    if args.edm:
        check_edm(bundle)
    equalizer = [check_native_equalizer(bundle, rate) for rate in (44100, 48000, 96000)] if args.native_eq else []
    phaser = check_native_phaser(bundle) if args.native_phaser else None
    print(json.dumps({"plugins": discovered, "checks": results,
                      "midi_pitch_bend_and_sustain": True, "edm_catalog": args.edm,
                      "native_equalizer": equalizer, "native_phaser": phaser}, indent=2))


if __name__ == "__main__":
    main()
