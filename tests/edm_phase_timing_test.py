"""Protect matched off-grid source histories without changing the TI2 protocol."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'comparison'))
import edm_source_isolation as source
import edm_phase_timing as timing
from edm_source_probe import note_schedule_scripts
import edm_source_isolation_test as fixtures


class PhaseTimingTest(unittest.TestCase):
    def setUp(self):
        self.template=fixtures.EDMSourceIsolationTest().template()

    def scripts(self,slot,settings):
        return note_schedule_scripts(self.template,slot,settings['note'],None,
            settings['events'],settings['frames'],settings['regions'][0])

    def test_default_device_entrypoint_keeps_archived_scripts(self):
        for slot in (1,2):
            actual=note_schedule_scripts(self.template,slot,69,None,None,source.FRAMES,source.STEADY)
            self.assertEqual(actual,(source.events(self.template,slot,69),source.native_events(69)))

    def test_three_note_histories_preserve_all_source_setters_and_match_both_engines(self):
        for slot in (1,2):
            baseline=source.events(self.template,slot).splitlines()
            setters=[line for line in baseline if ' note_' not in line]
            self.assertEqual(sum(' parameter ' in line for line in setters),169)
            for pattern in timing.PATTERNS:
                with self.subTest(source=slot,pattern=pattern):
                    settings=timing.recipe(pattern=pattern)
                    reference,native=self.scripts(slot,settings)
                    self.assertEqual([line for line in reference.splitlines() if ' note_' not in line],setters)
                    ref_notes=[line for line in reference.splitlines() if ' note_' in line]
                    self.assertEqual(ref_notes,[line for line in native.splitlines() if ' note_' in line])
                    self.assertEqual(len(ref_notes),6)
                    self.assertTrue(all(a<b<=settings['frames'] for a,b in settings['regions']))
                    self.assertFalse(any(' parameter 129 ' in line for line in reference.splitlines()))

    def test_causal_variants_change_only_the_declared_note_history(self):
        base=timing.recipe()
        for pattern,shift in [('shift17',17),('shift63',63)]:
            shifted=timing.recipe(pattern=pattern)
            self.assertEqual([tuple([row[0]+shift,*row[1:]]) for row in base['events']],shifted['events'])
            self.assertEqual([(a+shift,b+shift)for a,b in base['regions']],shifted['regions'])
        gate=timing.recipe(pattern='first_gate_plus1')
        changed=[i for i,(a,b)in enumerate(zip(base['events'],gate['events']))if a!=b]
        self.assertEqual(changed,[1]);self.assertEqual(gate['events'][1][0],base['events'][1][0]+1)
        for pattern,key in [('first_note57',57),('first_note81',81)]:
            alternate=timing.recipe(pattern=pattern)
            self.assertEqual([row[2]for row in alternate['events']],[key,key,69,69,69,69])
            self.assertEqual([row[0]for row in alternate['events']],[row[0]for row in base['events']])

    def test_first_gap_variants_keep_first_note_gate_and_later_gaps(self):
        base=timing.recipe()
        for pattern,delta in [('first_gap_plus1',1),('first_gap_plus64',64)]:
            with self.subTest(pattern=pattern):
                gap=timing.recipe(pattern=pattern)
                self.assertEqual(gap['events'][:2],base['events'][:2])
                self.assertEqual(gap['regions'][0],base['regions'][0])
                self.assertEqual(gap['events'][2:],
                    [(frame+delta,*rest)for frame,*rest in base['events'][2:]])
                self.assertEqual(gap['regions'][1:],
                    [(start+delta,stop+delta)for start,stop in base['regions'][1:]])
                onsets=[e[0]for e in gap['events']if e[1]=='note_on']
                offsets=[e[0]for e in gap['events']if e[1]=='note_off']
                self.assertEqual([off-on for on,off in zip(onsets,offsets)],[49152]*3)
                self.assertEqual(onsets[2]-offsets[1],timing.ONSETS[2]-timing.ONSETS[1]-timing.GATE)
                self.assertEqual(gap['frames'],278528)

    def test_malformed_and_pre_setter_events_are_rejected(self):
        plan=timing.recipe()
        malformed=[[],[(0,'note_on',69,100)],[(65543,'note_on',128,100)],
            [(65543,'note_on',69,128)],[(65543,'parameter',26,32)],
            [(65543.5,'note_on',69,100)],[(65543,'note_on',69,100),(65542,'note_off',69,0)],
            [(plan['frames'],'note_on',69,100)]]
        for notes in malformed:
            with self.subTest(notes=notes),self.assertRaises((ValueError,TypeError)):
                note_schedule_scripts(self.template,1,69,None,notes,plan['frames'],plan['regions'][0])
        for frames,region in [(True,(0,1024)),(1000,(0,1000)),(278528,(5,5)),(278528,(0,278529))]:
            with self.subTest(frames=frames,region=region),self.assertRaises(ValueError):
                note_schedule_scripts(self.template,1,69,None,plan['events'],frames,region)


if __name__=='__main__':
    unittest.main()
