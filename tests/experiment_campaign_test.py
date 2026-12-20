import json
from pathlib import Path
import struct
import tempfile
import sys
import unittest

import numpy as np

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'comparison'))
sys.path.insert(0,str(ROOT/'research'))
import experiment_campaign
import experiment_campaign_v2
import map_parameter_handlers
from calibrate_reference import sine_patch
from bank import decode_single


class CampaignTests(unittest.TestCase):
    def test_distinct_cases_and_valid_patches(self):
        cases=experiment_campaign.cases()
        self.assertEqual(len(cases),100);self.assertEqual(len({c['id'] for c in cases}),100)
        self.assertEqual(len({c['family'] for c in cases}),20)
        _,source=decode_single(sine_patch())
        for case in cases:
            parameters=bytearray(source)
            for key,value in case['mutations'].items():parameters[int(key)]=value
            self.assertEqual(decode_single(experiment_campaign.encode(parameters))[1],bytes(parameters))

    def test_stereo_onset_diagnostic_counts_windows_once(self):
        audio=np.zeros((144000,2));audio[24000:96000,:]=.1
        result=experiment_campaign.inspect_audio(audio,48000)
        self.assertEqual(result['first_10percent_peak_rms_window_frame'],24000)

    def test_descriptor_target_does_not_skip_first_instruction(self):
        _,parameters=decode_single(sine_patch());base=0x47b51
        snapshot=bytearray((base+1024)*4)
        for index,value in enumerate(parameters):
            struct.pack_into('<II',snapshot,(base+2*index)*4,value<<16,0x519b0)
        struct.pack_into('<I',snapshot,(base+2*17+1)*4,0x4fc50)
        result=map_parameter_handlers.describe(snapshot,sine_patch())
        self.assertEqual(result['matching_input_values'],512)
        self.assertEqual(result['entries'][17]['entry_candidate'],0x4fc50)
        with self.assertRaises(ValueError):map_parameter_handlers.describe(snapshot[:100],sine_patch())
        struct.pack_into('<I',snapshot,base*4,0x1000000)
        with self.assertRaises(ValueError):map_parameter_handlers.describe(snapshot,sine_patch())


class CurrentKernelCampaignTests(unittest.TestCase):
    def test_worker_identity_bounds(self):
        self.assertEqual(experiment_campaign_v2.case_index('c201'), 0)
        self.assertEqual(experiment_campaign_v2.case_index('c300'), 99)
        for identity in ['c200', 'c301', 'e201', 'c0201', 'cabc', '', 'c-01']:
            with self.assertRaises(ValueError):
                experiment_campaign_v2.case_index(identity)

    def test_local_tools_and_calibration_preferred(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            reference = root / 'build/reference/ti2-reference'
            calibration = root / 'build/volume-calibration/volume-curve.json'
            reference.parent.mkdir(parents=True); reference.touch()
            calibration.parent.mkdir(parents=True); calibration.touch()
            self.assertEqual(experiment_campaign_v2.reference_configuration(root, {}), (reference, calibration))

    def test_linked_checkout_and_explicit_overrides(self):
        with tempfile.TemporaryDirectory() as directory:
            base = Path(directory); root = base / 'linked'; origin = base / 'origin'
            (root / 'private').mkdir(parents=True)
            (origin / 'private/gearmulator').mkdir(parents=True)
            (root / 'private/gearmulator').symlink_to(origin / 'private/gearmulator')
            expected = (origin.resolve() / 'build/reference/ti2-reference', origin.resolve() / 'build/volume-calibration/volume-curve.json')
            self.assertEqual(experiment_campaign_v2.reference_configuration(root, {}), expected)
            override = base / 'configured'
            env = {'VIRION_REFERENCE_ROOT': str(override)}
            self.assertEqual(experiment_campaign_v2.reference_configuration(root, env),
                (override / 'build/reference/ti2-reference', override / 'build/volume-calibration/volume-curve.json'))
            env.update(VIRION_REFERENCE_RENDERER=str(base / 'renderer'), VIRION_REFERENCE_CALIBRATION=str(base / 'calibration.json'))
            self.assertEqual(experiment_campaign_v2.reference_configuration(root, env), (base / 'renderer', base / 'calibration.json'))


if __name__=='__main__':unittest.main()
