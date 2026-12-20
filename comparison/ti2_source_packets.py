"""Qualified TI2 source recipes built on DSP Lab's capture/trace mechanisms.

These layouts describe specific, golden-null-validated JIT observations. They
are not a general TI2 tap, a clock alignment algorithm, or a source initializer.
Firmware, input tables and captured words belong in private experiment folders.
"""
from pathlib import Path

from dsp_lab.firmware import read_jsonl_trace


def read_source_capture(path, cpu):
    """Read the TI2 observer's JSONL and its ordinal/call/frame sidecar.

    CPU is the physical DSP index, not a native voice or lane identity. Host
    coordinates identify an invocation; they do not imply sample-rate parity.
    """
    if cpu not in (0, 1):
        raise ValueError('TI2 capture requires DSP index 0 or 1')
    path = Path(path)
    rows = list(read_jsonl_trace(path))
    metadata = [line.split() for line in Path(str(path) + '.meta').read_text().splitlines()]
    if len(rows) != len(metadata):
        raise ValueError('TI2 capture and timing sidecar have different record counts')
    result = []
    for ordinal, (row, fields) in enumerate(zip(rows, metadata)):
        if len(fields) != 3:
            raise ValueError('TI2 sidecar requires ordinal, host call and host frame')
        index, call, frame = map(int, fields)
        if index != ordinal or call < 0 or frame < 0:
            raise ValueError('Invalid TI2 capture ordinal or host coordinate')
        result.append(dict(row, cpu=cpu, host_call=call, host_frame=frame, ordinal=ordinal))
    return result


def _grain_layout(row, entry):
    site, observed = (0x18d5, 0x18ce) if entry else (0x13da, 0x13d9)
    if (row.get('site_pc'), row.get('observed_pc')) != (site, observed):
        raise ValueError('Unqualified TI2 grain observation PC')
    registers = row.get('registers24', [])
    words = row.get('words', [])
    if len(registers) != 10 or len(words) != 1632:
        raise ValueError('TI2 grain record does not have the qualified span layout')
    if any(type(word) is not int or not 0 <= word <= 0xffffff for word in words):
        raise ValueError('TI2 capture contains a non-24-bit memory word')
    if row.get('addresses') != [0xe06, 0x1246, 0x1026,
                                (registers[3] - 32) & 0xffffff, 0x20]:
        raise ValueError('TI2 grain memory spans do not match the declared buffers')
    if words[1602] != 512:
        raise ValueError('This recipe requires an actual 512-word advanced vector')
    return registers, words


def cpu1_grain_component_packets(entries, outputs):
    """Join qualified grainMix inputs/outputs without fitting or ordinal pairing.

    Scope: the independently captured phase/wave inputs of the grain7 source1
    graph at E06/1246/1026. A packet proves only the stateless mixer component.
    CPU0 cold 64-word graphs and other layouts require their own qualification.
    CPU1 may be the idle DSP: nonzero words and a graph join do not establish
    active audible voice attribution. This recipe makes no such assertion.
    Duplicate continuations are errors, even if their output words are equal.
    """
    selected = [row for row in entries if row.get('registers24', [])[5:6] == [0x591ec]]
    if not selected:
        raise ValueError('No executed TI2 grainMix continuation was captured')
    packets = []
    used = set()
    for row in selected:
        registers, words = _grain_layout(row, True)
        if row.get('cpu') != 1:
            raise ValueError('CPU0 startup is outside this qualified grain recipe')
        if words[1567:1573] != [0x591ec, 0xe06, 0x1246, 0x1026, 0xe06, 0x13c6]:
            raise ValueError('TI2 threaded graph is not the qualified grainMix path')
        identity = (row['cpu'], row['host_call'], row['host_frame'], registers[3] + 14)
        matches = [candidate for candidate in outputs
                   if (candidate.get('cpu'), candidate.get('host_call'), candidate.get('host_frame'),
                       candidate.get('registers24', [])[3:4]) ==
                   (identity[0], identity[1], identity[2], [identity[3]])]
        if len(matches) != 1 or identity in used:
            raise ValueError('TI2 grain packet lacks a unique same-invocation graph join')
        used.add(identity)
        _, post = _grain_layout(matches[0], False)
        packets.append({
            'identity': dict(cpu=identity[0], host_call=identity[1], host_frame=identity[2],
                             entry_stream=registers[3], output_stream=identity[3], frames=512),
            'phase': words[:512], 'wave_a': post[512:1024],
            'wave_b': post[1024:1536], 'original_output': post[:512],
            'audible_voice_attribution': 'unproved',
        })
    return packets


def grain_kernel_corpus(packets):
    """Encode the existing TI2 grain_kernel_check.cpp M-record input dialect."""
    if not packets:
        raise ValueError('Cannot validate an empty TI2 grain corpus')
    lines = []
    for packet in packets:
        vectors = [packet[key] for key in ('phase', 'wave_a', 'wave_b', 'original_output')]
        frames = packet['identity']['frames']
        if frames not in (64, 512) or any(len(vector) != frames for vector in vectors):
            raise ValueError('TI2 grain corpus requires complete qualified vectors')
        lines.append(f'M {frames:x} ' + ' '.join(f'{word:06x}' for vector in vectors for word in vector))
    return '\n'.join(lines) + '\n'


def cpu0_grain_component_packets(records):
    """Decode the qualified same-execution grain7 E06 graph on physical DSP0.

    One debugger observes both samplers and the continuation, in that order.
    Graph arguments and stream advances qualify each transition before any
    sample values are compared. Never pair separate renders by callback index.
    Explicitly excluded 512-word invocations are not silently scored as active.
    Selected-note causality still needs a separate intervention/readback proof;
    these packets only check grainMix with literal phase and wave inputs.
    """
    if not records or len(records) % 3:
        raise ValueError('Incomplete TI2 same-execution grain graph sequence')
    packets, excluded = [], []
    for index in range(0, len(records), 3):
        first, second, post = records[index:index + 3]
        group = (first, second, post)
        for row in group:
            registers, words = row.get('registers24', []), row.get('words', [])
            if (row.get('cpu') != 0 or row.get('requested_sites') != [0x189c, 0x13da]
                    or len(registers) != 10 or len(words) != 832):
                raise ValueError('Unqualified TI2 multisite grain layout')
            if row.get('addresses') != [0xe00, 0x20, (registers[3] - 32) & 0xffffff,
                                         registers[0], 0x1246, 0x1026]:
                raise ValueError('TI2 multisite memory-span identity changed')
            if any(type(word) is not int or not 0 <= word <= 0xffffff for word in words):
                raise ValueError('TI2 capture contains a non-24-bit memory word')
        if [row['observed_pc'] for row in group] != [0x189d, 0x189d, 0x13d9]:
            raise ValueError('TI2 same-run sampler/continuation order changed')
        streams = [row['registers24'][3] for row in group]
        if streams[0] + 8 != streams[1] or streams[1] + 17 != streams[2]:
            raise ValueError('TI2 grain graph continuation changed')
        if second['words'][610:616] != [0x591ec, 0xe06, 0x1246, 0x1026, 0xe06, 0x13c6]:
            raise ValueError('TI2 multisite graph is not the qualified grainMix path')
        frames = [row['words'][514] for row in group]
        if len(set(frames)) != 1 or frames[0] not in (64, 512):
            raise ValueError('TI2 vector geometry changed within a source invocation')
        identity = dict(cpu=0, host_call=first['host_call'], host_frame=first['host_frame'],
                        entry_stream=streams[0], output_stream=streams[2],
                        first_record=index, frames=frames[0])
        if frames[0] == 512:
            identity['host_coordinates'] = [
                [row['host_call'], row['host_frame']] for row in group]
            excluded.append(identity)
            continue
        if len({(row['host_call'], row['host_frame']) for row in group}) != 1:
            raise ValueError('TI2 source graph crosses host invocation boundaries')
        packets.append(dict(identity=identity, phase=second['words'][6:70],
                            wave_a=post['words'][704:768], wave_b=post['words'][768:832],
                            original_output=post['words'][6:70],
                            audible_voice_attribution='requires separate selected-note intervention'))
    if not packets:
        raise ValueError('No qualified CPU0 64-word source vectors')
    return {'packets': packets, 'excluded_512_invocations': excluded}
