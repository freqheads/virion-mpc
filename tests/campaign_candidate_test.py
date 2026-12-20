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
import evaluate_campaign_candidate as candidate


class CandidateCampaignTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(); self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name); self.campaign = self.root/'campaign'; self.campaign.mkdir()
        self.renderer = self.root/'renderer'; self.renderer.write_text('frozen native')
        self.resources = {}
        for key in ('arpeggiator','wavetable','classic','envelope','filter'):
            path = self.root/(key+'.resource'); path.write_text(key); self.resources[key] = path
        hashes = {key:candidate.digest(path) for key,path in self.resources.items()}
        self.audio = self.root/'fixture.wav'
        values = np.tile((np.sin(np.arange(4800)*2*np.pi*440/48000)*10000).astype('<i2')[:,None],(1,2))
        with wave.open(str(self.audio),'wb') as output:
            output.setparams((2,2,48000,0,'NONE','not compressed')); output.writeframes(values.tobytes())
        for index in range(201,301):
            directory = self.campaign/f'c{index}'; directory.mkdir()
            (directory/'probe.syx').write_bytes(b'synthetic source')
            (directory/'events.tsv').write_text('0 note_on 69 100\n')
            shutil.copyfile(self.audio,directory/'reference.wav')
            data = {'status':'measured','case':{'id':f'c{index}','family':'filter_cutoff','value':64},
                    'native_binary_sha256':'baseline','reference_binary_sha256':'reference','resource_sha256':hashes,
                    'reference_calibration':{'passed':True,'reference_binary_sha256':'reference','firmware_sha256':'firmware'},
                    'rate':48000,'frames':4800,'block':256,
                    'metrics':{'spectral_magnitude_rmse_db':1,'envelope_rmse':.1,'level_delta_db':1,
                               'candidate':{'clipped_samples':0,'silent':False}}}
            for name,key in [('probe.syx','source_sysex_sha256'),('events.tsv','events_sha256'),('reference.wav','reference_wav_sha256')]:
                data[key] = candidate.digest(directory/name)
            (directory/'result.json').write_text(json.dumps(data))
        for target,value in [('ROOT',self.root),('RESOURCES',self.resources),('downloads_firmware_provenance',lambda path:{'firmware_sha256':'firmware'})]:
            context = patch.object(candidate,target,value); context.start(); self.addCleanup(context.stop)

    def evaluate(self):
        return candidate.evaluate(self.campaign,self.renderer,self.resources['filter'],self.root/'output',progress=False)

    def test_whole_campaign_and_integrity(self):
        def render(command,**kwargs):
            shutil.copyfile(self.audio,command[1])
            return SimpleNamespace(returncode=0,stdout='',stderr='')
        with patch.object(candidate.subprocess,'run',side_effect=render) as process:
            result = self.evaluate()
            self.assertEqual(process.call_count,100)
        self.assertEqual(result['summary']['measured'],100)
        self.assertEqual(result['summary']['spectral_improved'],100)
        self.assertFalse(result['complete_sound_equivalence'])
        (self.campaign/'c299/reference.wav').write_bytes(b'corrupted')
        with patch.object(candidate.subprocess,'run') as process:
            with self.assertRaisesRegex(ValueError,'hash differs'):self.evaluate()
            process.assert_not_called()

    def test_incomplete_campaign_and_all_render_failures(self):
        path = self.campaign/'c300/result.json'; original = path.read_text()
        record = json.loads(original); record['status']='render_failed';path.write_text(json.dumps(record))
        with patch.object(candidate.subprocess,'run') as process:
            with self.assertRaisesRegex(ValueError,'incomplete'):self.evaluate()
            process.assert_not_called()
        path.write_text(original)
        with patch.object(candidate.subprocess,'run',return_value=SimpleNamespace(returncode=2,stdout='',stderr='failed')):
            result = self.evaluate()
        self.assertEqual(result['summary']['failed'],100)
        self.assertIsNone(result['summary']['candidate']['spectral_magnitude_rmse_db'])


if __name__=='__main__':unittest.main()
