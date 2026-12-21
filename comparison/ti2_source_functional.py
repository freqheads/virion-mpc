"""TI2 source measurements, separate from exact-word and raw offset-zero tests.

The broad-band peak below is a dominant component, not necessarily the
fundamental. TI2 grains and formants can move that component independently of
pitch. Callers retain declared-note/pitch-control and source-phase evidence.
These measurements do not define automatic functional acceptance thresholds.
"""
import numpy as np

from dsp_lab.metrics import band_energy_db, db, harmonic_levels, rms


def measure_source(audio, sample_rate, *, start_frame, stop_frame,
                   search_band=(20, 20000), peak_window=16384, peak_hop=8192):
    """Measure the declared TI2 steady region without altering its samples.

    Requires the optional DSP Lab functional-metrics research revision.
    All levels are absolute. Harmonic projections are about each signal's
    measured dominant component, not pitch estimates or fitted corrections.
    """
    try:
        from dsp_lab.metrics import spectral_peak, spectral_peak_track
    except ImportError as error:
        raise RuntimeError('Install the explicitly recorded DSP Lab functional-metrics research wheel') from error
    values=np.asarray(audio)
    if (values.ndim!=2 or values.shape[1]!=2 or not np.isfinite(values).all()
            or not 0<=start_frame<stop_frame<=len(values)):
        raise ValueError('Expected finite stereo audio and a complete declared region')
    selected=values[start_frame:stop_frame]
    low,high=search_band
    peak=spectral_peak(selected,sample_rate,low,high)
    track=spectral_peak_track(selected,sample_rate,low,high,
                              window_frames=peak_window,hop_frames=peak_hop)
    level=rms(selected,dtype=np.float64)
    frequencies=[row['frequency_hz'] for row in track if row['frequency_hz'] is not None]
    edges=[0,100,500,2000,5000,10000,20000,sample_rate/2+1]
    if sample_rate!=48000:
        raise ValueError('This TI2 source policy is qualified at 48 kHz only')
    bands=band_energy_db(selected,sample_rate,edges,nperseg=4096,noverlap=2048,power_floor=1e-24)
    frequency=peak['frequency_hz']
    return dict(region=[start_frame,stop_frame],rms_dbfs=db(level),silent=level<1e-12,
                peak_abs=float(np.max(np.abs(selected))),dominant_component=peak,
                dominant_track_hz=[row['frequency_hz'] for row in track],
                dominant_track_edge=[row['edge_peak'] for row in track],
                dominant_track_range_hz=float(max(frequencies)-min(frequencies)) if frequencies else None,
                dominant_relative_harmonics_dbfs=harmonic_levels(selected,frequency,sample_rate,max_harmonics=10) if frequency else [],
                band_edges_hz=edges,mean_window_band_db=np.mean(bands,axis=-1).tolist(),
                scope='Measurements only; dominant component is not necessarily f0; no audio alignment/normalization or fitted corrections')


def compare_sources(reference,candidate,sample_rate,**settings):
    """Return both absolute measurements and explicitly labelled differences."""
    if np.shape(reference)!=np.shape(candidate):
        raise ValueError('Source audio geometry differs')
    a=measure_source(reference,sample_rate,**settings)
    b=measure_source(candidate,sample_rate,**settings)
    frequency_a=a['dominant_component']['frequency_hz']
    frequency_b=b['dominant_component']['frequency_hz']
    start,stop=settings['start_frame'],settings['stop_frame']
    return dict(reference=a,native=b,level_delta_db=b['rms_dbfs']-a['rms_dbfs'],
                dominant_component_delta_cents=float(1200*np.log2(frequency_b/frequency_a)) if frequency_a and frequency_b else None,
                functional_acceptance='requires generator behavior and causal evidence; no numerical pass/fail inferred',
                # Preserve the historical full-input field while making its
                # scope explicit beside the new declared-region comparison.
                raw_sample_equality=bool(np.array_equal(reference,candidate)),
                raw_sample_equality_scope='entire supplied audio',
                region_sample_equality=bool(np.array_equal(reference[start:stop],candidate[start:stop])),
                region_sample_equality_range=[start,stop])
