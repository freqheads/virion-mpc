"""TI2 three-note component timing policy, using shared DSP Lab measurements.

A dominant component is not automatically a grain/formant fundamental. The
same reference-selected carrier is retained for both engines and every note;
no output alignment or per-window pitch recentering is performed.
"""
import statistics


def analyze(reference,native,sample_rate,regions,*,window_frames=8192,
            hop_frames=512,amplitude_floor=1e-9,search_band_hz=(10,20000),
            anchor_note_ordinal=1,carrier_hz_by_channel=None):
    from dsp_lab.metrics import phase_evolution,spectral_peak
    if (sample_rate!=48000 or reference.shape!=native.shape or
            len(reference.shape)!=2 or reference.shape[1]!=2 or len(regions)!=3 or
            type(anchor_note_ordinal) is not int or not 0<=anchor_note_ordinal<3 or
            (carrier_hz_by_channel is not None and len(carrier_hz_by_channel)!=2)):
        raise ValueError('Expected matched48k stereo and all three TI2 note regions')
    result=dict(regions=[list(pair)for pair in regions],channels=[],
        policy='Reference anchor-note component carrier fixed across engines/notes; paired contrasts reuse primary carriers; component support conditional, not established f0',
        carrier_anchor_note_ordinal=anchor_note_ordinal,
        objective='Consistent within-generator timing/phasing/periodicity; constant cross-engine phase offset is allowed',
        acceptance='Measurements and causal evidence, no automatic sonic threshold',
        normalization='none',alignment='none')
    first,last=regions[anchor_note_ordinal]
    for channel in (0,1):
        anchor=spectral_peak(reference[first:last],sample_rate,*search_band_hz,
                             channel=channel,amplitude_floor=amplitude_floor)
        carrier=anchor['frequency_hz'] if carrier_hz_by_channel is None else carrier_hz_by_channel[channel]
        record=dict(channel=channel,carrier_selection=anchor,
                    carrier_hz=carrier,anchor_note_ordinal=anchor_note_ordinal,
                    carrier_source='reference anchor-note region' if carrier_hz_by_channel is None else 'explicit paired-primary reference carriers',notes=[],
                    component_support_established=False)
        if carrier is None:
            record['status']='undefined reference component; no carrier or phase rates inferred'
            result['channels'].append(record)
            continue
        radius=min(.75*sample_rate/(2*hop_frames),carrier*.25,(sample_rate/2-carrier)*.25)
        band=(carrier-radius,carrier+radius)
        for ordinal,(start,stop)in enumerate(regions):
            note=dict(note_ordinal=ordinal,region=[start,stop])
            for name,audio in [('reference',reference),('native',native)]:
                projection=phase_evolution(audio,sample_rate,carrier_hz=carrier,
                    band_hz=band,window_frames=window_frames,hop_frames=hop_frames,
                    channel=channel,window='hann',amplitude_floor=amplitude_floor,
                    start_frame=start,stop_frame=stop)
                rates=[row['phase_rate_hz']for row in projection['rows'] if row['phase_rate_hz'] is not None]
                periods=[row['period_frames']for row in projection['rows'] if row['period_frames'] is not None]
                note[name]=dict(phase_evolution=projection,
                    dominant_component=spectral_peak(audio[start:stop],sample_rate,*search_band_hz,
                                                      channel=channel,amplitude_floor=amplitude_floor),
                    conditional_rate_summary_hz=dict(min=min(rates),median=statistics.median(rates),max=max(rates)) if rates else None,
                    conditional_period_summary_frames=dict(min=min(periods),median=statistics.median(periods),max=max(periods)) if periods else None,
                    valid_rate_rows=len(rates),undefined_rate_rows=len(projection['rows'])-len(rates))
            record['notes'].append(note)
        result['channels'].append(record)
    return result


def analyze_startup(reference,native,sample_rate,settings,*,carrier_hz_by_channel):
    """Apply round5's declared TI2 onset policy to the same unmodified WAVs.

    The first8192 frames after each of the three scheduled note-ons include
    residual processors and transport. These are event-relative descriptors,
    not a source-latency estimate or an automatic onset detector. Carriers
    must come from the corresponding primary released-history held analysis.
    """
    from dsp_lab.metrics import db,phase_evolution,rms
    onsets=[event[0]for event in settings['events']if event[1]=='note_on']
    if (sample_rate!=48000 or reference.shape!=native.shape or
            len(reference.shape)!=2 or reference.shape[1]!=2 or len(onsets)!=3 or
            len(reference)!=settings['frames'] or len(carrier_hz_by_channel)!=2 or
            any(type(on) is not int or on<0 or on+8192>len(reference)for on in onsets)):
        raise ValueError('Expected matched48k stereo and a complete TI2 three-note recipe')
    report=dict(policy='Round5 scheduled-onset descriptors; primary held carriers retained',
        region_frames=8192,phase_window_frames=2048,phase_hop_frames=128,
        energy_bin_frames=64,amplitude_floor=1e-9,energy_db_floor_amplitude=1e-12,
        sample_rate=sample_rate,
        alignment='none',normalization='none',latency_estimate=None,
        limitation='Includes residual filter/VCA/mixer/output and API timing; not pure generator latency',
        acceptance='Measurements only; no automatic onset threshold or sonic verdict',channels=[])
    for channel,carrier in enumerate(carrier_hz_by_channel):
        record=dict(channel=channel,carrier_hz=carrier,notes=[])
        for ordinal,on in enumerate(onsets):
            note=dict(note_ordinal=ordinal,scheduled_on_frame=on,region=[on,on+8192])
            for name,audio in [('reference',reference),('native',native)]:
                bins=[]
                for offset in range(0,8192,64):
                    level=float(rms(audio[on+offset:on+offset+64,channel]))
                    bins.append(dict(start_offset_frames=offset,stop_offset_frames=offset+64,
                                     rms=level,rms_dbfs=float(db(level))))
                projection=None
                if carrier is not None:
                    radius=min(.75*sample_rate/(2*128),carrier*.25,(sample_rate/2-carrier)*.25)
                    projection=phase_evolution(audio,sample_rate,carrier_hz=carrier,
                        band_hz=(carrier-radius,carrier+radius),window_frames=2048,
                        hop_frames=128,channel=channel,window='hann',amplitude_floor=1e-9,
                        start_frame=on,stop_frame=on+8192)
                note[name]=dict(energy_bins=bins,phase_evolution=projection,
                    phase_status='undefined primary reference component' if carrier is None else
                        'conditional component projection; support not established')
            record['notes'].append(note)
        report['channels'].append(record)
    return report
