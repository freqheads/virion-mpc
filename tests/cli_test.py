"""Exercise the actual patch and rendering tools with an original synthetic dump."""
import pathlib
import json
import struct
import subprocess
import tempfile
import wave

ROOT = pathlib.Path(__file__).resolve().parents[1]
PRESET = ROOT / "build/preset-tool"
RENDER = ROOT / "build/render-demo"
SEQUENCE = ROOT / "build/render-sequence"
BENCHMARK = ROOT / "build/benchmark"
WAVE = ROOT / "build/wave-tool"


def run(*args, success=True):
    result = subprocess.run([str(arg) for arg in args], capture_output=True, text=True)
    assert (result.returncode == 0) == success, result.stdout + result.stderr
    return result


def preset_setting(text, key, value):
    lines = [line for line in text.splitlines() if line.split(maxsplit=1)[:1] != [key]]
    return "\n".join([*lines, f"{key} {value}"]) + "\n"


def synthetic_character_tables(analog):
    # Public routing/format fixture; these are deliberately synthetic words.
    def words(values):
        return b''.join((value & 0xffffff).to_bytes(3, 'little') for value in values)
    banks = []
    for rate, rate_word in ((44100, 1), (48000, 2)):
        body = []
        for topology, gain in (((0, 1), 0), ((0, 2), 0), ((0, 0, 0), 0),
                               ((0, 0, 2), 0), ((0, 0, 0), 4194304)):
            for stage in range(3):
                body.extend(([0] * 5) if stage >= len(topology) else
                            [2097152, 524288, 1048576, 0, 0] if topology[stage] == 2 else
                            [65536 if topology[stage] == 0 else 2097152, 32768, -16384, 1048576, -524288])
            body.append(gain)
        banks.append(struct.pack('<8I', 0x43464856, 1, rate, rate_word, 5, 3, 5, 0) + words(body))
    denominator = struct.pack('<8I', 0x44425654, 1, 26, 129, 129, 2, 0, 0) + words(
        [-0x100000] * (26 * 129) + [0x200000] * 129 + [1, 2])
    wide = struct.pack('<8I', 0x44575456, 1, 7, 4, 5, 225, 226, 0) + denominator + words(
        [0x400000, 0x8691c, 0x100000, 0x7fffff, -0x800000])
    cabinet = struct.pack('<8I', 0x42434356, 1, 8, 7, 0x5df8c, 0x59606, 0x5976f, 2) + denominator + words(
        [-0x100000, 0x400000, 0x400000, 0x300000, 0x100000, 0x10000, 0x600000])
    empty = struct.pack('<10I', 0x5e6b0, 0x5e6b6, 4, 1, 0x980000, 0x980000, 0xa80000, 0xa80000, 0, 0)
    body = analog + b''.join(banks) + wide + cabinet + empty
    return struct.pack('<16I', 0x52484356, 1, 64 + len(body), len(analog), 272,
                       len(wide), len(cabinet), 40, 2, 9, 282, 225, 226, 64, 6, 0) + body


def write_synthetic_envelope_tables(path):
    # Public coefficient fixture for CLI tests of imported patches.
    path.write_text('VirionEnvelopeTables 3 37\nattack\n' + ' '.join(['16384'] * 33) +
                    '\ndecay\n' + ' '.join(['8192'] * 37) + '\nsustain\n' +
                    ' '.join(str(i * 200000) for i in range(33)) + '\nvelocityGuard 0\n')



def write_synthetic_oscillator_tables(path):
    # Public format/routing fixture, containing no extracted firmware data.
    def section(name, values):
        return name + ' ' + ' '.join(map(str, values)) + '\n'
    curve = [i * 0x7fffff // 32 for i in range(33)]
    text = 'VirionOscillatorTables 7\nrate 48000 0\n'
    text += section('exponential', [0x400000 + i * 0x3fffff // 64 for i in range(65)])
    text += section('distribution', [0] * 28)
    text += section('density', [i * 0x7fffff // 4 for i in range(5)])
    text += section('spread', curve)
    text += section('impulse', [0] * 1792)
    text += section('subMix', curve) + section('pairedGain', curve)
    text += 'classic 4\n' + '16 16\n' * 64
    text += '-4194304 4194304 -4194304 4194304\n'
    text += section('pitchWarp', [i * 0x10000 for i in range(13)])
    text += section('grainProfile', [0] * 4)
    text += section('grainWindow', [min(i, 128 - i) * 0x7fffff // 64 for i in range(129)])
    text += section('mixProfile', [0x600000, 0x600000, -0x200000, 0x600000, -0x600000, 0x200000])
    text += section('outputHighpass', [0x3ff000, 0x1000])
    path.write_text(text)


def main():
    with tempfile.TemporaryDirectory(prefix="virion-cli-") as folder:
        work = pathlib.Path(folder)
        default = work / "default.virion"
        run(PRESET, "save", "init", default)
        assert default.read_text() == "VirionPatch 3\n"
        run(PRESET, "validate", default)
        wave_preset = work / "wave.virion"
        run(WAVE, "preset", "classic", 0, .25, wave_preset)
        assert wave_preset.read_text().startswith("VirionPatch 3\n")
        run(PRESET, "validate", wave_preset)
        parameters = bytearray(512)
        values = {10: 64, 17: 64, 20: 76, 22: 127, 25: 64, 33: 64, 36: 64, 40: 90, 41: 64,
                  44: 50, 45: 20, 46: 64, 47: 64, 48: 64, 53: 2, 55: 50, 58: 60,
                  59: 10, 60: 70, 61: 100, 63: 40, 74: 64, 75: 64, 76: 64,
                  88: 64, 89: 64, 90: 64, 91: 100, 93: 64, 144: 57, 158: 1,
                  159: 1, 160: 1, 257: 1, 258: 20}
        for offset, value in values.items():
            parameters[offset] = value
        parameters[240:250] = b"VirionTest"
        message = bytearray([0xF0, 0, 0x20, 0x33, 1, 0x10, 0x10, 1, 2])
        message += parameters[:256]
        message.append(sum(message[5:]) & 127)
        message += parameters[256:]
        message.append(sum(message[5:]) & 127)
        message.append(0xF7)
        syx = work / "source.syx"
        syx.write_bytes(message)
        track = b"\x00\xf0\x84\x0b" + message[1:] + b"\x00\xff\x2f\x00"
        midi = work / "source.mid"
        midi.write_bytes(b"MThd" + struct.pack(">IHHH", 6, 0, 1, 480)
                         + b"MTrk" + struct.pack(">I", len(track)) + track)
        for source in (syx, midi):
            assert "VirionTest" in run(PRESET, "list-virus", source).stdout
            assert "Approximate playback" in run(PRESET, "report-virus", source, 0).stderr
            extracted = work / "extracted.syx"
            run(PRESET, "extract-virus", source, 0, extracted)
            assert extracted.read_bytes() == message
        native = work / "converted.virion"
        run(PRESET, "convert-virus", syx, 0, native)
        assert native.read_text().startswith("VirionPatch 3\n")
        assert "effects.expanded " not in native.read_text()
        run(PRESET, "validate", native)
        content_native = work / "native-preset.data"
        content_native.write_bytes(native.read_bytes())
        direct, converted = work / "direct.wav", work / "converted.wav"
        assert "requires external resources" in run(RENDER, direct, midi, 0, success=False).stderr
        run(RENDER, converted, native, success=False)
        assert not direct.exists() and not converted.exists()
        run(RENDER, converted, 'pad')
        before_render=converted.read_bytes()
        run(RENDER, converted, native, success=False)
        assert converted.read_bytes()==before_render
        with wave.open(str(converted)) as audio:
            assert audio.getnchannels() == 2 and audio.getframerate() == 48000
            assert audio.getnframes() == 11 * 48000
        run(PRESET, "extract-virus", syx, 0, syx, success=False)
        alias = work / "alias.syx"
        alias.symlink_to(syx)
        run(PRESET, "convert-virus", syx, 0, alias, success=False)
        assert syx.read_bytes() == message
        run(RENDER, work / "invalid.wav", syx, "-1", success=False)
        run(RENDER, work / "invalid.wav", syx, 9999, success=False)
        assert not (work / "invalid.wav").exists()
        events=work/'events.tsv';events.write_text('0 note_on 69 100\n16000 note_off 69 0\n')
        resource=work/'envelopes.tables'
        write_synthetic_envelope_tables(resource)
        # Public synthetic EQ curves match the C++ routing fixture. Provision
        # imported, nonneutral EQ instead of silently bypassing authored gains.
        eq_curve = [0] * 0x279
        for index in range(32):
            eq_curve[0x46cc1 - 0x46b18 + 2 * index] = 0x200000
            eq_curve[0x46cc2 - 0x46b18 + 2 * index] = 0x100000
        for index in range(17):
            eq_curve[0x46d44 - 0x46b18 + index] = (index - 8) * 0x40000
            eq_curve[0x46d55 - 0x46b18 + index] = 0x400000
            eq_curve[0x46d66 - 0x46b18 + index] = 0x100000
        eq_original = struct.pack('<8I', 0x50455156, 1, 0x46b18, 0x279, 6,
                                  0x56388, 0x50773, 0x509d6) + b''.join(
            (word & 0xffffff).to_bytes(3, 'little') for word in eq_curve + [0] * 6)
        equalizer_bytes = struct.pack('<8I', 0x51455656, 1, 48000,
                                      len(eq_original), 0, 0x50773, 0, 0) + eq_original
        equalizer = work / 'equalizer.bin'
        equalizer.write_bytes(equalizer_bytes)

        oscillators = work / 'oscillators.tables'
        write_synthetic_oscillator_tables(oscillators)
        before_oscillators = oscillators.read_bytes()

        def render(*args, success=True):
            return run(SEQUENCE, *args, '--ti2-equalizer', equalizer,
                       '--ti2-oscillators', oscillators, success=success)

        before_resource=resource.read_bytes()
        no_envelopes=work/'missing-envelopes.wav'
        render(no_envelopes,native,events,48000,24000,256,success=False)
        assert not no_envelopes.exists()
        cc_preset=work/'cc-matrix.virion'
        cc_preset.write_text('VirionPatch 3\ntiModulation.enabled 1\n'
                             'tiModulation.slot0.source 8\n'
                             'tiModulation.slot0.destination0 4\n'
                             'tiModulation.slot0.amount0 32\n')
        cc_events=work/'cc-events.tsv'
        cc_output=work/'cc-output.wav'
        cc_audio={}
        for label,controller,value,block in [('zero',8,0,256),('unrelated',9,127,256),
                                              ('high',8,126,256),('full',8,127,256),
                                              ('split',8,127,37)]:
            cc_events.write_text(f'0 note_on 69 100\n1024 cc {controller} {value}\n')
            render(cc_output,cc_preset,cc_events,48000,4096,block)
            with wave.open(str(cc_output)) as audio:
                frame_bytes=audio.getnchannels()*audio.getsampwidth()
                assert frame_bytes==6
                cc_audio[label]=audio.readframes(audio.getnframes())
        assert cc_audio['zero']==cc_audio['unrelated']
        assert cc_audio['full']==cc_audio['split']
        assert cc_audio['zero'][:1024*frame_bytes]==cc_audio['full'][:1024*frame_bytes]
        assert cc_audio['zero'][1024*frame_bytes:]!=cc_audio['full'][1024*frame_bytes:]
        assert cc_audio['high']!=cc_audio['full']
        for controller,value in [(-1,0),(128,0),(8,-1),(8,128),(8,1.5)]:
            cc_events.write_text(f'0 cc {controller} {value}\n')
            before=cc_output.read_bytes()
            render(cc_output,cc_preset,cc_events,48000,4096,256,success=False)
            assert cc_output.read_bytes()==before
        # Synthetic format fixture, never firmware-derived data. Exercise the
        # actual CLI's optional Phaser resource and output-preservation guards.
        phaser_words=[0]*654
        for index in range(128):
            phaser_words[257+index]=1000+1000*index
            phaser_words[385+index]=0x200000
        phaser=work/'phaser.bin'
        phaser_bytes=struct.pack('<8I',0x52504856,2,48000,654,224,32,128,3)+b''.join(
            (word & 0xffffff).to_bytes(3,'little') for word in phaser_words)
        phaser.write_bytes(phaser_bytes)
        phaser_output=work/'phaser.wav'
        render(phaser_output,native,events,48000,24000,32,'--ti2-phaser',phaser,'--ti2-envelopes',resource)
        assert phaser_output.is_file()
        render(phaser,native,events,48000,24000,32,'--ti2-phaser',phaser,success=False)
        assert phaser.read_bytes()==phaser_bytes
        phaser_alias=work/'phaser-alias.bin';phaser_alias.symlink_to(phaser)
        render(phaser_alias,native,events,48000,24000,32,'--ti2-phaser',phaser,success=False)
        assert phaser.read_bytes()==phaser_bytes
        bad_phaser_output=work/'bad-phaser.wav'
        render(bad_phaser_output,native,events,44100,24000,32,'--ti2-phaser',phaser,success=False)
        for payload in (phaser_bytes[:-1],phaser_bytes+b'x',b'invalid'):
            malformed=work/'malformed-phaser.bin';malformed.write_bytes(payload)
            render(bad_phaser_output,native,events,48000,24000,32,'--ti2-phaser',malformed,success=False)
            assert not bad_phaser_output.exists()
        eq_output = work / 'equalizer.wav'
        eq_split = work / 'equalizer-split.wav'
        render(eq_output, native, events, 48000, 24000, 256, '--ti2-envelopes', resource)
        render(eq_split, native, events, 48000, 24000, 37, '--ti2-envelopes', resource)
        assert eq_output.read_bytes() == eq_split.read_bytes()
        before_eq_output = eq_output.read_bytes()
        rejected_oscillators = run(SEQUENCE, eq_output, native, events, 48000, 24000, 256,
                                   '--ti2-envelopes', resource, '--ti2-equalizer', equalizer,
                                   success=False)
        assert 'missing or incompatible' in rejected_oscillators.stderr
        assert eq_output.read_bytes() == before_eq_output
        for target in (oscillators, work / 'oscillators-alias.tables'):
            if target != oscillators:
                target.symlink_to(oscillators)
            render(target, native, events, 48000, 24000, 256,
                   '--ti2-envelopes', resource, success=False)
            assert oscillators.read_bytes() == before_oscillators
        rejected_eq = run(SEQUENCE, eq_output, native, events, 48000, 24000, 256,
                          '--ti2-envelopes', resource, '--ti2-oscillators', oscillators,
                          success=False)
        assert 'missing or incompatible' in rejected_eq.stderr
        assert eq_output.read_bytes() == before_eq_output
        for target in (equalizer, work / 'equalizer-alias.bin'):
            if target != equalizer:
                target.symlink_to(equalizer)
            render(target, native, events, 48000, 24000, 256,
                   '--ti2-envelopes', resource, success=False)
            assert equalizer.read_bytes() == equalizer_bytes
        rejected_rate = render(eq_output, native, events, 44100, 24000, 256,
                               '--ti2-envelopes', resource, success=False)
        assert 'Equalizer needs 48 kHz' in rejected_rate.stderr
        assert eq_output.read_bytes() == before_eq_output
        for payload in (equalizer_bytes[:-1], equalizer_bytes + b'x', b'invalid'):
            malformed = work / 'malformed-equalizer.bin'
            malformed.write_bytes(payload)
            rejected_eq = run(SEQUENCE, eq_output, native, events, 48000, 24000, 256,
                              '--ti2-envelopes', resource, '--ti2-equalizer', malformed,
                              success=False)
            assert 'Invalid TI2 Equalizer resource' in rejected_eq.stderr
            assert eq_output.read_bytes() == before_eq_output
        # Public synthetic continuous Character0 resource. Test the native
        # CLI path separately from the historical nearest-grid resource.
        hp_bytes = struct.pack('<8I', 0x50484d56, 1, 258, 2, 0x4f0bc, 0x1f04,
                               0x594a8, 0x594cd) + b''.join(
            word.to_bytes(3, 'little') for word in [0x100000] * 258 + [0, 0, 1, 2])
        boost_bytes = struct.pack('<8I', 0x57424156, 1, 65, 0x46d2c, 0x57c8d,
                                  0x57cdf, 225, 226) + hp_bytes + b''.join(
            word.to_bytes(3, 'little') for word in [0] * 65 + [0x10000, 0x20000])
        boost_resource = work / 'analog-boost-word.bin';boost_resource.write_bytes(boost_bytes)
        # These independent two-rate effect format/routing probes isolate the
        # input stages: oscillator resources support 48 kHz only. Preserve the
        # fully imported patch above for resource admission/import equivalence.
        effect_probe_text = preset_setting(native.read_text(), 'ti2OscillatorMix', 0)
        effect_probe_text = preset_setting(effect_probe_text, 'ti2OutputHighpass', 0)
        boost_text = preset_setting(effect_probe_text, 'effects.ti2CharacterAmountRaw', 96)
        for band in ('Low', 'Mid', 'High'):
            boost_text = preset_setting(boost_text, f'effects.ti2Eq{band}GainRaw', 64)
        boost_preset = work / 'analog-boost.virion';boost_preset.write_text(boost_text)
        boost_output = work / 'analog-boost.wav';boost_split = work / 'analog-boost-split.wav'
        for rate in (44100, 48000):
            run(SEQUENCE, boost_output, boost_preset, events, rate, 24000, 256,
                '--ti2-envelopes', resource, '--ti2-analog-boost-word', boost_resource)
            run(SEQUENCE, boost_split, boost_preset, events, rate, 24000, 37,
                '--ti2-envelopes', resource, '--ti2-analog-boost-word', boost_resource)
            assert boost_output.read_bytes() == boost_split.read_bytes()
        before_boost = boost_output.read_bytes()
        boost_dry = work / 'analog-boost-dry.virion'
        boost_dry.write_text(preset_setting(boost_text, 'effects.ti2CharacterAmountRaw', 0))
        run(SEQUENCE, boost_split, boost_dry, events, 48000, 24000, 256,
            '--ti2-envelopes', resource)
        assert boost_split.read_bytes() != before_boost
        ordinary_boost_dry = boost_split.read_bytes()
        boost_expanded = work / 'analog-boost-expanded.virion'
        boost_expanded.write_text(preset_setting(boost_text, 'effects.expanded', 1))
        expanded_boost_output = work / 'analog-boost-expanded.wav'
        run(SEQUENCE, expanded_boost_output, boost_expanded, events, 48000, 24000, 256,
            '--ti2-envelopes', resource, '--ti2-analog-boost-word', boost_resource)
        run(SEQUENCE, boost_split, boost_expanded, events, 48000, 24000, 37,
            '--ti2-envelopes', resource, '--ti2-analog-boost-word', boost_resource)
        assert expanded_boost_output.read_bytes() == boost_split.read_bytes()
        expanded_boost_dry = work / 'analog-boost-expanded-dry.virion'
        expanded_boost_dry.write_text(preset_setting(boost_dry.read_text(), 'effects.expanded', 1))
        run(SEQUENCE, boost_split, expanded_boost_dry, events, 48000, 24000, 256,
            '--ti2-envelopes', resource)
        assert expanded_boost_output.read_bytes() != boost_split.read_bytes()
        print('Analog Boost full-chain profile diagnostic: dry_equal=' +
              str(ordinary_boost_dry == boost_split.read_bytes()))
        run(SEQUENCE, boost_output, boost_preset, events, 48000, 24000, 256,
            '--ti2-envelopes', resource, success=False)
        assert boost_output.read_bytes() == before_boost
        boost_bypass = work / 'analog-boost-bypass.virion'
        boost_bypass.write_text(preset_setting(boost_text, 'effects.characterEnabled', 0))
        run(SEQUENCE, boost_split, boost_bypass, events, 48000, 24000, 37,
            '--ti2-envelopes', resource, '--ti2-analog-boost-word', boost_resource)
        assert boost_split.read_bytes() == before_boost
        for payload in (boost_bytes[:-1], boost_bytes + b'x', b'invalid'):
            malformed = work / 'malformed-analog-boost.bin';malformed.write_bytes(payload)
            run(SEQUENCE, boost_output, boost_preset, events, 48000, 24000, 256,
                '--ti2-envelopes', resource, '--ti2-analog-boost-word', malformed, success=False)
            assert boost_output.read_bytes() == before_boost
        for rate in (32000, 96000):
            run(SEQUENCE, boost_output, boost_preset, events, rate, 24000, 256,
                '--ti2-analog-boost-word', boost_resource, success=False)
            assert boost_output.read_bytes() == before_boost
        boost_alias = work / 'analog-boost-alias.bin';boost_alias.symlink_to(boost_resource)
        for target in (boost_resource, boost_alias):
            run(SEQUENCE, target, boost_preset, events, 48000, 24000, 256,
                '--ti2-analog-boost-word', boost_resource, success=False)
            assert boost_resource.read_bytes() == boost_bytes
        character_bytes = synthetic_character_tables(boost_bytes)
        character_resource = work / 'character.bin';character_resource.write_bytes(character_bytes)
        character_preset = work / 'character.virion'
        character_output = work / 'character.wav';character_split = work / 'character-split.wav'
        for selector in range(9):
            for rate in (44100, 48000):
                for expanded in (0, 1):
                    text = preset_setting(boost_text, 'effects.characterType', selector)
                    text = preset_setting(text, 'ti2OriginalRaw282', selector)
                    text = preset_setting(text, 'effects.expanded', expanded)
                    character_preset.write_text(text)
                    for output, block in ((character_output, 256), (character_split, 37)):
                        run(SEQUENCE, output, character_preset, events, rate, 24000, block,
                            '--ti2-envelopes', resource, '--ti2-character', character_resource)
                    assert character_output.read_bytes() == character_split.read_bytes()
        before_character = character_output.read_bytes()
        for payload in (character_bytes[:-1], character_bytes + b'x', b'invalid'):
            malformed = work / 'malformed-character.bin';malformed.write_bytes(payload)
            run(SEQUENCE, character_output, character_preset, events, 48000, 24000, 256,
                '--ti2-envelopes', resource, '--ti2-character', malformed, success=False)
            assert character_output.read_bytes() == before_character
        for rate in (32000, 96000):
            run(SEQUENCE, character_output, character_preset, events, rate, 24000, 256,
                '--ti2-character', character_resource, success=False)
            assert character_output.read_bytes() == before_character
        character_alias = work / 'character-alias.bin';character_alias.symlink_to(character_resource)
        for target in (character_resource, character_alias):
            run(SEQUENCE, target, character_preset, events, 48000, 24000, 256,
                '--ti2-character', character_resource, success=False)
            assert character_resource.read_bytes() == character_bytes
        for flags in ([], ['--ti2-analog-boost-word', boost_resource],
                      ['--ti2-character', character_resource, '--ti2-effect-research-models', 1]):
            run(SEQUENCE, character_output, character_preset, events, 48000, 24000, 256,
                '--ti2-envelopes', resource, *flags, success=False)
            assert character_output.read_bytes() == before_character
        sequence_direct=work/'sequence-direct.wav' ;sequence_native=work/'sequence-native.wav'
        render(sequence_direct,midi,events,48000,24000,256,'-','-','-',0,'--ti2-envelopes',resource)
        render(sequence_native,native,events,48000,24000,256,'--ti2-envelopes',resource)
        assert sequence_direct.read_bytes()==sequence_native.read_bytes()
        sequence_header=work/'sequence-header.wav'
        render(sequence_header,content_native,events,48000,24000,256,'--ti2-envelopes',resource)
        assert sequence_header.read_bytes()==sequence_native.read_bytes()
        # Broader legacy room models remain opt-in. A genuine Off control
        # stays independent of the optional resource in the default path.
        effect_resource=work/'effects.tables'
        effect_lines=['VirionEffectPresets 1']
        for room in range(4):
            effect_lines += [f'geometry{room}',' '.join(str(100+room*100+i) for i in range(43)),
                             f'curve{room}',' '.join(str(min(8388607,i*1048576)) for i in range(9))]
        effect_lines += ['sharedDelayRecords','0 0 0 8388607 -1 0 -2 0 -3 0 '+'12 8388607 '*21]
        effect_resource.write_text('\n'.join(effect_lines)+'\n')
        with_effects=work/'with-effects.wav'
        render(with_effects,native,events,48000,24000,37,'--ti2-effects',effect_resource,'--ti2-envelopes',resource)
        assert with_effects.read_bytes()==sequence_native.read_bytes()
        research_effects=work/'research-effects.wav'
        rejected_eq = render(research_effects,native,events,48000,24000,37,'--ti2-effects',effect_resource,'--ti2-effect-research-models',1,'--ti2-envelopes',resource,success=False)
        assert 'missing or incompatible' in rejected_eq.stderr
        assert not research_effects.exists()
        legacy_eq = work / 'legacy-equalizer.virion'
        legacy_eq.write_text(preset_setting(native.read_text(), 'effects.ti2EqualizerRawValid', 0))
        legacy_eq_output = work / 'legacy-equalizer.wav'
        render(legacy_eq_output,legacy_eq,events,48000,24000,37,'--ti2-envelopes',resource)
        render(research_effects,legacy_eq,events,48000,24000,37,'--ti2-effects',effect_resource,'--ti2-effect-research-models',1,'--ti2-envelopes',resource)
        assert research_effects.read_bytes()!=legacy_eq_output.read_bytes()
        reverb_off=work/'reverb-off.virion'
        reverb_off.write_text(preset_setting(native.read_text(),'effects.reverbMode',0))
        without_resource=work/'off-without-resource.wav'
        with_resource=work/'off-with-resource.wav'
        render(without_resource,reverb_off,events,48000,24000,256,'--ti2-envelopes',resource)
        render(with_resource,reverb_off,events,48000,24000,37,'--ti2-effects',effect_resource,'--ti2-envelopes',resource)
        assert without_resource.read_bytes()==with_resource.read_bytes()
        expanded=work/'expanded.virion'
        # Expanded FX now dispatches the original native EQ insert. Keep
        # its legacy EQ compatibility cohort separate.
        expanded.write_text(preset_setting(native.read_text(), 'effects.expanded', 1))
        render(with_effects, expanded, events, 48000, 24000, 256,
               '--ti2-effects', effect_resource, '--ti2-envelopes', resource)
        assert with_effects.is_file()
        expanded.write_text(preset_setting(expanded.read_text(), 'effects.ti2EqualizerRawValid', 0))
        render(with_effects,expanded,events,48000,24000,256,'--ti2-effects',effect_resource,'--ti2-envelopes',resource)
        other_block=work/'effects-small-block.wav'
        render(other_block,expanded,events,48000,24000,37,'--ti2-effects',effect_resource,'--ti2-envelopes',resource)
        assert with_effects.read_bytes()==other_block.read_bytes()
        assert with_effects.read_bytes()!=sequence_native.read_bytes()
        saved_effects=effect_resource.read_bytes()
        render(effect_resource,expanded,events,48000,24000,256,'--ti2-effects',effect_resource,success=False)
        assert effect_resource.read_bytes()==saved_effects
        invalid_effects=work/'invalid-effects.tables';invalid_effects.write_text('VirionEffectPresets 2\n')
        bad_effect_output=work/'bad-effect.wav'
        render(bad_effect_output,expanded,events,48000,24000,256,'--ti2-effects',invalid_effects,success=False)
        assert not bad_effect_output.exists()
        # A converted preset has no implicit host tempo. Preserve original source
        # tempo explicitly when comparing clocked modulation through native overrides.
        tempo_parameters=bytearray(parameters)
        for key,value in {144:30,146:5,74:80,75:80}.items():tempo_parameters[key]=value
        tempo_message=bytearray([0xf0,0,0x20,0x33,1,0x10,0x10,1,2])+tempo_parameters[:256]
        tempo_message.append(sum(tempo_message[5:])&127);tempo_message+=tempo_parameters[256:]
        tempo_message.append(sum(tempo_message[5:])&127);tempo_message.append(0xf7)
        tempo_source=work/'tempo.syx';tempo_source.write_bytes(tempo_message)
        tempo_preset=work/'tempo.virion';run(PRESET,'convert-virus',tempo_source,0,tempo_preset)
        tempo_direct=work/'tempo-direct.wav';tempo_override=work/'tempo-override.wav';tempo_default=work/'tempo-default.wav'
        render(tempo_direct,tempo_source,events,48000,24000,256,'--ti2-envelopes',resource)
        render(tempo_override,tempo_preset,events,48000,24000,37,'--tempo',93,'--ti2-envelopes',resource)
        render(tempo_default,tempo_preset,events,48000,24000,256,'--ti2-envelopes',resource)
        assert tempo_direct.read_bytes()==tempo_override.read_bytes()
        assert tempo_direct.read_bytes()!=tempo_default.read_bytes()
        for invalid_tempo in ('nan','inf','93junk','19','301'):
            rejected=work/'rejected-tempo.wav'
            render(rejected,tempo_preset,events,48000,24000,256,'--tempo',invalid_tempo,success=False)
            assert not rejected.exists()
        render(events,native,events,48000,24000,256,success=False)
        assert events.read_text().startswith('0 note_on')
        render(syx,syx,events,48000,24000,256,success=False)
        assert syx.read_bytes()==message
        recovered=work/'recovered.wav';recovered_native=work/'recovered-native.wav'
        result=render(recovered,midi,events,48000,24000,256,'--ti2-envelopes',resource)
        assert 'Native TI2 amplitude stages enabled' in result.stderr
        render(recovered_native,native,events,48000,24000,37,'--ti2-envelopes',resource)
        assert recovered.read_bytes()==recovered_native.read_bytes()
        assert recovered.read_bytes()==sequence_direct.read_bytes()
        section_preset=work/'section.virion'
        # The resource-backed imported mixer already applies recovered section
        # gain. Isolate the legacy mixer to exercise this CLI opt-in separately.
        section_text = preset_setting(native.read_text(), 'ti2OscillatorMix', 0)
        section_preset.write_text(preset_setting(section_text,'oscillatorSectionGain',.5))
        section_default=work/'section-default.wav';section_enabled=work/'section-enabled.wav';section_other=work/'section-other.wav'
        render(section_default,section_preset,events,48000,24000,256,'--ti2-envelopes',resource)
        render(section_other,section_preset,events,48000,24000,37,'--ti2-envelopes',resource,'--ti2-section-gain',0)
        assert section_default.read_bytes()==section_other.read_bytes()
        render(section_enabled,section_preset,events,48000,24000,256,'--ti2-envelopes',resource,'--ti2-section-gain',1)
        render(section_other,section_preset,events,48000,24000,37,'--ti2-section-gain',1,'--ti2-envelopes',resource)
        assert section_enabled.read_bytes()==section_other.read_bytes()
        assert section_enabled.read_bytes()!=section_default.read_bytes()
        rejected_section=work/'rejected-section.wav'
        for value in ('2','-1','nan'):
            render(rejected_section,native,events,48000,24000,256,'--ti2-section-gain',value,success=False)
            assert not rejected_section.exists()
        render(rejected_section,native,events,48000,24000,256,'--ti2-section-gain',1,success=False)
        assert not rejected_section.exists()
        render(resource,native,events,48000,24000,256,'--ti2-envelopes',resource,success=False)
        assert resource.read_bytes()==before_resource
        unsupported=work/'unsupported-rate.wav'
        render(unsupported,native,events,96000,24000,256,'--ti2-envelopes',resource,success=False)
        assert not unsupported.exists()
        filters=work/'filters.tables'
        filters.write_text('VirionFilterTables 1\nfeedback\n'+' '.join(['0']*288)+
            '\nfrequency\n'+' '.join(['0']*32)+''.join('\ngain'+str(i)+'\n'+' '.join(['8388607']*9) for i in range(4))+'\n')
        combined=work/'combined.wav';combined_native=work/'combined-native.wav'
        render(combined,midi,events,48000,24000,256,'--ti2-filters',filters,'--ti2-envelopes',resource)
        render(combined_native,native,events,48000,24000,37,'--ti2-envelopes',resource,'--ti2-filters',filters)
        assert combined.read_bytes()==combined_native.read_bytes()
        # Setup-only opt-in: normal and paired processing preserve the same
        # authored four-lane resource-backed render across callback sizes.
        paired_preset=work/'paired.virion'
        paired_preset.write_text(preset_setting(native.read_text(),'unison',4))
        scalar_out=work/'paired-off.wav';paired_out=work/'paired-on.wav'
        render(scalar_out,paired_preset,events,48000,24000,256,
            '--ti2-filters',filters,'--paired-filters',0,'--ti2-envelopes',resource)
        render(paired_out,paired_preset,events,48000,24000,37,
            '--paired-filters',1,'--ti2-filters',filters,'--ti2-envelopes',resource)
        assert scalar_out.read_bytes()==paired_out.read_bytes()
        rejected_pair=work/'invalid-paired.wav'
        for value in ('2','-1','invalid'):
            render(rejected_pair,paired_preset,events,48000,24000,256,
                '--paired-filters',value,success=False)
        render(rejected_pair,paired_preset,events,48000,24000,256,
            '--paired-filters',0,'--paired-filters',1,success=False)
        assert not rejected_pair.exists()
        recovered_filter=work/'experimental-filter.wav';recovered_native=work/'experimental-filter-native.wav'
        render(recovered_filter,midi,events,48000,24000,256,'--ti2-envelopes',resource,'--ti2-filter-envelope',1)
        render(recovered_native,native,events,48000,24000,37,'--ti2-filter-envelope',1,'--ti2-envelopes',resource)
        assert recovered_filter.read_bytes()==recovered_native.read_bytes()
        invalid_filter=work/'invalid-filter-mode.wav'
        render(invalid_filter,native,events,48000,24000,256,'--ti2-filter-envelope',2,success=False)
        render(invalid_filter,native,events,48000,24000,256,'--ti2-filter-envelope',1,success=False)
        assert not invalid_filter.exists()
        filter_bytes=filters.read_bytes()
        render(filters,native,events,48000,24000,256,'--ti2-filters',filters,success=False)
        assert filters.read_bytes()==filter_bytes
        render(unsupported,native,events,96000,24000,256,'--ti2-filters',filters,success=False)
        assert not unsupported.exists()
        analog_parameters=bytearray(parameters);analog_parameters[51]=6;analog_parameters[36]=64
        analog_message=bytearray([0xf0,0,0x20,0x33,1,0x10,0x10,1,2])+analog_parameters[:256]
        analog_message.append(sum(analog_message[5:])&127);analog_message+=analog_parameters[256:]
        analog_message.append(sum(analog_message[5:])&127);analog_message.append(0xf7)
        analog_source=work/'analog.syx';analog_source.write_bytes(analog_message)
        analog_native=work/'analog.virion';run(PRESET,'convert-virus',analog_source,0,analog_native)
        missing_analog=work/'missing-analog.wav'
        render(missing_analog,analog_source,events,48000,24000,256,success=False)
        render(missing_analog,analog_source,events,48000,24000,256,'--ti2-filters',filters,success=False)
        assert not missing_analog.exists()
        analog_resource=work/'analog.tables'
        analog_resource.write_text(filters.read_text().replace('VirionFilterTables 1','VirionFilterTables 2')+
            '\nanalogResonance\n'+' '.join(['0']*17)+'\nanalogWarp\n'+' '.join(['0']*18)+
            '\nexponential\n'+' '.join(str(min(8388607,round(2**(i/64-1)*8388608))) for i in range(65))+'\n')
        analog_direct=work/'analog-direct.wav';analog_converted=work/'analog-converted.wav'
        render(analog_direct,analog_source,events,48000,24000,256,'--ti2-filters',analog_resource,'--ti2-envelopes',resource)
        render(analog_converted,analog_native,events,48000,24000,37,'--ti2-filters',analog_resource,'--ti2-envelopes',resource)
        assert analog_direct.read_bytes()==analog_converted.read_bytes()
        parallel_resource=work/'parallel.tables'
        parallel_resource.write_text(analog_resource.read_text().replace('VirionFilterTables 2','VirionFilterTables 3')+
            '\nbalanceCurve\n'+' '.join(str(min(8388607,-8388608+2097152*i)) for i in range(9))+
            '\nparallelProfile\n1048576 2097152 0 2097152 -1048576 0\n')
        render(combined,midi,events,48000,24000,256,'--ti2-filters',parallel_resource,'--ti2-envelopes',resource)
        render(combined_native,native,events,48000,24000,37,'--ti2-envelopes',resource,'--ti2-filters',parallel_resource)
        assert combined.read_bytes()==combined_native.read_bytes()
        timed=run(BENCHMARK,'init',48000,256,1,1,1,'--ti2-envelopes',resource,'--ti2-filters',parallel_resource,'--first-note',69)
        cpu=json.loads(timed.stdout)
        assert cpu['ti2_envelope_resource'] and cpu['ti2_filter_resource_version']==3 and cpu['first_note']==69
        assert len(cpu['trials'])==1 and cpu['trials'][0]['active_voices']==1 and cpu['trials'][0]['peak_final_block']>0
        run(BENCHMARK,'init',48000,256,2,1,1,'--first-note',127,success=False)
        run(BENCHMARK,'init',96000,256,1,1,1,'--ti2-envelopes',resource,success=False)
        run(BENCHMARK,'init',48000,256,1,1,1,'--ti2-filters',work/'missing.tables',success=False)
        damaged = bytearray(message)
        damaged[265] ^= 1
        syx.write_bytes(damaged)
        run(PRESET, "list-virus", syx, success=False)
    print("PASS: sparse native CLI presets, SysEx/MIDI lossless extraction, conversion/render equivalence, output guards")


if __name__ == "__main__":
    main()
