"""Guard source isolation while restoring only the preset's static filters."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'comparison'))
import source_filter_isolation as recipe
from bank import decode_single


class SourceFilterIsolationTest(unittest.TestCase):
    def template(self):
        raw = bytearray((i * 31) % 128 for i in range(512))
        raw[0] = 12  # Authored post-load current-program fixture, not a legacy input.
        raw[240:250] = b'C9 FILTERS'
        message = bytearray([0xf0, 0, 0x20, 0x33, 1, 0x10, 0x10, 0, 0x40])
        message.extend(raw[:256])
        message.append(sum(message[5:]) & 127)
        message.extend(raw[256:])
        message.append(sum(message[5:]) & 127)
        message.append(0xf7)
        return bytes(message)

    def test_only_declared_static_filters_differ_between_cohorts(self):
        message = self.template()
        _, original = decode_single(message)
        for oscillator in (1, 2):
            near = recipe.validate(recipe.stage(message, oscillator, 'near_bypass'),
                                   message, oscillator, 'near_bypass')
            preset = recipe.validate(recipe.stage(message, oscillator, 'preset_filters'),
                                     message, oscillator, 'preset_filters')
            self.assertTrue(all(near[i] == preset[i] for i in range(512)
                                if i not in recipe.FILTER_STATIC))
            for key in recipe.FILTER_STATIC:
                self.assertEqual(preset[key], original[key])
            self.assertEqual(near[40], 127)
            self.assertEqual(near[42], 0)
            self.assertEqual(near[51], 0)
            self.assertEqual(near[48], 0)
            self.assertEqual(near[53], 0)
            for raw in (near, preset):
                self.assertEqual(raw[50], 0)  # oscillator ring must stay muted
                self.assertEqual(raw[169], 0)
                self.assertEqual(raw[33], 127 if oscillator == 2 else 0)
                for key, value in recipe.source.prior.isolation.OVERRIDES.items():
                    self.assertEqual(raw[key], value)

    def test_same_setter_schedule_and_three_released_notes(self):
        message = self.template()
        for oscillator in (1, 2):
            scripts = [recipe.reference_events(message, oscillator, c).splitlines()
                       for c in recipe.COHORTS]
            self.assertEqual([row.split()[:3] for row in scripts[0]],
                             [row.split()[:3] for row in scripts[1]])
            for script in scripts:
                self.assertFalse(any(' parameter 129 ' in row for row in script))
                self.assertTrue(all(int(row.split()[0]) < recipe.ONSETS[0]
                                    for row in script if ' parameter ' in row))
                self.assertEqual(sum(' note_on ' in row for row in script), 3)
                self.assertEqual(sum(' note_off ' in row for row in script), 3)

    def test_explicit_shaper_off_diagnostic_changes_only_selector49(self):
        message = self.template()
        for oscillator in (1, 2):
            preset_message = recipe.stage(message, oscillator, 'preset_filters')
            diagnostic_message = recipe.stage(message, oscillator, recipe.NO_SATURATION)
            _, preset = decode_single(preset_message)
            diagnostic = recipe.validate(diagnostic_message, message, oscillator,
                                         recipe.NO_SATURATION)
            self.assertEqual([k for k in range(512) if preset[k] != diagnostic[k]], [49])
            self.assertEqual(diagnostic[49], 0)
            original_events = recipe.reference_events(message, oscillator, 'preset_filters').splitlines()
            diagnostic_events = recipe.reference_events(message, oscillator, recipe.NO_SATURATION).splitlines()
            self.assertEqual([row.split()[:3] for row in original_events],
                             [row.split()[:3] for row in diagnostic_events])
            self.assertEqual(recipe.COHORTS, ('near_bypass', 'preset_filters'))

    def test_readback_rejects_each_required_control_mutation(self):
        message = self.template()
        for oscillator in (1, 2):
            for cohort in recipe.COHORTS:
                staged = recipe.stage(message, oscillator, cohort)
                _, good = decode_single(staged)
                for key in recipe.expected(message, oscillator, cohort):
                    with self.subTest(oscillator=oscillator, cohort=cohort, key=key):
                        bad = bytearray(good)
                        bad[key] = (bad[key] + 1) % 128
                        encoded = recipe.source.prior.isolation.encode(bad, staged)
                        with self.assertRaises(ValueError):
                            recipe.validate(encoded, message, oscillator, cohort)

    def test_actual_program_version_is_required_without_a_version_setter(self):
        message = self.template()
        for oscillator in (1, 2):
            for cohort in recipe.ALL_COHORTS:
                staged = recipe.stage(message, oscillator, cohort)
                _, good = decode_single(staged)
                self.assertNotIn(0, recipe.expected(message, oscillator, cohort))
                recipe.validate(staged, message, oscillator, cohort)
                self.assertFalse(any(' parameter 0 ' in row for row in
                                     recipe.reference_events(message, oscillator, cohort).splitlines()))
                for version in (0, 9, 11, 13, 127):
                    with self.subTest(oscillator=oscillator, cohort=cohort, version=version):
                        bad = bytearray(good)
                        bad[0] = version
                        encoded = recipe.source.prior.isolation.encode(bad, staged)
                        with self.assertRaisesRegex(ValueError, 'version must be 12'):
                            recipe.validate(encoded, message, oscillator, cohort)


if __name__ == '__main__':
    unittest.main()
