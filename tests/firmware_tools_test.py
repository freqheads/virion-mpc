"""Virus container/loader policies stay tested here, separately from generic I/O."""
import importlib.util
from pathlib import Path
import sys
import unittest

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'research'))
import inspect_firmware as fw
import reconstruct_dsp as loader


class VirusFormatPolicy(unittest.TestCase):
    def test_form_offsets_and_counter_variants(self):
        payload=b'abcd'
        data=b'FORM'+(12).to_bytes(4,'big')+b'TEST'+(4).to_bytes(4,'big')+payload
        self.assertEqual(fw.chunks(data),[('TEST',16,payload)])
        record=bytes([7,0,0])+bytes(range(32))
        self.assertEqual(fw.unpack([('F000',0,record)],'F'),bytes(range(32)))
        self.assertEqual(fw.unpack([('F000',0,record+b'zz')],'F'),bytes(range(32)))
        with self.assertRaises(ValueError):fw.unpack([('F000',0,bytes([7,1,0])+bytes(32))],'F')
        with self.assertRaises(ValueError):fw.chunks(data[:-1])

    def test_loader_space_routing_packed_command_and_jump(self):
        # Command/space meanings and the shared-memory boundary are Virus policy.
        stream=[0,0x20,2,1,2, 1,0x1ffff,2,3,4, 3,0x30,1,0x123456, 4,0xd0c,1]
        records,memory=loader.reconstruct(stream)
        self.assertEqual(memory['P'],{0x20:1,0x21:2})
        self.assertEqual(memory['X'],{0x1ffff:3})
        self.assertEqual(memory['EXTERNAL'],{0x20000:4})
        self.assertEqual(memory['Y'],{0x30:0x123000,0x31:0x456000})
        self.assertEqual(records[-1]['entry_address'],0xd0c)
        for invalid in ([8,0,1],[0,0,2,1],[4,0,1,42]):
            with self.assertRaises(ValueError):loader.reconstruct(invalid)


if __name__=='__main__':unittest.main()
