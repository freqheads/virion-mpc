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
from reference_diagnostics import check_recorded_reference_log, check_reference_log
import verify_bank_parity


class ReferencePipelineTests(unittest.TestCase):
    def test_qualified_logs_require_both_dsp_memory_mappings(self):
        notice = b'MemoryBuffer@213: MMU based DSP memory setup successful\n'
        with tempfile.TemporaryDirectory() as temporary:
            log = Path(temporary) / 'reference.log'
            log.write_bytes(notice * 2)
            qualified = check_reference_log(log, require_mmu=True)
            self.assertEqual(qualified['mmu_mappings'], 2)
            self.assertEqual(check_recorded_reference_log(log, qualified), qualified)
            for contents in (notice, notice + b'MmuHelper: shm_open failed, err 1\n'):
                log.write_bytes(contents)
                with self.assertRaisesRegex(ValueError, 'two DSP memory mappings'):
                    check_recorded_reference_log(log, qualified)

    def test_reference_log_rejects_undefined_opcode_without_error_prefix(self):
        with tempfile.TemporaryDirectory() as temp:
            log = Path(temp) / 'reference.log'
            log.write_bytes(
                b'op_Illegal@687: Undefined opcode 000ac6 at 0bcffe runs as ILLEGAL\n'
                b'RENDERED peak=0.5\n')
            with self.assertRaisesRegex(ValueError, 'Reference emulator reported 1 faults'):
                check_reference_log(log)
            # Do not mistake an unrelated descriptive notice for an opcode fault.
            log.write_bytes(b'Undefined opcode labels disabled; ILLEGAL checks enabled\n')
            self.assertEqual(check_reference_log(log)['emulator_faults'], 0)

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
            args=SimpleNamespace(bank=bank,firmware=firmware,renderer=renderer,output=root/'reference',
                                 count=1,require_mmu=False,expected_readbacks=None)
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
                args.section_gain=1
                result=render_native_bank.render(args)
                self.assertEqual(result['experimental_section_gain_override'],1)
                self.assertEqual(result['patches'][0]['command'][-2:],['--ti2-section-gain','1'])
                args.section_gain=0
                result=render_native_bank.render(args)
                self.assertEqual(result['experimental_section_gain_override'],0)
                self.assertEqual(result['patches'][0]['command'][-2:],['--ti2-section-gain','0'])
                del args.section_gain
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
                args.ti2_wave_library=root/'waves.t2w';args.ti2_wave_library.write_text('synthetic decoded waves')
                args.oscillator_library=root/'oscillators.tables';args.oscillator_library.write_text('synthetic oscillator tables')
                result=render_native_bank.render(args)
                self.assertIn('--ti2-waves',result['patches'][0]['command'])
                self.assertIn('--ti2-oscillators',result['patches'][0]['command'])
                self.assertEqual(result['resource_sha256']['ti2_waves'],render_native_bank.sha256(args.ti2_wave_library))
                self.assertEqual(result['resource_sha256']['oscillator'],render_native_bank.sha256(args.oscillator_library))
                source.write_bytes(source.read_bytes()+b'broken')
                with self.assertRaisesRegex(ValueError,'Source patch hash'):render_native_bank.render(args)
            manifest['calibration']['passed']=False;path.write_text(json.dumps(manifest))
            with self.assertRaisesRegex(ValueError,'calibration'):render_native_bank.render(args)



class BankParityTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.bank = self.root / 'bank'; self.bank.mkdir()
        self.reference = self.root / 'reference.json'
        self.candidate = self.root / 'candidate.json'
        (self.root / 'edm-probe.tsv').write_text('0 note_on 69 100\n')
        self.audio = np.tile((np.sin(np.arange(4800)*2*np.pi*440/48000)*10000).astype('<i2')[:,None], (1,2))
        self.write_audio('ref.wav', self.audio)
        self.write_audio('native.wav', self.audio)
        source = self.bank / 'probe.syx'; source.write_bytes(calibrate_reference.sine_patch())
        self.identity = {'id':'bank01-patch000', 'name':'Sine', 'reference_sysex':source.name,
                         'edit_buffer_sha256':render_native_bank.sha256(source),
                         'wav':'ref.wav', 'wav_sha256':render_native_bank.sha256(self.root/'ref.wav')}
        self.bank_data = {'archive_sha256':'archive', 'patches':[self.identity]}
        (self.bank/'bank-manifest.json').write_text(json.dumps(self.bank_data))
        ref = {'archive_sha256':'archive', 'firmware_sha256':'firmware', 'reference_binary_sha256':'reference',
               'events_sha256':render_native_bank.sha256(self.root/'edm-probe.tsv'), 'rate':48000, 'frames':4800,
               'calibration':{'passed':True, 'firmware_sha256':'firmware', 'reference_binary_sha256':'reference'},
               'patches':[self.identity]}
        self.reference.write_text(json.dumps(ref))
        self.entry = {'id':self.identity['id'], 'source_sysex_sha256':self.identity['edit_buffer_sha256'],
                      'status':'measured', 'wav':'native.wav', 'wav_sha256':render_native_bank.sha256(self.root/'native.wav')}
        self.candidate_data = {'reference_manifest_sha256':render_native_bank.sha256(self.reference),
                               'archive_sha256':'archive', 'events_sha256':ref['events_sha256'],
                               'normalization':'none', 'candidate_offset_frames':0,
                               'native_binary_sha256':'native', 'patches':[self.entry]}

    def write_audio(self, name, audio):
        with wave.open(str(self.root/name), 'wb') as output:
            output.setparams((2,2,48000,0,'NONE','not compressed'))
            output.writeframes(audio.tobytes())

    def audit(self):
        self.candidate.write_text(json.dumps(self.candidate_data))
        return verify_bank_parity.audit(self.reference,self.candidate,self.bank)

    def test_equal_fixture_and_single_lsb_failure(self):
        same = self.audit()
        self.assertTrue(same['fixture_pcm_equality_passed'])
        self.assertFalse(same['complete_sound_equivalence'])
        changed = self.audio.copy(); changed[143,1] += 1
        self.write_audio('native.wav',changed)
        self.entry['wav_sha256'] = render_native_bank.sha256(self.root/'native.wav')
        report = self.audit()
        self.assertFalse(report['fixture_pcm_equality_passed'])
        self.assertEqual(report['summary']['different'],1)
        pcm = report['patches'][0]['pcm']
        self.assertEqual(pcm['different_samples'],1)
        self.assertEqual((pcm['first_difference_frame'],pcm['first_difference_channel']),(143,1))
        self.assertEqual(pcm['maximum_absolute_error'],1/32768)

    def test_hash_tampering_and_incomplete_or_duplicate_bank_rejected(self):
        self.write_audio('native.wav',self.audio*0)
        with self.assertRaisesRegex(ValueError,'Audio hash'):self.audit()
        self.write_audio('native.wav',self.audio)
        self.bank_data['patches'].append({**self.identity,'id':'bank01-patch001'})
        (self.bank/'bank-manifest.json').write_text(json.dumps(self.bank_data))
        with self.assertRaisesRegex(ValueError,'entire bank'):self.audit()
        self.bank_data['patches'][1] = self.identity
        (self.bank/'bank-manifest.json').write_text(json.dumps(self.bank_data))
        with self.assertRaisesRegex(ValueError,'duplicate'):self.audit()

    def test_silent_or_clipped_equality_is_inconclusive(self):
        for values in (self.audio*0, np.full_like(self.audio,32767)):
            self.write_audio('ref.wav',values);self.write_audio('native.wav',values)
            ref = json.loads(self.reference.read_text())
            ref['patches'][0]['wav_sha256'] = render_native_bank.sha256(self.root/'ref.wav')
            self.reference.write_text(json.dumps(ref))
            self.candidate_data['reference_manifest_sha256'] = render_native_bank.sha256(self.reference)
            self.entry['wav_sha256'] = render_native_bank.sha256(self.root/'native.wav')
            report = self.audit()
            self.assertFalse(report['fixture_pcm_equality_passed'])
            self.assertEqual(report['summary']['inconclusive_silence_or_clipping'],1)

    def test_fitted_comparison_is_rejected(self):
        self.candidate_data['candidate_offset_frames'] = 1
        with self.assertRaisesRegex(ValueError,'no normalization or time fitting'):self.audit()


if __name__=='__main__':unittest.main()
