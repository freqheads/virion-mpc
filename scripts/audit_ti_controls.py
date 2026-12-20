#!/usr/bin/env python3
"""Inventory TI control descriptions without treating storage as DSP support.

Input is the separately obtained Gearmulator TI parameter-description file.
Only its parameterdescriptions section is read: later sections use a different
JSON dialect. An optional coverage file supplies explicit per-control evidence;
missing evidence remains unverified. Neither names nor raw parameter retention
are evidence of audible behavior.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re


def section(text, key):
    """Extract a JSON array with string-aware bracket matching.

    Strip trailing commas outside strings only. Do not rewrite quoted names,
    split aliases sharing an address, or parse unrelated non-JSON sections.
    """
    marker = re.search(r'"' + re.escape(key) + r'"\s*:\s*\[', text)
    if marker is None:
        raise ValueError(f'Missing array: {key}')
    start = marker.end() - 1
    depth = 0
    quoted = escaped = False
    end = None
    for pos in range(start, len(text)):
        char = text[pos]
        if quoted:
            if escaped:
                escaped = False
            elif char == '\\':
                escaped = True
            elif char == '"':
                quoted = False
        elif char == '"':
            quoted = True
        elif char in '[{':
            depth += 1
        elif char in ']}':
            depth -= 1
            if depth == 0:
                end = pos + 1
                break
    if end is None:
        raise ValueError(f'Unterminated array: {key}')
    source = text[start:end]
    cleaned = []
    quoted = escaped = False
    for pos, char in enumerate(source):
        if not quoted and char == ',' and source[pos + 1:].lstrip().startswith((']', '}')):
            continue
        cleaned.append(char)
        if quoted:
            if escaped:
                escaped = False
            elif char == '\\':
                escaped = True
            elif char == '"':
                quoted = False
        elif char == '"':
            quoted = True
    return json.loads(''.join(cleaned))


def inventory(text, evidence=None):
    descriptions = section(text, 'parameterdescriptions')
    regions = section(text, 'regions')
    memberships = {}
    for region in regions:
        for name in region.get('parameters', []):
            memberships.setdefault(name, []).append(region['name'])
    evidence = evidence or {}
    result = []
    seen = set()
    for description in descriptions:
        page, index, name = (description[key] for key in ('page', 'index', 'name'))
        # Names distinguish mode-specific aliases at the same physical address.
        identity = f'{page:02X}:{index:02X}:{name}'
        if identity in seen:
            raise ValueError(f'Duplicate description identity: {identity}')
        seen.add(identity)
        result.append({
            'id': identity, 'name': name,
            'display_name': description.get('displayName', name),
            'address': {'page': page, 'index': index},
            'scope': description.get('class', 'Single'),
            'public': description.get('isPublic', True),
            'minimum': description.get('min', 0),
            'maximum': description.get('max', 127),
            'default': description.get('default'),
            'discrete': description.get('isDiscrete', False),
            'boolean': description.get('isBool', False),
            'regions': memberships.get(name, []),
            'engine': evidence.get(identity, {}).get('engine', {'status': 'unverified', 'evidence': []}),
            'skin': evidence.get(identity, {}).get('skin', {'status': 'not_implemented', 'evidence': []}),
        })
    unknown = set(evidence) - seen
    if unknown:
        raise ValueError(f'Evidence references unknown controls: {sorted(unknown)}')
    return result


def release_blockers(controls):
    blockers = []
    for control in controls:
        for layer in ('engine', 'skin'):
            coverage = control[layer]
            if coverage['status'] != 'verified' or not coverage.get('evidence'):
                blockers.append({'control': control['id'], 'layer': layer, 'status': coverage['status']})
    return blockers


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', required=True, type=Path)
    parser.add_argument('--coverage', type=Path)
    parser.add_argument('--output', required=True, type=Path)
    parser.add_argument('--require-complete', action='store_true', help='fail unless every listed control has engine and skin evidence')
    args = parser.parse_args()
    source = args.source.read_bytes()
    evidence = json.loads(args.coverage.read_text()) if args.coverage else {}
    controls = inventory(source.decode('utf-8'), evidence)
    blockers = release_blockers(controls)
    report = {
        'format': 1,
        'reference': {
            'repository': 'https://github.com/dsp56300/gearmulator',
            'path': 'source/axel/osTIrusJucePlugin/parameterDescriptions_TI.json',
            'sha256': hashlib.sha256(source).hexdigest(),
            'scope': 'All descriptions in this reference, including aliases and non-public/system controls. Not proof that the reference covers every hardware behavior.',
        },
        'screen': {'width': 1280, 'height': 800, 'plugin_content': {'x': 0, 'y': 110, 'width': 1280, 'height': 628}},
        'summary': {
            'named_descriptions': len(controls),
            'distinct_addresses': len({(c['address']['page'], c['address']['index']) for c in controls}),
            'public_descriptions': sum(c['public'] for c in controls),
            'verified_engine_controls': sum(c['engine']['status'] == 'verified' and bool(c['engine'].get('evidence')) for c in controls),
            'verified_skin_controls': sum(c['skin']['status'] == 'verified' and bool(c['skin'].get('evidence')) for c in controls),
            'complete': not blockers,
        },
        'controls': controls,
        'release_blockers': blockers,
    }
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report['summary'], indent=2))
    if args.require_complete and blockers:
        raise SystemExit(2)


if __name__ == '__main__':
    main()
