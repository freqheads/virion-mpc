import json
from pathlib import Path
import shutil
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch
import wave

import numpy as np

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'comparison'))
import calibrate_reference
import render_native_bank
import render_bank
from reference_diagnostics import check_reference_log


class ReferencePipelineTests(unittest.TestCase):
    def test_reference_log_rejects_faults_even_on_successful_process(self):
        with tempfile.TemporaryDirectory() as temp:
            root=Path(temp);log=root/'reference.log'
            log.write_bytes(b'initialization notice\nRENDERED peak=0.5\n')
            self.assertEqual(check_reference_log(log),{'sha256':render_native_bank.sha256(log),'emulator_faults':0})
            log.write_bytes(b'get@182: DSP 56300 ERROR: Memory Read: 8f02fd\nRENDERED peak=0.5\n')
            with self.assertRaisesRegex(ValueError,'Reference emulator reported 1 faults'):
                check_reference_log(log)
            renderer=root/'renderer';renderer.write_text('fixture')
            firmware=root/'firmware';firmware.write_text('fixture')
            def faulty_success(command,**kwargs):
                kwargs['stdout'].write('get@182: DSP 56300 ERROR: Memory Read: 8f02fd\n')
                return SimpleNamespace(returncode=0)
            with patch.object(calibrate_reference.subprocess,'run',side_effect=faulty_success),patch.object(calibrate_reference,'read_wav') as read_audio:
                with self.assertRaisesRegex(ValueError,'Reference emulator reported'):
                    calibrate_reference.calibrate(renderer,firmware,root/'calibration')
                read_audio.assert_not_called()
                self.assertFalse((root/'calibration/calibration.json').exists())
            bank=root/'bank';bank.mkdir()
            (bank/'bank-manifest.json').write_text(json.dumps({'archive_sha256':'fixture','patches':[
                {'id':'bank01-patch000','name':'Fixture','bank':1,'reference_sysex':'fixture.syx','unsupported_engine_features':[]}]}))
            args=SimpleNamespace(bank=bank,firmware=firmware,renderer=renderer,output=root/'reference',count=1)
            with patch.object(render_bank.argparse.ArgumentParser,'parse_args',return_value=args),patch.object(render_bank,'calibrate',return_value={'passed':True}),patch.object(render_bank.subprocess,'run',side_effect=faulty_success),patch.object(render_bank,'read_wav') as read_audio:
                with self.assertRaisesRegex(ValueError,'Reference emulator reported'):
                    render_bank.main()
                read_audio.assert_not_called()
                self.assertFalse((args.output/'reference-manifest.json').exists())

    def test_rate_probe_detects_clock_mismatch(self):
        for rate in (44100,48000):
            sine=np.sin(2*np.pi*440*np.arange(rate)/rate)
            self.assertAlmostEqual(calibrate_reference.frequency(sine,rate),440,places=3)
        wrong=np.sin(2*np.pi*(440*48000/44100)*np.arange(48000)/48000)
        measured=calibrate_reference.frequency(wrong,48000)
        self.assertGreater(abs(1200*np.log2(measured/440)),100)
        with self.assertRaises(ValueError):calibrate_reference.frequency(np.zeros(48000),48000)

    def test_paired_sources_hashes_and_calibration_are_required(self):
        with tempfile.TemporaryDirectory() as temp:
            root=Path(temp);bank=root/'bank';bank.mkdir();reference=root/'ref';reference.mkdir()
            source=bank/'bank01-patch000.syx';source.write_bytes(calibrate_reference.sine_patch())
            renderer=root/'renderer';renderer.write_text('test fixture renderer')
            events=reference/'edm-probe.tsv';events.write_text('0 note_on 69 100\n')
            original=reference/'ref.wav'
            with wave.open(str(original),'wb') as output:
                output.setnchannels(2);output.setsampwidth(2);output.setframerate(48000)
                output.writeframes(np.tile((np.sin(np.arange(4800)*2*np.pi*440/48000)*10000).astype('<i2')[:,None],(1,2)).tobytes())
            identity={'id':'bank01-patch000','name':'Rate Probe','reference_sysex':source.name,
                      'edit_buffer_sha256':render_native_bank.sha256(source),'wav':original.name,
                      'wav_sha256':render_native_bank.sha256(original)}
            (bank/'bank-manifest.json').write_text(json.dumps({'archive_sha256':'archive','patches':[identity]}))
            manifest={'archive_sha256':'archive','firmware_sha256':'firmware','reference_binary_sha256':'reference',
                      'events_sha256':render_native_bank.sha256(events),'rate':48000,'frames':4800,'block':256,
                      'calibration':{'passed':True,'firmware_sha256':'firmware','reference_binary_sha256':'reference'},
                      'patches':[identity]}
            path=reference/'reference-manifest.json';path.write_text(json.dumps(manifest))
            args=SimpleNamespace(reference=path,bank=bank,renderer=renderer,output=root/'out',
                                 arp_library=None,wavetable_library=None,classic_library=None,envelope_library=None,filter_library=None,offset_frames=0)
            def copy_audio(command,**kwargs):
                shutil.copyfile(original,command[1])
                return SimpleNamespace(returncode=0,stdout='',stderr='Import: test approximation warning\n')
            with patch.object(render_native_bank.subprocess,'run',side_effect=copy_audio):
                result=render_native_bank.render(args)
                entry=result['patches'][0]
                self.assertEqual(entry['metrics']['residual_rms_dbfs'],-240)
                self.assertEqual(entry['native_playback'],'pending_validation')
                self.assertIn('test approximation warning',entry['import_warnings'][0])
                args.envelope_library=root/'envelope.tables';args.envelope_library.write_text('synthetic resource')
                result=render_native_bank.render(args)
                self.assertEqual(result['resource_sha256']['envelope'],render_native_bank.sha256(args.envelope_library))
                self.assertEqual(result['patches'][0]['command'][-2:],['--ti2-envelopes',str(args.envelope_library.resolve())])
                args.filter_library=root/'filter.tables';args.filter_library.write_text('synthetic filter resource')
                result=render_native_bank.render(args)
                self.assertEqual(result['resource_sha256']['filter'],render_native_bank.sha256(args.filter_library))
                self.assertIn('--ti2-filters',result['patches'][0]['command'])
                calibration_log=reference/'calibration/sine-44100.log';calibration_log.parent.mkdir()
                calibration_log.write_text('clean calibration\n')
                manifest['calibration']['checks']=[{'rate':44100,'reference_log':check_reference_log(calibration_log)}]
                render_log=reference/'bank01-patch000.log';render_log.write_text('RENDERED peak=0.5\n')
                identity['reference_log']=check_reference_log(render_log)
                path.write_text(json.dumps(manifest));render_native_bank.render(args)
                render_log.write_text('get@182: DSP 56300 ERROR: Memory Read: 8f02fd\n')
                with self.assertRaisesRegex(ValueError,'Reference emulator reported'):render_native_bank.render(args)
                render_log.write_text('changed but not a fault\n')
                with self.assertRaisesRegex(ValueError,'log hash/status differs'):render_native_bank.render(args)
                render_log.write_text('RENDERED peak=0.5\n');calibration_log.write_text('changed calibration\n')
                with self.assertRaisesRegex(ValueError,'log hash/status differs'):render_native_bank.render(args)
                calibration_log.write_text('clean calibration\n')
                source.write_bytes(source.read_bytes()+b'broken')
                with self.assertRaisesRegex(ValueError,'Source patch hash'):render_native_bank.render(args)
            manifest['calibration']['passed']=False;path.write_text(json.dumps(manifest))
            with self.assertRaisesRegex(ValueError,'calibration'):render_native_bank.render(args)


if __name__=='__main__':unittest.main()
