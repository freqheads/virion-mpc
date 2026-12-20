import sys,unittest
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'comparison'))
import osc_filter_ablation as a
from bank import decode_single
class AblationTests(unittest.TestCase):
 def fixture(self):
  raw=bytearray((i*17)%128 for i in range(512));raw[240:250]=b'OSC FILTER'
  out=bytearray([0xf0,0,0x20,0x33,1,0x10,0x10,0,0x40]);out.extend(raw[:256]);out.append(sum(out[5:])&127);out.extend(raw[256:]);out.append(sum(out[5:])&127);out.append(0xf7);return bytes(out)
 def test_only_declared_bytes_change(self):
  original=self.fixture();_,before=decode_single(original);changed=a.ablate(original);_,after=decode_single(changed)
  for i in range(512):self.assertEqual(after[i],a.OVERRIDES.get(i,before[i]))
  self.assertEqual(a.ablate(changed),changed);a.validate_readback(changed)
 def test_source_filter_controls_preserved(self):
  for i in list(range(17,29))+list(range(31,44))+list(range(46,54))+[91,93,158,159,160,161,162,163,169,170,171,172,286,291,504,505,506,507]:self.assertNotIn(i,a.OVERRIDES)
 def test_matrices_disabled(self):
  for source,destination,amount in a.MATRIX:self.assertEqual([a.OVERRIDES[x] for x in (source,destination,amount)],[0,0,64])
 def test_character_explicitly_off(self):
  # Amount zero alone does not bypass every original Character algorithm.
  self.assertEqual(a.OVERRIDES[225],0);self.assertEqual(a.OVERRIDES[282],0)
  _,raw=decode_single(a.ablate(self.fixture()));self.assertEqual(raw[282],0)
 def test_current_state_exactly_one(self):
  source=a.ablate(self.fixture());self.assertEqual(a.current_single(source,'OSC FILTER'),source)
  for invalid in [source+source,b'X'+source,source[:-1]]:
   with self.assertRaises(ValueError):a.current_single(invalid,'OSC FILTER')
 def test_events_in_frame_range_and_order(self):
  for text in [a.reference_events(),a.native_events()]:
   frames=[int(line.split()[0]) for line in text.splitlines()];self.assertEqual(frames,sorted(frames));self.assertLess(max(frames),a.FRAMES)
if __name__=='__main__':unittest.main()
