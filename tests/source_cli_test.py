import math,subprocess,sys,tempfile,unittest
from pathlib import Path
import numpy as np
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'comparison'))
from calibrate_reference import sine_patch
from bank import decode_single
from osc_filter_ablation import encode,ablate
from compare import read_wav
from cli_test import write_synthetic_envelope_tables, write_synthetic_oscillator_tables

class SourceCliTest(unittest.TestCase):
    def test_classic_cycle_shapes_validation(self):
        with tempfile.TemporaryDirectory() as directory:
            base=Path(directory);events=base/'events.tsv';events.write_text('0 note_on 57 100\n')
            command=[str(ROOT/'build/render-sequence'),str(base/'default.wav'),'init',str(events),'48000','512','37']
            subprocess.run(command,capture_output=True,check=True)
            expected=Path(command[1]).read_bytes();command[1]=str(base/'off.wav')
            subprocess.run(command+['--ti2-classic-cycle-shapes','0'],capture_output=True,check=True)
            self.assertEqual(Path(command[1]).read_bytes(),expected)
            invalid=[['--ti2-classic-cycle-shapes','1'],['--ti2-classic-cycle-shapes'],
                ['--ti2-classic-cycle-shapes','0','--ti2-classic-cycle-shapes','1']]
            invalid += [['--ti2-classic-cycle-shapes',value]for value in ('-1','2','nan','','1x')]
            for flags in invalid:
                command[1]=str(base/'rejected.wav')
                result=subprocess.run(command+flags,capture_output=True)
                self.assertNotEqual(result.returncode,0);self.assertFalse(Path(command[1]).exists())

    def test_classic_cycle_profile_validation(self):
        with tempfile.TemporaryDirectory() as directory:
            base=Path(directory);events=base/'events.tsv';events.write_text('0 note_on 57 100\n')
            command=[str(ROOT/'build/render-sequence'),str(base/'default.wav'),'init',str(events),'48000','512','37']
            subprocess.run(command,capture_output=True,check=True)
            expected=Path(command[1]).read_bytes();command[1]=str(base/'off.wav')
            subprocess.run(command+['--ti2-classic-cycle-pitch','0'],capture_output=True,check=True)
            self.assertEqual(Path(command[1]).read_bytes(),expected)
            invalid=[['--ti2-classic-cycle-pitch','1'],['--ti2-classic-cycle-pitch'],
                ['--ti2-classic-cycle-pitch','0','--ti2-classic-cycle-pitch','1'],
                ['--ti2-classic-keyfollow','1','--ti2-classic-cycle-pitch','1']]
            invalid += [['--ti2-classic-cycle-pitch',value]for value in ('-1','2','nan','','1x')]
            for flags in invalid:
                command[1]=str(base/'rejected.wav')
                result=subprocess.run(command+flags,capture_output=True)
                self.assertNotEqual(result.returncode,0);self.assertFalse(Path(command[1]).exists())

    def test_static_fine_base_validation(self):
        with tempfile.TemporaryDirectory() as directory:
            base=Path(directory);events=base/'events.tsv';events.write_text('0 note_on 57 100\n')
            command=[str(ROOT/'build/render-sequence'),str(base/'default.wav'),'init',str(events),'48000','512','37']
            subprocess.run(command,capture_output=True,check=True)
            expected=(base/'default.wav').read_bytes();command[1]=str(base/'off.wav')
            subprocess.run(command+['--ti2-fine-base','0'],capture_output=True,check=True)
            self.assertEqual((base/'off.wav').read_bytes(),expected)
            for value in ['1','-1','2','nan']:
                command[1]=str(base/(value+'.wav'))
                result=subprocess.run(command+['--ti2-fine-base',value],capture_output=True)
                self.assertNotEqual(result.returncode,0)
                self.assertFalse(Path(command[1]).exists())

    def test_classic_pitch_profile_validation(self):
        with tempfile.TemporaryDirectory() as directory:
            base=Path(directory);events=base/'events.tsv';events.write_text('0 note_on 57 100\n')
            command=[str(ROOT/'build/render-sequence'),'', 'init',str(events),'48000','512','37']
            command[1]=str(base/'default.wav');subprocess.run(command,capture_output=True,check=True)
            expected=Path(command[1]).read_bytes();command[1]=str(base/'off.wav')
            subprocess.run(command+['--ti2-classic-pitch','0'],capture_output=True,check=True)
            self.assertEqual(Path(command[1]).read_bytes(),expected)
            invalid=[['--ti2-classic-pitch','1'],['--ti2-classic-keyfollow','1','--ti2-classic-pitch','1'],['--ti2-classic-pitch'],['--ti2-classic-pitch','0','--ti2-classic-pitch','1']]
            invalid += [['--ti2-classic-pitch',value] for value in ['-1','2','nan','','1x']]
            for flags in invalid:
                command[1]=str(base/'rejected.wav')
                result=subprocess.run(command+flags,capture_output=True)
                self.assertNotEqual(result.returncode,0);self.assertFalse(Path(command[1]).exists())

    def test_resident_wave_profile_validation(self):
        with tempfile.TemporaryDirectory() as directory:
            base=Path(directory);events=base/'events.tsv';events.write_text('0 note_on 57 100\n')
            command=[str(ROOT/'build/render-sequence'),'', 'init',str(events),'48000','512','37']
            # Authored wave fixtures contain no extracted/private data.
            resources={}
            for identity in [0,1]:
                resource=base/f'wave-{identity}.t2w'
                resource.write_text('VirionTI2Waves 2 1\nindexSharpness '+' '.join(['32768']*33)+f'\nwave {identity} 1 0 0 1 5\n8388607 2 2 0\n-4194304 0 4194304 0 -4194304\n')
                resources[identity]=resource
            output=base/'default.wav';command[1]=str(output)
            subprocess.run(command,capture_output=True,check=True);default=output.read_bytes()
            for mode in [0,1]:
                output=base/f'valid-{mode}.wav';command[1]=str(output)
                subprocess.run(command+['--ti2-waves',str(resources[0]),'--ti2-resident-wave',str(mode)],capture_output=True,check=True)
                self.assertEqual(output.read_bytes(),default)
            for flags in [['--ti2-resident-wave','1'],['--ti2-waves',str(resources[1]),'--ti2-resident-wave','1'],['--ti2-resident-wave'],['--ti2-resident-wave','0','--ti2-resident-wave','1']]+[['--ti2-resident-wave',value] for value in ['-1','2','nan','','1x']]:
                output=base/'rejected.wav';command[1]=str(output)
                result=subprocess.run(command+flags,capture_output=True)
                self.assertNotEqual(result.returncode,0);self.assertFalse(output.exists())

    def test_explicit_classic_keyfollow_and_default_pcm(self):
        with tempfile.TemporaryDirectory() as directory:
            base=Path(directory);template=sine_patch();_,raw=decode_single(template);raw=bytearray(raw);raw[21]=64
            source=base/'authored.syx';source.write_bytes(ablate(encode(raw,template)))
            events=base/'events.tsv';events.write_text('0 note_on 84 100\n39000 note_off 84 0\n')
            envelopes = base / 'envelopes.tables'
            write_synthetic_envelope_tables(envelopes)
            oscillators = base / 'oscillators.tables'
            write_synthetic_oscillator_tables(oscillators)
            geometry = [str(source), str(events), '48000', '40000', '256',
                        '--ti2-envelopes', str(envelopes), '--ti2-oscillators', str(oscillators)]
            outputs={}
            for mode in [None,0,1]:
                output = base / f'profile-{mode}.wav'
                cmd = [str(ROOT / 'build/render-sequence'), str(output), *geometry]
                if mode is not None:cmd+=['--ti2-classic-keyfollow',str(mode)]
                subprocess.run(cmd,capture_output=True,check=True);outputs[mode]=output.read_bytes()
                if mode is not None:
                    rate,audio=read_wav(output);samples=audio[8192:32768,0];indices=np.flatnonzero((samples[:-1]<0)&(samples[1:]>=0));self.assertGreater(len(indices),5)
                    crossings=indices-samples[indices]/(samples[indices+1]-samples[indices]);hz=rate*(len(crossings)-1)/(crossings[-1]-crossings[0]);expected=261.6255653 if mode else 1046.5022612
                    self.assertLess(abs(1200*math.log2(hz/expected)),.05)
            # The authored uncoupled Classic case uses the recovered keyfollow
            # law by default after de65f038. Explicit off remains distinct.
            self.assertEqual(outputs[None],outputs[1]);self.assertNotEqual(outputs[0],outputs[1])
            explicit_off=base/'high-fine-off.wav'
            subprocess.run([str(ROOT/'build/render-sequence'),str(explicit_off),*geometry,'--ti2-high-fine-pitch','0'],capture_output=True,check=True)
            self.assertEqual(explicit_off.read_bytes(),outputs[None])
            missing=base/'high-fine-missing.wav'
            rejected=subprocess.run([str(ROOT/'build/render-sequence'),str(missing),*geometry,'--ti2-classic-keyfollow','1','--ti2-high-fine-pitch','1'],capture_output=True)
            self.assertNotEqual(rejected.returncode,0);self.assertFalse(missing.exists())
            for invalid in ['-1','2','nan']:
                output = base / 'invalid.wav'
                result = subprocess.run([str(ROOT / 'build/render-sequence'), str(output), *geometry,
                                         '--ti2-classic-keyfollow', invalid], capture_output=True)
                self.assertNotEqual(result.returncode,0);self.assertFalse(output.exists())
                result = subprocess.run([str(ROOT / 'build/render-sequence'), str(output), *geometry,
                                         '--ti2-high-fine-pitch', invalid], capture_output=True)
                self.assertNotEqual(result.returncode,0);self.assertFalse(output.exists())

if __name__=='__main__':unittest.main()
