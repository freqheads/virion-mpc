"""Reject reference renders that report emulator faults despite exiting zero."""
import hashlib
from pathlib import Path


def check_reference_log(path, *, require_mmu=False):
    path = Path(path)
    digest = hashlib.sha256()
    errors = 0
    first = None
    mmu_notices = []
    with path.open('rb') as stream:
        for line in stream:
            digest.update(line)
            if require_mmu and (b'mmu' in line.lower() or b'fallback' in line.lower()):
                mmu_notices.append(line.strip())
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
    result = {'sha256': digest.hexdigest(), 'emulator_faults': 0}
    if require_mmu:
        success = b'MemoryBuffer@213: MMU based DSP memory setup successful'
        if mmu_notices != [success, success]:
            raise ValueError(f'Reference did not initialize two DSP memory mappings in {path}')
        result['mmu_mappings'] = len(mmu_notices)
    return result


def check_recorded_reference_log(path, expected):
    if not isinstance(expected, dict):
        raise ValueError(f'Invalid expected reference diagnostics for {path}')
    actual = check_reference_log(path, require_mmu='mmu_mappings' in expected)
    if actual != expected:
        raise ValueError(f'Reference diagnostic log hash/status differs: {path}')
    return actual
