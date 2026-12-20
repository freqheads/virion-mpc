import math,subprocess,sys,tempfile,unittest
from pathlib import Path
import numpy as np
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'comparison'))
from calibrate_reference import sine_patch
from bank import decode_single
from osc_filter_ablation import encode,ablate
from compare import read_wav

class SourceCliTest(unittest.TestCase):
    def test_explicit_classic_keyfollow_and_default_pcm(self):
        with tempfile.TemporaryDirectory() as directory:
            base=Path(directory);template=sine_patch();_,raw=decode_single(template);raw=bytearray(raw);raw[21]=64
            source=base/'authored.syx';source.write_bytes(ablate(encode(raw,template)))
            events=base/'events.tsv';events.write_text('0 note_on 84 100\n39000 note_off 84 0\n')
            outputs={}
            for mode in [None,0,1]:
                output=base/f'profile-{mode}.wav';cmd=[str(ROOT/'build/render-sequence'),str(output),str(source),str(events),'48000','40000','256']
                if mode is not None:cmd+=['--ti2-classic-keyfollow',str(mode)]
                subprocess.run(cmd,capture_output=True,check=True);outputs[mode]=output.read_bytes()
                if mode is not None:
                    rate,audio=read_wav(output);samples=audio[8192:32768,0];indices=np.flatnonzero((samples[:-1]<0)&(samples[1:]>=0));self.assertGreater(len(indices),5)
                    crossings=indices-samples[indices]/(samples[indices+1]-samples[indices]);hz=rate*(len(crossings)-1)/(crossings[-1]-crossings[0]);expected=261.6255653 if mode else 1046.5022612
                    self.assertLess(abs(1200*math.log2(hz/expected)),.05)
            self.assertEqual(outputs[None],outputs[0]);self.assertNotEqual(outputs[0],outputs[1])
            explicit_off=base/'high-fine-off.wav'
            subprocess.run([str(ROOT/'build/render-sequence'),str(explicit_off),str(source),str(events),'48000','40000','256','--ti2-high-fine-pitch','0'],capture_output=True,check=True)
            self.assertEqual(explicit_off.read_bytes(),outputs[None])
            missing=base/'high-fine-missing.wav'
            rejected=subprocess.run([str(ROOT/'build/render-sequence'),str(missing),str(source),str(events),'48000','40000','256','--ti2-classic-keyfollow','1','--ti2-high-fine-pitch','1'],capture_output=True)
            self.assertNotEqual(rejected.returncode,0);self.assertFalse(missing.exists())
            for invalid in ['-1','2','nan']:
                output=base/'invalid.wav';result=subprocess.run([str(ROOT/'build/render-sequence'),str(output),str(source),str(events),'48000','40000','--ti2-classic-keyfollow',invalid],capture_output=True)
                self.assertNotEqual(result.returncode,0);self.assertFalse(output.exists())
                result=subprocess.run([str(ROOT/'build/render-sequence'),str(output),str(source),str(events),'48000','40000','--ti2-high-fine-pitch',invalid],capture_output=True)
                self.assertNotEqual(result.returncode,0);self.assertFalse(output.exists())

if __name__=='__main__':unittest.main()
