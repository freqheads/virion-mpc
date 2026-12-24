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
        assert "Approximate playback" in run(RENDER, direct, midi, 0).stderr
        run(RENDER, converted, native)
        assert direct.read_bytes() == converted.read_bytes()
        with wave.open(str(direct)) as audio:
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
        sequence_direct=work/'sequence-direct.wav';sequence_native=work/'sequence-native.wav'
        run(SEQUENCE,sequence_direct,midi,events,48000,24000,256,'-','-','-',0)
        run(SEQUENCE,sequence_native,native,events,48000,24000,256)
        assert sequence_direct.read_bytes()==sequence_native.read_bytes()
        sequence_header=work/'sequence-header.wav'
        run(SEQUENCE,sequence_header,content_native,events,48000,24000,256)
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
        run(SEQUENCE,with_effects,native,events,48000,24000,37,'--ti2-effects',effect_resource)
        assert with_effects.read_bytes()==sequence_native.read_bytes()
        research_effects=work/'research-effects.wav'
        run(SEQUENCE,research_effects,native,events,48000,24000,37,'--ti2-effects',effect_resource,'--ti2-effect-research-models',1)
        assert research_effects.read_bytes()!=sequence_native.read_bytes()
        reverb_off=work/'reverb-off.virion'
        reverb_off.write_text(preset_setting(native.read_text(),'effects.reverbMode',0))
        without_resource=work/'off-without-resource.wav'
        with_resource=work/'off-with-resource.wav'
        run(SEQUENCE,without_resource,reverb_off,events,48000,24000,256)
        run(SEQUENCE,with_resource,reverb_off,events,48000,24000,37,'--ti2-effects',effect_resource)
        assert without_resource.read_bytes()==with_resource.read_bytes()
        expanded=work/'expanded.virion'
        expanded.write_text(preset_setting(native.read_text(),'effects.expanded',1))
        run(SEQUENCE,with_effects,expanded,events,48000,24000,256,'--ti2-effects',effect_resource)
        other_block=work/'effects-small-block.wav'
        run(SEQUENCE,other_block,expanded,events,48000,24000,37,'--ti2-effects',effect_resource)
        assert with_effects.read_bytes()==other_block.read_bytes()
        assert with_effects.read_bytes()!=sequence_native.read_bytes()
        saved_effects=effect_resource.read_bytes()
        run(SEQUENCE,effect_resource,expanded,events,48000,24000,256,'--ti2-effects',effect_resource,success=False)
        assert effect_resource.read_bytes()==saved_effects
        invalid_effects=work/'invalid-effects.tables';invalid_effects.write_text('VirionEffectPresets 2\n')
        bad_effect_output=work/'bad-effect.wav'
        run(SEQUENCE,bad_effect_output,expanded,events,48000,24000,256,'--ti2-effects',invalid_effects,success=False)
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
        run(SEQUENCE,tempo_direct,tempo_source,events,48000,24000,256)
        run(SEQUENCE,tempo_override,tempo_preset,events,48000,24000,37,'--tempo',93)
        run(SEQUENCE,tempo_default,tempo_preset,events,48000,24000,256)
        assert tempo_direct.read_bytes()==tempo_override.read_bytes()
        assert tempo_direct.read_bytes()!=tempo_default.read_bytes()
        for invalid_tempo in ('nan','inf','93junk','19','301'):
            rejected=work/'rejected-tempo.wav'
            run(SEQUENCE,rejected,tempo_preset,events,48000,24000,256,'--tempo',invalid_tempo,success=False)
            assert not rejected.exists()
        run(SEQUENCE,events,native,events,48000,24000,256,success=False)
        assert events.read_text().startswith('0 note_on')
        run(SEQUENCE,syx,syx,events,48000,24000,256,success=False)
        assert syx.read_bytes()==message
        resource=work/'envelopes.tables'
        resource.write_text('VirionEnvelopeTables 2 37\nattack\n'+' '.join(['16384']*33)+
            '\ndecay\n'+' '.join(['8192']*37)+'\nsustain\n'+
            ' '.join(str(i*200000) for i in range(33))+'\n')
        before_resource=resource.read_bytes()
        recovered=work/'recovered.wav';recovered_native=work/'recovered-native.wav'
        result=run(SEQUENCE,recovered,midi,events,48000,24000,256,'--ti2-envelopes',resource)
        assert 'Native TI2 amplitude stages enabled' in result.stderr
        run(SEQUENCE,recovered_native,native,events,48000,24000,37,'--ti2-envelopes',resource)
        assert recovered.read_bytes()==recovered_native.read_bytes()
        assert recovered.read_bytes()!=sequence_direct.read_bytes()
        section_preset=work/'section.virion'
        section_preset.write_text(preset_setting(native.read_text(),'oscillatorSectionGain',.5))
        section_default=work/'section-default.wav';section_enabled=work/'section-enabled.wav';section_other=work/'section-other.wav'
        run(SEQUENCE,section_default,section_preset,events,48000,24000,256,'--ti2-envelopes',resource)
        run(SEQUENCE,section_other,section_preset,events,48000,24000,37,'--ti2-envelopes',resource,'--ti2-section-gain',0)
        assert section_default.read_bytes()==section_other.read_bytes()
        run(SEQUENCE,section_enabled,section_preset,events,48000,24000,256,'--ti2-envelopes',resource,'--ti2-section-gain',1)
        run(SEQUENCE,section_other,section_preset,events,48000,24000,37,'--ti2-section-gain',1,'--ti2-envelopes',resource)
        assert section_enabled.read_bytes()==section_other.read_bytes()
        assert section_enabled.read_bytes()!=section_default.read_bytes()
        rejected_section=work/'rejected-section.wav'
        for value in ('2','-1','nan'):
            run(SEQUENCE,rejected_section,native,events,48000,24000,256,'--ti2-section-gain',value,success=False)
            assert not rejected_section.exists()
        run(SEQUENCE,rejected_section,native,events,48000,24000,256,'--ti2-section-gain',1,success=False)
        assert not rejected_section.exists()
        run(SEQUENCE,resource,native,events,48000,24000,256,'--ti2-envelopes',resource,success=False)
        assert resource.read_bytes()==before_resource
        unsupported=work/'unsupported-rate.wav'
        run(SEQUENCE,unsupported,native,events,96000,24000,256,'--ti2-envelopes',resource,success=False)
        assert not unsupported.exists()
        filters=work/'filters.tables'
        filters.write_text('VirionFilterTables 1\nfeedback\n'+' '.join(['0']*288)+
            '\nfrequency\n'+' '.join(['0']*32)+''.join('\ngain'+str(i)+'\n'+' '.join(['8388607']*9) for i in range(4))+'\n')
        combined=work/'combined.wav';combined_native=work/'combined-native.wav'
        run(SEQUENCE,combined,midi,events,48000,24000,256,'--ti2-filters',filters,'--ti2-envelopes',resource)
        run(SEQUENCE,combined_native,native,events,48000,24000,37,'--ti2-envelopes',resource,'--ti2-filters',filters)
        assert combined.read_bytes()==combined_native.read_bytes()
        # Setup-only opt-in: normal and paired processing preserve the same
        # authored four-lane resource-backed render across callback sizes.
        paired_preset=work/'paired.virion'
        paired_preset.write_text(preset_setting(native.read_text(),'unison',4))
        scalar_out=work/'paired-off.wav';paired_out=work/'paired-on.wav'
        run(SEQUENCE,scalar_out,paired_preset,events,48000,24000,256,
            '--ti2-filters',filters,'--paired-filters',0)
        run(SEQUENCE,paired_out,paired_preset,events,48000,24000,37,
            '--paired-filters',1,'--ti2-filters',filters)
        assert scalar_out.read_bytes()==paired_out.read_bytes()
        rejected_pair=work/'invalid-paired.wav'
        for value in ('2','-1','invalid'):
            run(SEQUENCE,rejected_pair,paired_preset,events,48000,24000,256,
                '--paired-filters',value,success=False)
        run(SEQUENCE,rejected_pair,paired_preset,events,48000,24000,256,
            '--paired-filters',0,'--paired-filters',1,success=False)
        assert not rejected_pair.exists()
        recovered_filter=work/'experimental-filter.wav';recovered_native=work/'experimental-filter-native.wav'
        run(SEQUENCE,recovered_filter,midi,events,48000,24000,256,'--ti2-envelopes',resource,'--ti2-filter-envelope',1)
        run(SEQUENCE,recovered_native,native,events,48000,24000,37,'--ti2-filter-envelope',1,'--ti2-envelopes',resource)
        assert recovered_filter.read_bytes()==recovered_native.read_bytes()
        invalid_filter=work/'invalid-filter-mode.wav'
        run(SEQUENCE,invalid_filter,native,events,48000,24000,256,'--ti2-filter-envelope',2,success=False)
        run(SEQUENCE,invalid_filter,native,events,48000,24000,256,'--ti2-filter-envelope',1,success=False)
        assert not invalid_filter.exists()
        filter_bytes=filters.read_bytes()
        run(SEQUENCE,filters,native,events,48000,24000,256,'--ti2-filters',filters,success=False)
        assert filters.read_bytes()==filter_bytes
        run(SEQUENCE,unsupported,native,events,96000,24000,256,'--ti2-filters',filters,success=False)
        assert not unsupported.exists()
        analog_parameters=bytearray(parameters);analog_parameters[51]=6;analog_parameters[36]=64
        analog_message=bytearray([0xf0,0,0x20,0x33,1,0x10,0x10,1,2])+analog_parameters[:256]
        analog_message.append(sum(analog_message[5:])&127);analog_message+=analog_parameters[256:]
        analog_message.append(sum(analog_message[5:])&127);analog_message.append(0xf7)
        analog_source=work/'analog.syx';analog_source.write_bytes(analog_message)
        analog_native=work/'analog.virion';run(PRESET,'convert-virus',analog_source,0,analog_native)
        missing_analog=work/'missing-analog.wav'
        run(SEQUENCE,missing_analog,analog_source,events,48000,24000,256,success=False)
        run(SEQUENCE,missing_analog,analog_source,events,48000,24000,256,'--ti2-filters',filters,success=False)
        assert not missing_analog.exists()
        analog_resource=work/'analog.tables'
        analog_resource.write_text(filters.read_text().replace('VirionFilterTables 1','VirionFilterTables 2')+
            '\nanalogResonance\n'+' '.join(['0']*17)+'\nanalogWarp\n'+' '.join(['0']*18)+
            '\nexponential\n'+' '.join(str(min(8388607,round(2**(i/64-1)*8388608))) for i in range(65))+'\n')
        analog_direct=work/'analog-direct.wav';analog_converted=work/'analog-converted.wav'
        run(SEQUENCE,analog_direct,analog_source,events,48000,24000,256,'--ti2-filters',analog_resource)
        run(SEQUENCE,analog_converted,analog_native,events,48000,24000,37,'--ti2-filters',analog_resource)
        assert analog_direct.read_bytes()==analog_converted.read_bytes()
        parallel_resource=work/'parallel.tables'
        parallel_resource.write_text(analog_resource.read_text().replace('VirionFilterTables 2','VirionFilterTables 3')+
            '\nbalanceCurve\n'+' '.join(str(min(8388607,-8388608+2097152*i)) for i in range(9))+
            '\nparallelProfile\n1048576 2097152 0 2097152 -1048576 0\n')
        run(SEQUENCE,combined,midi,events,48000,24000,256,'--ti2-filters',parallel_resource,'--ti2-envelopes',resource)
        run(SEQUENCE,combined_native,native,events,48000,24000,37,'--ti2-envelopes',resource,'--ti2-filters',parallel_resource)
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
