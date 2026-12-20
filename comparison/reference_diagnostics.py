"""Reject reference renders that report emulator faults despite exiting zero."""
import hashlib
from pathlib import Path


def check_reference_log(path):
    path = Path(path)
    digest = hashlib.sha256()
    errors = 0
    first = None
    with path.open('rb') as stream:
        for line in stream:
            digest.update(line)
            # The emulator also reports undefined instructions through its
            # opcode handler without the usual DSP error prefix. A successful
            # renderer exit does not make those captures valid.
            illegal_opcode = (b'op_Illegal@' in line and
                              b'Undefined opcode' in line and
                              b'runs as ILLEGAL' in line)
            if b'DSP 56300 ERROR:' in line or illegal_opcode:
                errors += 1
                if first is None:
                    first = line.decode('utf-8', errors='replace').strip()[:240]
    if errors:
        raise ValueError(f'Reference emulator reported {errors} faults in {path}: {first}')
    return {'sha256': digest.hexdigest(), 'emulator_faults': 0}


def check_recorded_reference_log(path, expected):
    actual = check_reference_log(path)
    if not isinstance(expected, dict) or actual != expected:
        raise ValueError(f'Reference diagnostic log hash/status differs: {path}')
    return actual
