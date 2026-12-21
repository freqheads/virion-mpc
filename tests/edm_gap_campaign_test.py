"""Keep round6 source ownership score-free, disjoint and numerically complete."""
from copy import deepcopy
from pathlib import Path
import sys
import unittest

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'comparison'))
from plan_edm_gap_campaign import PROFILE,source_shard_groups


class GapCampaignTest(unittest.TestCase):
    def plan(self):
        slots=[(f'bank{bank:02d}-patch{patch:03d}',source)
               for bank in (1,2)for patch in range(128)for source in (1,2)]
        shards=[];start=0
        for index,investigator in enumerate(range(11,99)):
            count=6 if index<72 else 5
            shards.append(dict(investigator=investigator,source_slots=slots[start:start+count],
                               historical_score='deliberately ignored'))
            start+=count
        return dict(shards=shards)

    def test_frozen_groups_are_retained_without_score_selection(self):
        plan=self.plan();groups=source_shard_groups(plan)
        self.assertEqual(groups,[s['source_slots']for s in plan['shards']])
        other=deepcopy(plan)
        for row in other['shards']:row['historical_score']=object()
        self.assertEqual(source_shard_groups(other),groups)
        self.assertEqual(sum(len(g)*2 for g in groups),1024)

    def test_duplicate_missing_and_misnumbered_assignments_rejected(self):
        for kind in ('duplicate','missing','identity','distribution'):
            plan=self.plan()
            if kind=='duplicate':plan['shards'][1]['source_slots'][0]=plan['shards'][0]['source_slots'][0]
            elif kind=='missing':plan['shards'].pop()
            elif kind=='identity':plan['shards'][0]['investigator']=10
            else:plan['shards'][0]['source_slots'].append(plan['shards'][-1]['source_slots'].pop())
            with self.subTest(kind=kind),self.assertRaises(ValueError):source_shard_groups(plan)

    def test_uniform_research_profile_adds_cycle_without_default_change(self):
        self.assertEqual(dict(zip(PROFILE[::2],PROFILE[1::2])),{
            '--ti2-classic-keyfollow':'1','--ti2-classic-pitch':'1','--ti2-high-fine-pitch':'1',
            '--ti2-fine-base':'1','--ti2-resident-wave':'0','--ti2-classic-cycle-pitch':'1'})


if __name__=='__main__':unittest.main()
