"""C9 functional descriptors using the explicitly frozen DSP Lab research wheel."""
import argparse
from pathlib import Path
from dsp_lab.provenance import sha256, toolchain, write_json
from dsp_lab.waveform import read_wav
from ti2_phase_consistency import analyze
from ti2_source_functional import compare_sources
import source_filter_isolation as recipe


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--reference', type=Path, required=True)
    parser.add_argument('--native', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    rate, reference = read_wav(args.reference)
    other, native = read_wav(args.native)
    if rate != other or rate != recipe.RATE or len(reference) != recipe.FRAMES:
        raise ValueError('C9 geometry differs')
    phase = analyze(reference, native, rate, recipe.REGIONS)
    report = dict(
        scope='Functional measurements; constant phase offsets/random sequences allowed; no automatic sonic threshold',
        phase=phase,
        held_regions=[compare_sources(reference, native, rate,
                                      start_frame=start, stop_frame=stop)
                      for start, stop in recipe.REGIONS],
        limitations=[
            'A dominant spectral component is not necessarily a grain/formant fundamental',
            'The declared phase band is a support bound, not a bandpass filter; leakage/beating can invalidate interpretation',
            'Projection nulls are undefined, not zero; preserve channel/level/support and ordered phase rows',
            'Original filters can attenuate a carrier or change the dominant harmonic without changing source pitch',
        ],
        script_sha256=sha256(__file__), dsp_lab=toolchain(),
        inputs={str(args.reference):sha256(args.reference), str(args.native):sha256(args.native)})
    write_json(args.output, report)


if __name__ == '__main__':
    main()
