"""Functional measurements must separate phase offset from pitch and level."""
from pathlib import Path
import sys
import unittest

import numpy as np

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'comparison'))
from ti2_source_functional import compare_sources


class FunctionalSourceTests(unittest.TestCase):
    def signal(self,frequency=440.37,phase=0,level=0.25):
        mono=level*np.sin(2*np.pi*frequency*np.arange(96000)/48000+phase)
        return np.column_stack((mono,mono))

    def measure(self,a,b):
        return compare_sources(a,b,48000,start_frame=0,stop_frame=96000)

    def test_constant_phase_does_not_look_like_pitch_or_level_error(self):
        row=self.measure(self.signal(),self.signal(phase=2.1))
        self.assertFalse(row['raw_sample_equality'])
        self.assertAlmostEqual(row['dominant_component_delta_cents'],0,delta=0.0001)
        self.assertAlmostEqual(row['level_delta_db'],0,delta=0.001)

    def test_pitch_and_level_changes_remain_visible_without_normalization(self):
        row=self.measure(self.signal(),self.signal(frequency=441.37,level=0.125))
        self.assertAlmostEqual(row['dominant_component_delta_cents'],1200*np.log2(441.37/440.37),delta=0.0002)
        self.assertAlmostEqual(row['level_delta_db'],-6.020599913,delta=0.001)
        self.assertIn('no numerical pass/fail',row['functional_acceptance'])

    def test_silence_and_declared_region_are_preserved(self):
        silent=np.zeros((96000,2))
        row=self.measure(silent,silent)
        self.assertTrue(row['native']['silent'])
        self.assertIsNone(row['dominant_component_delta_cents'])
        self.assertTrue(row['raw_sample_equality'])
        audio=self.signal()
        candidate=audio.copy();candidate[:16000]=0
        row=compare_sources(audio,candidate,48000,start_frame=16000,stop_frame=96000)
        self.assertEqual(row['reference'],row['native'])
        self.assertFalse(row['raw_sample_equality'])
        self.assertEqual(row['raw_sample_equality_scope'],'entire supplied audio')
        self.assertTrue(row['region_sample_equality'])
        self.assertEqual(row['region_sample_equality_range'],[16000,96000])
        # An actual change inside the requested region must remain visible.
        candidate[20000,0]+=0.001
        changed=compare_sources(audio,candidate,48000,start_frame=16000,stop_frame=96000)
        self.assertFalse(changed['region_sample_equality'])


if __name__=='__main__':
    unittest.main()
