"""Protect the actual-EDM source protocol against accidental fixture changes."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'comparison'))
import edm_source_isolation as source
from bank import decode_single


class EDMSourceIsolationTest(unittest.TestCase):
    def test_frozen_native_profiles_preserve_legacy_and_require_keytracking(self):
        from edm_source_probe import native_profile_arguments
        legacy=['--ti2-classic-keyfollow','1']
        self.assertEqual(native_profile_arguments({}),legacy)
        selected=legacy+['--ti2-high-fine-pitch','1','--ti2-resident-wave','0','--ti2-classic-pitch','1']
        self.assertEqual(native_profile_arguments({'native_profile':selected}),selected)
        static=selected+['--ti2-fine-base','1']
        self.assertEqual(native_profile_arguments({'native_profile':static}),static)
        cycle=static+['--ti2-classic-cycle-pitch','1']
        self.assertEqual(native_profile_arguments({'native_profile':cycle}),cycle)
        with self.assertRaises(ValueError):
            native_profile_arguments({'native_profile':legacy+['--ti2-classic-cycle-pitch','1']})
        with self.assertRaises(ValueError):
            native_profile_arguments({'native_profile':legacy+['--ti2-fine-base','1']})
        for invalid in ([],legacy[:-1],['--ti2-classic-keyfollow','0'],
                        legacy+legacy,legacy+['--ti2-high-fine-pitch','2'],
                        legacy+['--tempo','120'],legacy+['--ti2-resident-wave',True],
                        legacy+['--ti2-resident-wave',1],{'bad':'1'}):
            with self.subTest(invalid=invalid),self.assertRaises(ValueError):
                native_profile_arguments({'native_profile':invalid})

    def template(self):
        raw = bytearray((i * 31) % 128 for i in range(512))
        raw[240:250] = b'EDM SOURCE'
        header = bytes([0xf0, 0, 0x20, 0x33, 1, 0x10, 0x10, 0, 0x40])
        # encode validates its template, so construct one valid extended single.
        out = bytearray(header)
        out.extend(raw[:256])
        out.append(sum(out[5:]) & 127)
        out.extend(raw[256:])
        out.append(sum(out[5:]) & 127)
        out.append(0xf7)
        return bytes(out)

    def test_preserve_selected_source_and_shared_edm_values(self):
        template = self.template()
        _, original = decode_single(template)
        for slot in (1, 2):
            controls = source.controls(template, slot)
            actual = source.validate(source.stage(template, slot), template, slot)
            preserved = set(source.SOURCE[slot-1].values()) | set(source.SHARED)
            if slot == 2:
                preserved.add(26)
            for key in preserved:
                self.assertEqual(actual[key], original[key], (slot, key))
            self.assertEqual(actual[33], 127 if slot == 2 else 0)
            self.assertEqual(len(controls), 54)
            touched = set(controls) | set(source.prior.isolation.OVERRIDES)
            self.assertTrue(all(actual[i] == original[i] for i in range(512)
                                if i not in touched))

    def test_open_lpf_and_all_processor_destinations_are_mandatory(self):
        self.assertEqual(len(source.prior.isolation.OVERRIDES), 116)
        for slot in (1, 2):
            template = self.template()
            actual = source.validate(source.stage(template, slot), template, slot)
            for key, value in source.prior.isolation.OVERRIDES.items():
                self.assertEqual(actual[key], value)
            for key, value in {40:127, 42:0, 48:0, 51:0, 282:0,
                               207:0, 208:64, 209:0, 210:64, 227:0,
                               59:0, 61:127, 63:0, 504:0, 505:0, 506:0, 507:0}.items():
                self.assertEqual(actual[key], value)
            # A blank/native edit buffer cannot stand in for original readback.
            raw = bytearray(actual)
            raw[282] = 1
            corrupted = source.prior.isolation.encode(raw, template)
            with self.assertRaises(ValueError):
                source.validate(corrupted, template, slot)

    def test_every_declared_processor_or_source_readback_mutation_is_rejected(self):
        template = self.template()
        for slot in (1, 2):
            actual = source.validate(source.stage(template, slot), template, slot)
            required = set(source.prior.isolation.OVERRIDES) | set(source.controls(template, slot))
            for key in required:
                with self.subTest(slot=slot, control=key):
                    raw = bytearray(actual)
                    raw[key] = (raw[key] + 1) % 128
                    corrupted = source.prior.isolation.encode(raw, template)
                    with self.assertRaises(ValueError):
                        source.validate(corrupted, template, slot)

    def test_only_declared_source_or_monitor_interventions(self):
        template = self.template()
        for slot in (1, 2):
            for key in (40, 42, 282, 193, 207, 208, 209, 210, 227,
                        source.SOURCE[slot-1]['type']):
                with self.subTest(slot=slot, key=key), self.assertRaises(ValueError):
                    source.controls(template, slot, {key:1})
            edits = {10:64, 36:64, 91:64}
            result = source.stage(template, slot, edits)
            source.validate(result, template, slot, edits)
            _, before = decode_single(source.stage(template, slot))
            _, after = decode_single(result)
            self.assertTrue(all(before[i] == after[i] for i in range(512)
                                if i not in edits))

    def test_constant_setter_times_and_addresses_between_pair_conditions(self):
        template = self.template()
        for slot in (1, 2):
            key = source.SOURCE[slot-1]['keyfollow']
            rows = [source.events(template, slot, 84, edit).splitlines()
                    for edit in ({key:96}, {key:64})]
            signature = lambda lines: [line.split()[:3] for line in lines]
            self.assertEqual(signature(rows[0]), signature(rows[1]))
            for lines in rows:
                self.assertTrue(all(int(line.split()[0]) < source.NOTE_ON
                                    for line in lines if ' parameter ' in line))
                self.assertEqual([int(line.split()[0]) for line in lines],
                                 sorted(int(line.split()[0]) for line in lines))
                self.assertFalse(any(' parameter 129 ' in line for line in lines))
                for control, value in ((207, 0), (208, 64), (209, 0), (210, 64), (227, 0)):
                    matches = [line.split() for line in lines
                               if f' parameter {control} ' in line]
                    self.assertEqual(len(matches), 1)
                    self.assertEqual(int(matches[0][3]), value)


if __name__ == '__main__':
    unittest.main()
