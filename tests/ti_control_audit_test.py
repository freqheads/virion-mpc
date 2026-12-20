"""Guard against dropping TI aliases or confusing a knob with DSP support."""
import importlib.util
from pathlib import Path
import unittest

spec = importlib.util.spec_from_file_location('audit_ti_controls', Path(__file__).resolve().parents[1] / 'scripts/audit_ti_controls.py')
audit = importlib.util.module_from_spec(spec)
spec.loader.exec_module(audit)


class TiControlAuditTests(unittest.TestCase):
    def test_mode_aliases_are_preserved_and_bad_unrelated_json_is_ignored(self):
        text = '''{"parameterdescriptions": [
            {"page":112,"index":17,"name":"Shape", "isPublic":true},
            {"page":112,"index":17,"name":"HyperSaw/Density", "isPublic":true},
        ], "regions": [{"name":"Oscillator", "parameters":["Shape","HyperSaw/Density",]},],
        "unrelated": ['"', not-json]}'''
        controls = audit.inventory(text)
        self.assertEqual(len(controls), 2)
        self.assertNotEqual(controls[0]['id'], controls[1]['id'])
        self.assertEqual(controls[0]['regions'], ['Oscillator'])
        self.assertEqual(len(audit.release_blockers(controls)), 4)

    def test_claimed_verification_without_evidence_does_not_pass(self):
        controls = [{'id': 'example', 'engine': {'status': 'verified', 'evidence': []},
                     'skin': {'status': 'verified', 'evidence': ['touch-and-automation-test']}}]
        self.assertEqual(audit.release_blockers(controls),
                         [{'control': 'example', 'layer': 'engine', 'status': 'verified'}])
        controls[0]['engine']['evidence'] = ['behavioral-test']
        self.assertEqual(audit.release_blockers(controls), [])

    def test_duplicate_descriptions_and_unknown_coverage_are_rejected(self):
        description = '{"page":112,"index":17,"name":"Shape"}'
        with self.assertRaises(ValueError):
            audit.inventory('{"parameterdescriptions":[' + description + ',' + description + '],"regions":[]}')
        with self.assertRaises(ValueError):
            audit.inventory('{"parameterdescriptions":[' + description + '],"regions":[]}', {'missing': {}})

    def test_region_aggregates_do_not_drop_control_descriptions(self):
        text = '''{"parameterdescriptions":[{"page":112,"index":17,"name":"Shape"}],
                   "regions":[{"id":"osc","name":"Oscillator","parameters":["Shape"]},
                              {"id":"all","name":"Oscillators","regions":["osc"]}]}'''
        self.assertEqual(audit.inventory(text)[0]['regions'], ['Oscillator'])

    def test_quoted_brackets_and_trailing_comma_like_text_are_preserved(self):
        self.assertEqual(audit.section('{"x":["literal ,] and \\\"quoted\\\"",],"other":[]}', 'x'),
                         ['literal ,] and "quoted"'])


if __name__ == '__main__':
    unittest.main()
