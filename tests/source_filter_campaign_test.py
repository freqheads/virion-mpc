"""A rejected native profile must retain completed reference provenance."""
import json
import subprocess
import sys
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'comparison'))
from dsp_lab.provenance import sha256
from dsp_lab.workspace import audio_workspace
import source_filter_campaign as campaign


class SourceFilterCampaignFailureTest(unittest.TestCase):
    def test_native_rejection_retains_reference_hash_and_verified_controls(self):
        raw = bytearray([0] * 512)
        raw[0] = 12
        raw[240:250] = b'C9 FAILURE'
        message = bytearray([0xf0, 0, 0x20, 0x33, 1, 0x10, 0x10, 0, 0x40])
        message.extend(raw[:256])
        message.append(sum(message[5:]) & 127)
        message.extend(raw[256:])
        message.append(sum(message[5:]) & 127)
        message.append(0xf7)
        message = bytes(message)
        with audio_workspace() as root:
            base = root / 'frozen'
            for folder in ('presets', 'original-presets'):
                (base / folder).mkdir(parents=True)
                (base / folder / 'fixture.syx').write_bytes(message)
            (base / 'freeze.json').write_text('{}')
            template = base / 'presets/fixture.syx'
            entry = dict(preset_id='fixture', source=2, mode=0,
                         matched_sha256=sha256(template),
                         original_editbuffer_sha256=sha256(template))
            resources = {key: {'path': str(root / key)} for key in
                         ('arp', 'wavetable', 'classic', 'envelope', 'filter',
                          'ti2_waves', 'oscillator')}
            context = (base, {'firmware': 'fixture.bin', 'native_profile': []},
                       resources, {})
            calls = []
            reference_hash = []
            scratch_audio = []

            def execute(command, **kwargs):
                calls.append(command)
                if len(calls) == 1:
                    # Host double for the original's audio and actual-program
                    # reply. Real recipe encoding/readback validation still run.
                    audio = Path(command[-2])
                    audio.write_bytes(b'completed reference capture')
                    reference_hash.append(sha256(audio))
                    scratch_audio.append(audio)
                    Path(command[-1]).write_bytes(Path(command[3]).read_bytes())
                    return SimpleNamespace(returncode=0)
                raise subprocess.CalledProcessError(1, command)

            with patch.object(campaign, 'run_case', side_effect=execute), \
                    patch.object(campaign, 'check_reference_log',
                                 return_value={'emulator_faults': 0}):
                result = campaign.one(context, entry, 'near_bypass', root / 'cases',
                                      Path(sys.executable))
            self.assertEqual(len(calls), 2)
            self.assertEqual(result['status'], 'failed')
            self.assertEqual(result['original_executions'], 1)
            self.assertEqual(result['native_executions'], 1)
            self.assertEqual(result['reference_audio_sha256'], reference_hash[0])
            self.assertEqual(result['reference_returncode'], 0)
            self.assertEqual(result['actual_program_version'], 12)
            self.assertEqual(result['actual_unison_raw'], [0, 0, 0, 0])
            self.assertEqual(result['actual_controls']['282'], 0)
            self.assertEqual(result['actual_controls']['33'], 127)
            self.assertEqual(result['expected_control_count'], 172)
            self.assertEqual(result['native_command'], calls[1])
            self.assertFalse(scratch_audio[0].exists())
            destination = (root / 'cases/fixture-osc2-near_bypass').resolve()
            stored = json.loads((destination / 'result.json').read_text())
            self.assertEqual(stored['reference_audio_sha256'], reference_hash[0])
            self.assertIn(str(destination / 'state.syx'), stored['artifact_hashes'])
            self.assertNotIn('native_audio_sha256', stored)


if __name__ == '__main__':
    unittest.main()
