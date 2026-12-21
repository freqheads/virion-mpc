"""Mechanism overlays must preserve the bank's source/processor isolation."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'comparison'))
import source_filter_mechanism as mechanism
from calibrate_reference import sine_patch


class SourceFilterMechanismTest(unittest.TestCase):
    def test_keytracking_intervention_changes_only_its_declared_control(self):
        original = sine_patch()
        common = {40:64, 42:0, 48:0, 49:0, 51:0, 53:0, 161:60}
        arrays = []
        for keyfollow in (64, 96):
            edits = common | {46:keyfollow}
            staged = mechanism.stage(original, 1, edits)
            actual = mechanism.validate(staged, original, 1, edits)
            arrays.append(actual)
            self.assertEqual(actual[50], 0)
            self.assertEqual(actual[169], 0)
            self.assertEqual(actual[33], 0)
            for key, value in mechanism.bank_recipe.source.prior.isolation.OVERRIDES.items():
                self.assertEqual(actual[key], value)
        self.assertEqual([i for i in range(512) if arrays[0][i] != arrays[1][i]], [46])

    def test_interventions_keep_addresses_times_and_explicit_note_geometry(self):
        original = sine_patch()
        scripts = [mechanism.reference_events(original, 2, {46:value},
                                              notes=(57,69,81)).splitlines()
                   for value in (64,96)]
        self.assertEqual([line.split()[:3] for line in scripts[0]],
                         [line.split()[:3] for line in scripts[1]])
        for lines in scripts:
            self.assertEqual([int(line.split()[2]) for line in lines if ' note_on ' in line], [57,69,81])
            self.assertFalse(any(' parameter 129 ' in line for line in lines))
            self.assertEqual(sum(' parameter ' in line for line in lines), 172)
        with self.assertRaises(ValueError):
            mechanism.native_events((69,))

    def test_ring_modulation_and_processor_routes_cannot_escape_the_overlay(self):
        original = sine_patch()
        for key in (27,50,169,193,282):
            with self.subTest(filter_key=key), self.assertRaises(ValueError):
                mechanism.stage(original, 1, {key:1})
        for edits in ({282:1}, {27:1}, {286:2}):
            with self.subTest(source_edits=edits), self.assertRaises(ValueError):
                mechanism.stage(original, 1, {}, edits)
        staged = mechanism.stage(original, 1, {}, {36:108})
        actual = mechanism.validate(staged, original, 1, {}, {36:108})
        self.assertEqual(actual[36], 108)
        self.assertEqual(actual[50], 0)


if __name__ == '__main__':
    unittest.main()
