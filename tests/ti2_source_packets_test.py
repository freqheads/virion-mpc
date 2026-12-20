"""Synthetic TI2 graph fixtures: join failures must not become exact matches."""
import copy
import json
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'comparison'))
from ti2_source_packets import (cpu0_grain_component_packets, grain_kernel_corpus,
                                cpu1_grain_component_packets, read_source_capture)


def fixture():
    records = []
    for entry in (True, False):
        stream = 0x494a1 if entry else 0x494af
        registers = [0] * 10
        registers[3] = stream
        registers[5] = 0x591ec if entry else 0x12a4
        words = [1] * 1632
        words[1602] = 512
        if entry:
            words[1567:1573] = [0x591ec, 0xe06, 0x1246, 0x1026, 0xe06, 0x13c6]
        records.append(dict(site_pc=0x18d5 if entry else 0x13da,
                            observed_pc=0x18ce if entry else 0x13d9,
                            registers24=registers, words=words,
                            addresses=[0xe06, 0x1246, 0x1026, stream - 32, 0x20],
                            cpu=1, host_call=635, host_frame=66048))
    return records


def same_run_fixture(frames=64):
    records = []
    for stream, pc in ((0x74389, 0x189d), (0x74391, 0x189d), (0x743a2, 0x13d9)):
        registers = [0] * 10
        registers[3] = stream
        words = [1] * 832
        words[514] = frames
        words[610:616] = [0x591ec, 0xe06, 0x1246, 0x1026, 0xe06, 0x13c6]
        records.append(dict(requested_sites=[0x189c, 0x13da], observed_pc=pc,
                            registers24=registers, words=words,
                            addresses=[0xe00, 0x20, stream - 32, 0, 0x1246, 0x1026],
                            cpu=0, host_call=635, host_frame=66048))
    return records


class SourcePacketTests(unittest.TestCase):
    def test_same_execution_graph_keeps_64_and_explicitly_excludes_512(self):
        report = cpu0_grain_component_packets(same_run_fixture() + same_run_fixture(512))
        packet, = report['packets']
        self.assertEqual(len(packet['phase']), 64)
        self.assertEqual(len(packet['original_output']), 64)
        self.assertEqual(len(report['excluded_512_invocations']), 1)
        self.assertTrue(grain_kernel_corpus([packet]).startswith('M 40 '))

    def test_same_run_join_rejects_dropped_callback_or_reordered_identical_values(self):
        rows = same_run_fixture()
        for invalid in (rows[:2], [rows[1], rows[0], rows[2]]):
            with self.assertRaises(ValueError):
                cpu0_grain_component_packets(invalid)
        rows[2]['host_call'] += 1
        with self.assertRaisesRegex(ValueError, 'boundaries'):
            cpu0_grain_component_packets(rows)
        with self.assertRaisesRegex(ValueError, 'No qualified'):
            cpu0_grain_component_packets(same_run_fixture(512))

    def test_join_uses_device_identity_and_marks_voice_attribution_unproved(self):
        entry, output = fixture()
        other = copy.deepcopy(output)
        other['host_call'] += 1
        packet, = cpu1_grain_component_packets([entry], [other, output])
        self.assertEqual(packet['identity']['entry_stream'], 0x494a1)
        self.assertEqual(len(packet['original_output']), 512)
        self.assertEqual(packet['audible_voice_attribution'], 'unproved')
        self.assertEqual(len(grain_kernel_corpus([packet]).split()), 2050)

    def test_output_values_cannot_disambiguate_duplicate_graph_callbacks(self):
        entry, output = fixture()
        with self.assertRaisesRegex(ValueError, 'unique'):
            cpu1_grain_component_packets([entry], [output, copy.deepcopy(output)])
        for key in ('cpu', 'host_frame', 'host_call'):
            wrong = copy.deepcopy(output)
            wrong[key] += 1
            with self.subTest(key=key), self.assertRaisesRegex(ValueError, 'unique'):
                cpu1_grain_component_packets([entry], [wrong])

    def test_rejects_alias_layout_graph_and_unqualified_callback_changes(self):
        for change in ('words', 'graph', 'frames', 'pc', 'address', 'cpu'):
            entry, output = fixture()
            if change == 'words': entry['words'].pop()
            if change == 'graph': entry['words'][1569] = 0x1026
            if change == 'frames': entry['words'][1602] = 64
            if change == 'pc': entry['observed_pc'] += 1
            if change == 'address': entry['addresses'][0] += 1
            if change == 'cpu': entry['cpu'] = 0
            with self.subTest(change=change), self.assertRaises(ValueError):
                cpu1_grain_component_packets([entry], [output])

    def test_timing_sidecar_cannot_silently_truncate_or_reorder_records(self):
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / 'capture.jsonl'
            path.write_text(json.dumps(fixture()[0]) + '\n')
            meta = Path(str(path) + '.meta')
            for text in ('', '1 635 66048\n', '0 635\n', '0 -1 66048\n'):
                meta.write_text(text)
                with self.subTest(text=text), self.assertRaises(ValueError):
                    read_source_capture(path, 1)
            meta.write_text('0 635 66048\n')
            record, = read_source_capture(path, 1)
            self.assertEqual(record['host_frame'], 66048)


if __name__ == '__main__':
    unittest.main()
