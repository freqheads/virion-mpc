import sys,unittest
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'comparison'))
import source_isolation as c
from plan_source_campaign import plans
from bank import decode_single

class SourceIsolationTest(unittest.TestCase):
    def template(self):
        raw=bytearray((j*31)%128 for j in range(512));raw[240:250]=b'SOURCE OFF'
        out=bytearray([0xf0,0,0x20,0x33,1,0x10,0x10,0,0x40]);out.extend(raw[:256]);out.append(sum(out[5:])&127);out.extend(raw[256:]);out.append(sum(out[5:])&127);out.append(0xf7)
        return bytes(out)
    def test_user_requested_isolation(self):
        raw=c.validate(c.stage(self.template(),{}),{})
        for key,value in {40:127,42:0,51:0,48:0,27:0,28:0,34:0,37:0,50:0,169:0,207:0,208:64,209:0,210:64,227:0,282:0,504:0,59:0,61:127,63:0}.items():self.assertEqual(raw[key],value)
        for key,value in c.isolation.OVERRIDES.items():self.assertEqual(raw[key],value)
    def test_reject_breaking_isolation(self):
        for key,value in {40:64,42:1,51:1,27:1,28:1,34:1,37:1,169:1,207:24,208:98,209:22,210:102,227:92,282:1,504:1,59:64,193:1}.items():
            with self.subTest(control=key),self.assertRaises(ValueError):c.stage(self.template(),{key:value})
    def test_all_plans_constant_setter_schedule(self):
        for task in plans():
            events=[c.events(task[key],task['note']).splitlines() for key in ['base','alternate']]
            signature=lambda rows:[tuple(row.split()[:3]) for row in rows]
            self.assertEqual(signature(events[0]),signature(events[1]))
            frames=[int(row.split()[0]) for row in events[0]];self.assertEqual(frames,sorted(frames));self.assertLess(max(frames),c.FRAMES)
            setters=[row.split() for row in events[0] if ' parameter ' in row]
            self.assertTrue(all(int(row[0])<c.NOTE_ON for row in setters))
    def test_exactly_97_paired_workers_and_3_bootstrap(self):
        rows=plans();self.assertEqual([r['id'] for r in rows],list(range(4,101)))
        for row in rows:self.assertEqual(row['successor'],row['id']+2 if row['id']<99 else None)
    def test_stage_and_readback_preserve_all_declared_controls(self):
        template=self.template();_,original=decode_single(template)
        for task in plans():
            for key in ['base','alternate']:
                message=c.stage(template,task[key]);actual=c.validate(message,task[key]);changed=set(c.FIXED)|set(c.isolation.OVERRIDES)|set(task[key])
                self.assertTrue(all(actual[i]==original[i] for i in range(512) if i not in changed))

if __name__=='__main__':unittest.main()
