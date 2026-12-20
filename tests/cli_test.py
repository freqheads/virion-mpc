"""Exercise the actual patch and rendering tools with an original synthetic dump."""
import pathlib
import struct
import subprocess
import tempfile
import wave

ROOT = pathlib.Path(__file__).resolve().parents[1]
PRESET = ROOT / "build/preset-tool"
RENDER = ROOT / "build/render-demo"
SEQUENCE = ROOT / "build/render-sequence"


def run(*args, success=True):
    result = subprocess.run([str(arg) for arg in args], capture_output=True, text=True)
    assert (result.returncode == 0) == success, result.stdout + result.stderr
    return result


def main():
    with tempfile.TemporaryDirectory(prefix="virion-cli-") as folder:
        work = pathlib.Path(folder)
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
        run(PRESET, "validate", native)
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
        damaged = bytearray(message)
        damaged[265] ^= 1
        syx.write_bytes(damaged)
        run(PRESET, "list-virus", syx, success=False)
    print("PASS: SysEx/MIDI CLI, lossless extraction, conversion/render equivalence, output guards")


if __name__ == "__main__":
    main()
