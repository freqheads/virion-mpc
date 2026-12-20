"""Public, synthetic tests: no firmware or recovered profile words required."""
import importlib.util
from pathlib import Path
import sys
import unittest

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'research'))
import extract_effect_presets as fx

class ExtractionTests(unittest.TestCase):
    def image(self):
        image=bytearray(0x70000)
        for _,start,end,labels in fx.VARIANTS.values():
            text=b'\x00'.join(label.encode() for label in labels)+b'\x00'
            self.assertLessEqual(len(text),end-start)
            image[start:start+len(text)]=text
        return bytes(image)

    def test_complete_inventory(self):
        catalog=fx.variant_catalog(self.image())
        self.assertEqual({key:len(v['entries']) for key,v in catalog.items()},dict(chorus=7,character=9,filter_bank=12,distortion=26,phaser=6,tape_ratio=7))
        for value in catalog.values():
            self.assertEqual([entry['raw'] for entry in value['entries']],list(range(len(value['entries']))))

    def test_missing_labels_fail(self):
        image=self.image().replace(b'Rotary Speaker',b'Rotary Spooker')
        with self.assertRaisesRegex(ValueError,'Missing chorus'):fx.variant_catalog(image)

    def test_patterns_and_dispatch(self):
        self.assertEqual(len(fx.DELAYS),23)
        self.assertEqual(len([name for name in fx.DELAYS if name.startswith('Pattern ')]),17)
        self.assertEqual(len(set(fx.DELAYS)),23)
        self.assertEqual([fx.delay_index(raw) for raw in range(23)],[0,1]+list(range(5,26)))
        self.assertTrue(all(fx.delay_index(raw)==1 for raw in range(23,128)))

    def test_truncated_firmware_rejected(self):
        with self.assertRaises((ValueError,IndexError)):fx.extract(b'FORM')

if __name__=='__main__':unittest.main()
