"""Functional-policy tests: a constant offset is distinct from a timing change."""
from pathlib import Path
import sys
import unittest
import numpy as np
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'comparison'))
from ti2_phase_consistency import analyze,analyze_startup
from edm_phase_timing import recipe


class PhasePolicyTest(unittest.TestCase):
    def test_same_carrier_all_notes_and_channels_without_aligning_output(self):
        rate=48000
        times=np.arange(49152)/rate
        reference=np.column_stack([.2*np.cos(2*np.pi*1000*times),.2*np.cos(2*np.pi*1500*times)])
        native=np.column_stack([.2*np.cos(2*np.pi*1000*times+.7),.2*np.cos(2*np.pi*1500*times-1.1)])
        original_reference=reference.tobytes();original_native=native.tobytes()
        regions=[(0,16384),(16384,32768),(32768,49152)]
        report=analyze(reference,native,rate,regions,window_frames=4096,hop_frames=512)
        for channel in report['channels']:
            carrier=channel['carrier_selection']['frequency_hz']
            self.assertEqual(len(channel['notes']),3)
            for note in channel['notes']:
                self.assertEqual(note['reference']['phase_evolution']['carrier_hz'],carrier)
                self.assertEqual(note['native']['phase_evolution']['carrier_hz'],carrier)
                self.assertNotEqual(note['reference']['phase_evolution']['rows'][0]['phase_radians'],
                                    note['native']['phase_evolution']['rows'][0]['phase_radians'])
                a=note['reference']['conditional_rate_summary_hz']['median']
                b=note['native']['conditional_rate_summary_hz']['median']
                self.assertLess(abs(a-b),.001)  # Authored pure-tone numerical accuracy, not TI2 fidelity tolerance.
        self.assertEqual(reference.tobytes(),original_reference)
        self.assertEqual(native.tobytes(),original_native)

    def test_silence_and_changed_partial_do_not_become_fitted_matches(self):
        rate=48000;times=np.arange(49152)/rate
        reference=np.column_stack([.2*np.cos(2*np.pi*1000*times)]*2)
        native=reference.copy()
        native[16384:32768]=np.column_stack([.2*np.cos(2*np.pi*2000*times[16384:32768])]*2)
        regions=[(0,16384),(16384,32768),(32768,49152)]
        report=analyze(reference,native,rate,regions,window_frames=4096)
        for channel in report['channels']:
            middle=channel['notes'][1]['native']
            self.assertLess(middle['phase_evolution']['carrier_hz'],1100)
            self.assertGreater(middle['dominant_component']['frequency_hz'],1900)
            self.assertFalse(channel['component_support_established'])
        silent=analyze(np.zeros_like(reference),native,rate,regions)
        self.assertTrue(all(c['carrier_selection']['frequency_hz'] is None and not c['notes'] for c in silent['channels']))

    def test_history_pitch_contrast_keeps_the_primary_target_note_carrier(self):
        rate=48000;times=np.arange(49152)/rate
        primary=np.column_stack([.2*np.cos(2*np.pi*1000*times)]*2)
        contrast=primary.copy()
        contrast[:16384]=np.column_stack([.2*np.cos(2*np.pi*500*times[:16384])]*2)
        contrast[16384:]=np.column_stack([.2*np.cos(2*np.pi*1005*times[16384:])]*2)
        regions=[(0,16384),(16384,32768),(32768,49152)]
        a=analyze(primary,primary,rate,regions,window_frames=4096)
        carriers=[channel['carrier_hz']for channel in a['channels']]
        b=analyze(contrast,contrast,rate,regions,window_frames=4096,carrier_hz_by_channel=carriers)
        for channel in b['channels']:
            self.assertEqual(channel['anchor_note_ordinal'],1)
            self.assertEqual(channel['carrier_hz'],carriers[channel['channel']])
            self.assertGreater(channel['carrier_selection']['frequency_hz'],1004)
            self.assertGreater(channel['notes'][0]['reference']['phase_evolution']['carrier_hz'],900)
            self.assertLess(channel['notes'][0]['reference']['dominant_component']['frequency_hz'],600)

    def test_startup_keeps_event_coordinates_energy_and_primary_carriers(self):
        settings=recipe(pattern='shift17')
        reference=np.zeros((settings['frames'],2));native=np.zeros_like(reference)
        for on,kind,*_ in settings['events']:
            if kind!='note_on':continue
            tone=.2*np.cos(2*np.pi*1000*np.arange(8192)/48000)
            reference[on+64:on+8192]=tone[64:,None]
            native[on+128:on+8192]=tone[128:,None]
        ref_bytes=reference.tobytes();native_bytes=native.tobytes()
        report=analyze_startup(reference,native,48000,settings,carrier_hz_by_channel=[1000,None])
        self.assertIsNone(report['latency_estimate'])
        for channel in report['channels']:
            for ordinal,note in enumerate(channel['notes']):
                self.assertEqual(note['scheduled_on_frame'],settings['events'][ordinal*2][0])
                self.assertEqual(len(note['reference']['energy_bins']),128)
                self.assertEqual(note['reference']['energy_bins'][0]['rms'],0)
                self.assertGreater(note['reference']['energy_bins'][1]['rms'],0)
                self.assertEqual(note['native']['energy_bins'][1]['rms'],0)
                self.assertGreater(note['native']['energy_bins'][2]['rms'],0)
                for engine in ('reference','native'):
                    projection=note[engine]['phase_evolution']
                    if channel['channel']==1:self.assertIsNone(projection)
                    else:
                        self.assertEqual(projection['carrier_hz'],1000)
                        self.assertEqual(projection['region'],note['region'])
                        self.assertEqual(len(projection['rows']),49)
        self.assertEqual(reference.tobytes(),ref_bytes)
        self.assertEqual(native.tobytes(),native_bytes)

    def test_startup_retains_silence_and_rejects_truncated_audio(self):
        settings=recipe();silent=np.zeros((settings['frames'],2))
        report=analyze_startup(silent,silent,48000,settings,carrier_hz_by_channel=[None,None])
        for channel in report['channels']:
            self.assertEqual(len(channel['notes']),3)
            for note in channel['notes']:
                self.assertTrue(all(row['rms']==0 for row in note['reference']['energy_bins']))
                self.assertIsNone(note['native']['phase_evolution'])
        with self.assertRaises(ValueError):
            analyze_startup(silent[:-1],silent[:-1],48000,settings,carrier_hz_by_channel=[None,None])


if __name__=='__main__':
    unittest.main()
