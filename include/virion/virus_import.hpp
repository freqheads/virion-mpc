#pragma once
#include "patch.hpp"
#include "virus_sysex.hpp"
#include "virus_calibration.hpp"
#include "virus_performance.hpp"
#include "ti2_classic_controls.hpp"

namespace virion {
// TI EQ gain controls use quarter-dB steps and expand the final MIDI value
// to +16 dB. This maps imported controls only; native EQ keeps its wider range.
inline double virusEqGainDb(unsigned raw) {
    raw=std::min(raw,127u);
    return .25*(static_cast<int>(raw==127?128:raw)-64);
}
inline bool usesLegacyTIParameterLayout(const VirusSingle& source) {
    return source.parameterCount==512 && (source.parameters[0]==9 || source.parameters[0]==10);
}

// Partial parameter view for TI2 playback, not a complete firmware preset upgrade.
// Preset layout versions9/10 store unison at97..100; the TI layout uses504..507.
// Keep the source version and caller payload intact for lossless SysEx export.
inline VirusSingle unisonParameterView(VirusSingle source) {
    if(usesLegacyTIParameterLayout(source))
        for(unsigned i=0;i<4;++i)source.parameters[504+i]=source.parameters[97+i];
    return source;
}
struct VirusImport {
    VirusSingle source; // Retain every original parameter for lossless SysEx export.
    Patch patch;
    double tempo = 120.0;
    std::vector<std::string> warnings;
    std::vector<std::size_t> unmappedParameters;
    VirusPerformance performance;
};

// Musical approximations, not recovered Virus DSP transfer functions.
inline VirusImport importVirusSingle(const VirusSingle& original) {
    VirusImport result; result.source = original;
    const auto source = unisonParameterView(original);
    auto& patch = result.patch;
    std::array<bool, 512> mapped{};
    const bool legacyLayout=usesLegacyTIParameterLayout(original);
    if(legacyLayout)for(unsigned i:{97u,98u,99u})mapped[i]=true;
    // Legacy field100 is retained but remains unmapped: LFO-phase behavior is not ported.
    const auto get = [&](std::size_t offset) -> unsigned {
        if (offset >= source.parameterCount || offset >= source.parameters.size()) return 0;
        mapped[offset] = true; return source.parameters[offset];
    };
    const auto warn = [&](const std::string& message) { result.warnings.push_back(message); };
    if(legacyLayout)warn("Legacy v9/v10 unison parameter locations normalized; full firmware preset migration and LFO phase remain unimplemented.");
    warn("Approximate playback: native Virion algorithms and scales do not reproduce the Virus TI DSP.");
    warn("Only the documented subset is mapped; unhandled parameters remain in the retained SysEx source.");
    if(source.parameterCount==512) {
        result.performance.present = true;
        constexpr std::array<std::size_t,3> destinations{{190,191,284}};
        for(std::size_t i=0;i<destinations.size();++i) {
            const auto name = get(179+i), target = get(destinations[i]);
            patch.tiModulation.softNames[i] = name;
            patch.tiModulation.softDestinations[i] = target;
            result.performance.softKnobs[i] = {std::uint8_t(name), std::uint8_t(target)};
        }
        patch.ti2PanRaw=static_cast<uint8_t>(get(10));patch.ti2UnisonSpreadRaw=static_cast<uint8_t>(get(506));
        patch.ti2PitchControls=true;patch.ti2TransposeRaw=static_cast<uint8_t>(get(93));patch.ti2FineRaw=static_cast<uint8_t>(get(26));patch.ti2UnisonDetuneRaw=static_cast<uint8_t>(get(505));patch.ti2OscInitPhase=static_cast<uint8_t>(get(163));
        patch.ti2CoarseRaw={static_cast<uint8_t>(get(20)),static_cast<uint8_t>(get(25))};
        patch.ti2KeyfollowRaw={static_cast<uint8_t>(get(21)),static_cast<uint8_t>(get(31))};
        // A fixed TI initialization phase does not request the native synth's
        // golden-angle decorrelation. Keep its lanes coherent and use the
        // recovered unison sum/pan law. Free-phase allocation stays separate.
        if(patch.ti2OscInitPhase!=0) {
            patch.unisonPhaseSpread=0;
            patch.ti2UnisonMix=true;
        }
        patch.ti2ClassicPulseWidth=true;patch.ti2WaveBootstrap=true;patch.ti2OutputHighpass=true;patch.ti2OscillatorMix=true;patch.ti2ClassicSourceGain=true;
        patch.ti2AmplitudeVelocity=true;patch.ti2AmplitudeVelocityDepth=static_cast<std::uint8_t>(get(188));
        patch.ti2LevelCalibration=(source.parameters[286]>=1&&source.parameters[286]<=7)||(source.parameters[291]>=1&&source.parameters[291]<=7);
        if(patch.ti2LevelCalibration)warn("Original-resource oscillator playback uses a shared level calibration relative to the classic volume scale; the full firmware gain chain is not reconstructed.");
    }
    if(source.parameterCount==512&&((source.parameters[286]>=2&&source.parameters[286]<=7)||(source.parameters[291]>=2&&source.parameters[291]<=7))) {
        patch.ti2WavePhase=true;patch.ti2WaveFmAmount=static_cast<uint8_t>(get(27));
        patch.ti2WaveFmMode=static_cast<uint8_t>(std::min(get(162),1u));patch.ti2OscInitPhase=static_cast<uint8_t>(get(163));
    }
    const auto normal = [](unsigned value) { return value / 127.0; };
    const auto bipolar = [](unsigned value) { return (static_cast<double>(value) - 64.0) / 64.0; };
    const auto seconds = [&](unsigned value) { return (std::exp2(14.0 * normal(value)) - 1.0) * 0.001; };
    const auto cutoff = [&](unsigned value) { return 20.0 * std::exp2(10.0 * normal(value)); };
    const auto envelope = [&](std::size_t offset) {
        return EnvelopeSettings{seconds(get(offset)), seconds(get(offset+1)), normal(get(offset+2)), seconds(get(offset+4))};
    };
    const auto oscillator = [&](std::size_t index, std::size_t shapeOffset, std::size_t waveOffset, std::size_t modeOffset) {
        const auto mode = source.parameterCount == 512 ? get(modeOffset) : 0;
        const auto shape = get(shapeOffset);
        const auto wave = get(waveOffset);
        if (mode>=2&&mode<=7) {
            if(mode>=4) {
                patch.ti2GrainMode[index]=static_cast<std::uint8_t>(mode);
                patch.ti2GrainSpread[index]=static_cast<std::uint8_t>(get(index==0?293:313));
                patch.ti2GrainShift[index]=static_cast<std::uint8_t>(get(index==0?298:318));
                patch.ti2GrainDetune[index]=static_cast<std::uint8_t>(get(index==0?299:319));
                warn("Grain/formant playback uses native TI2 ratio, phase and window kernels with version-5 oscillator resources; modulation, tuning, initialization and full-patch parity remain under validation. Portable resources use an approximate wavetable fallback.");
            }
            if(mode==3) {
                patch.ti2WavePWM[index]=true;
                patch.ti2WavePWMWidth[index]=static_cast<std::uint8_t>(get(index==0?18:23));
                patch.ti2WavePWMDetune[index]=static_cast<std::uint8_t>(get(index==0?299:319));
                warn("Wave PWM uses native TI2 phase-offset/drift and wavetable kernels with original resources; modulation and voice timing remain uncalibrated. Portable resources retain an approximate two-read fallback.");
            }
            patch.wavetableIds[index] = static_cast<std::uint8_t>(std::min(wave,99u));
            patch.wavetablePositions[index] = normal(shape);
            patch.wavetableSharpness[index] = static_cast<std::uint8_t>(get(index == 0 ? 300 : 320));
            patch.wavetableInterpolation[index] = patch.wavetableSharpness[index] < 127;
            warn("Wavetable playback requires local wave resources; native TI2 lookup kernels require the decoded TI2 resource.");
            return Waveform::wavetable;
        }
        if(mode==1) {
            patch.ti2HyperSaw[index]=true;patch.hyperDensity[index]=static_cast<std::uint8_t>(shape);
            patch.hyperSpread[index]=static_cast<std::uint8_t>(get(index==0?18:23));
            patch.hyperSync[index]=index==1?static_cast<uint8_t>(get(27)):0;
            warn("HyperSaw requires native TI2 oscillator resources; without them the earlier saw approximation remains. Sync, sub and transitions remain unverified.");
            return Waveform::saw;
        }
        if (mode != 0) {
            warn("Unsupported oscillator mode " + std::to_string(mode) + " (HyperSaw/Wave PWM/grain/formant); using saw fallback.");
            return Waveform::saw;
        }
        patch.classicWaveIds[index] = static_cast<std::uint8_t>(std::min(wave,63u));
        patch.classicShapes[index] = normal(shape);
        // Exact endpoints need no sampled resource. Morphs retain the selected
        // spectral wave instead of snapping to the nearest analytic waveform.
        if (shape == 64) return Waveform::saw;
        if (shape == 127) return Waveform::pulse;
        if (shape == 0 && wave == 0) return Waveform::sine;
        warn("Classic spectral/shape playback uses the native morph; TI phase/gain behavior remains uncalibrated.");
        return Waveform::classic;
    };
    patch.oscillator1 = oscillator(0,17,19,286); patch.oscillator2 = oscillator(1,22,24,291);
    patch.oscillatorMix = normal(get(33));
    patch.pulseWidth = patch.ti2ClassicPulseWidth?ti2::classicPulseDuty(get(18)):0.5+0.45*normal(get(18));
    patch.pulseWidth2 = patch.ti2ClassicPulseWidth?ti2::classicPulseDuty(get(23)):0.5+0.45*normal(get(23));
    const double transpose = static_cast<double>(get(93)) - 64.0;
    patch.oscillator1Semitones = static_cast<double>(get(20)) - 64.0 + transpose;
    patch.oscillator2Semitones = static_cast<double>(get(25)) - 64.0 + transpose;
    patch.detuneCents = 100.0 * normal(get(26));
    patch.subLevel = normal(get(34)); patch.noiseLevel = normal(get(37));
    patch.subWaveform = get(35) ? SubWaveform::triangle : SubWaveform::square;
    patch.oscillatorSectionGain = get(36)/64.0; // TI raw 64 is the neutral section-volume setting.
    const auto sync = get(28);
    if (sync && (source.parameterCount != 512 || source.parameters[291] != 1)) {
        patch.oscillatorSync = true;
        warn("Hard sync uses native fractional reset correction; TI discontinuity/phase behavior remains uncalibrated.");
    }
    const auto third = get(169);
    if (third) {
        patch.oscillator3Level = normal(get(170));
        patch.oscillator3Semitones = static_cast<double>(get(171))-64.0+transpose;
        patch.oscillator3DetuneCents = -100.0*normal(get(172));
        switch(third) {
        case 1:
            patch.oscillator3 = patch.oscillator2;
            patch.classicWaveIds[2] = patch.classicWaveIds[1];patch.classicShapes[2] = patch.classicShapes[1];
            patch.wavetableIds[2] = patch.wavetableIds[1];patch.wavetablePositions[2] = patch.wavetablePositions[1];
            patch.wavetableInterpolation[2] = patch.wavetableInterpolation[1];
            patch.wavetableSharpness[2] = patch.wavetableSharpness[1];
            patch.ti2HyperSaw[2] = patch.ti2HyperSaw[1];
            patch.hyperSync[2] = patch.hyperSync[1];
            patch.ti2GrainMode[2]=patch.ti2GrainMode[1];patch.ti2GrainSpread[2]=patch.ti2GrainSpread[1];patch.ti2GrainShift[2]=patch.ti2GrainShift[1];patch.ti2GrainDetune[2]=patch.ti2GrainDetune[1];
            patch.ti2WavePWM[2]=patch.ti2WavePWM[1];patch.ti2WavePWMWidth[2]=patch.ti2WavePWMWidth[1];patch.ti2WavePWMDetune[2]=patch.ti2WavePWMDetune[1];
            patch.hyperDensity[2] = patch.hyperDensity[1];patch.hyperSpread[2] = patch.hyperSpread[1];
            warn("Oscillator 3 Slave copies oscillator 2's waveform; TI slave tuning/phase coupling remains uncalibrated.");
            break;
        case 2: patch.oscillator3 = Waveform::saw;break;
        case 3: patch.oscillator3 = Waveform::pulse;break;
        case 4: patch.oscillator3 = Waveform::sine;break;
        case 5: patch.oscillator3 = Waveform::classic;patch.classicWaveIds[2]=1;break;
        default:
            patch.oscillator3 = Waveform::classic;
            patch.classicWaveIds[2] = static_cast<std::uint8_t>(std::min(third-4,63u));break;
        }
    }
    patch.pan = bipolar(get(10)); patch.gain = virusPatchVolume(get(91));
    patch.amplitudeVelocityAmount = bipolar(get(188));
    if(patch.amplitudeVelocityAmount!=0) warn("TI2 amplitude-velocity controls use the recovered native lookup law when version-3 envelope tables are installed; portable playback retains the linear approximation.");
    patch.ti2Amplitude=true;
    for(std::size_t i=0;i<5;++i)patch.ti2AmplitudeControls[i]=static_cast<std::uint8_t>(get(59+i));
    warn("TI2 amplitude controls retained; installing the private envelope resource enables recovered native amplitude stages (full voice matching remains unverified).");
    patch.amplitude = envelope(59); patch.filterEnvelope = envelope(54);
    patch.ti2FilterEnvelope=true;
    for(const unsigned stage:{0u,1u,2u,4u})patch.ti2FilterEnvelopeControls[stage]=static_cast<std::uint8_t>(get(54+stage));
    warn("TI2 filter envelope controls retained. The recovered filter envelope uses the private envelope resource.");
    patch.cutoffHz = cutoff(get(40));
    const unsigned cutoff2Value = get(41);
    patch.cutoff2Hz = get(160) ? patch.cutoffHz * std::exp2((static_cast<double>(cutoff2Value) - 64.0) / 12.0) : cutoff(cutoff2Value);
    patch.resonanceQ = 0.5 + 9.5 * std::pow(normal(get(42)), 2);
    patch.resonance2Q = 0.5 + 9.5 * std::pow(normal(get(43)), 2);
    const unsigned routing = get(53);
    patch.ti2Serial6=routing==1;
    // Analog1..4 skip the separate classic voice-saturation dispatcher.
    // Its stored selector must not change Filter2's backend. The ladder's
    // own raw36 drive remains active and is retained independently below.
    const bool analogSaturationBypass=source.parameters[51]>=4 && source.parameters[51]<8;
    patch.ti2ClassicFilters=source.parameters[51]<8 && source.parameters[52]<4 && routing<3 &&
        (source.parameters[49]==0 || analogSaturationBypass);
    patch.ti2ParallelMix=routing==2 && source.parameters[51]<4 && source.parameters[52]<4;
    patch.filterRouting = routing==3?FilterRouting::split:routing==2?FilterRouting::parallel:routing==1?FilterRouting::serial6:FilterRouting::serial;
    patch.filterBalance = normal(get(48));
    if (routing == 3) warn("Split routing is approximated by parallel filters without oscillator/channel separation.");
    if (routing > 3) warn("Unknown filter routing; using parallel fallback.");
    patch.analogDriveRaw=static_cast<std::uint8_t>(get(36));
    const auto filter = [&](unsigned mode, bool first) {
        if(first && mode>=4) {
            if(mode>7)warn("Unknown filter-1 mode clamped to Analog 4 Pole as in the TI2 descriptor table.");
            warn("Analog ladder modes require the private version 2 native filter resource; complete voice matching remains unverified.");
            return static_cast<FilterMode>(unsigned(FilterMode::analog1)+std::min(mode-4,3u));
        }
        if(!first && mode>3){warn("Unknown filter-2 mode clamped to band stop.");mode=3;}
        switch (mode) {
        case 1: return first && routing == 1 ? FilterMode::highpass24 : FilterMode::highpass12;
        case 2: return FilterMode::bandpass;
        case 3: return FilterMode::notch;
        default: return first && routing == 1 ? FilterMode::lowpass24 : FilterMode::lowpass12;
        }
    };
    patch.filter1Mode = filter(get(51), true); patch.filter2Mode = filter(get(52), false);
    if (routing < 2) warn("Serial filter balance/crossfeed behavior is not reproduced.");

    std::size_t slots = 0;
    const auto route = [&](ModSource from, ModDestination to, double amount) {
        if (amount == 0.0 || from == ModSource::none) return;
        if (slots == patch.modulation.size()) { warn("Native modulation-slot capacity exceeded; route retained only in source."); return; }
        patch.modulation[slots++] = {from, to, amount};
    };
    patch.filter1EnvelopeOctaves=8*normal(get(44));patch.filter2EnvelopeOctaves=8*normal(get(45));
    patch.filter1EnvelopePositive=get(158)!=0;patch.filter2EnvelopePositive=get(159)!=0;
    patch.filter1KeyTracking=2*bipolar(get(46));patch.filter2KeyTracking=2*bipolar(get(47));
    patch.filterKeytrackBase=static_cast<std::uint8_t>(get(161));
    patch.filterCutoffLink=get(160)!=0;patch.filter2OffsetSemitones=double(cutoff2Value)-64;
    patch.filter1VelocityEnvelope=bipolar(get(182));patch.filter2VelocityEnvelope=bipolar(get(183));
    patch.filter1VelocityResonance=bipolar(get(184));patch.filter2VelocityResonance=bipolar(get(185));
    patch.filterEnvelopeSlope=static_cast<std::uint8_t>(get(57));patch.filterSaturation=static_cast<std::uint8_t>(std::min(get(49),14u));
    // Firmware relocates the old Ring Mod field. Enable it where the
    // independent wet mixer has a supported filter path.
    patch.ringModLevel = normal(get(legacyLayout && independentTI2RingMix(patch) ? 38 : 50));
    if(patch.filterSaturation) {
        if(analogSaturationBypass && patch.ti2ClassicFilters)
            warn("Analog filters bypass the separate voice-saturation selector; their own ladder drive remains active.");
        else warn("Voice saturation selection is retained but not implemented by the native filter path.");
    }
    warn("Per-filter envelope, keyfollow and velocity controls use native musical approximations, not calibrated TI transfer laws.");

    constexpr std::array<double, 22> beats{{0, 0.0625, 0.125, 0.25, 0.5, 1, 2, 0.1875,
        0.375, 0.75, 1.5, 1.0/6, 1.0/3, 2.0/3, 4.0/3, 8.0/3, 3, 4, 8, 16, 32, 64}};
    result.tempo = 63.0 + get(144);
    auto& arp = patch.arpeggiator;
    // TI firmware upgrades older dumps by copying B:1 to B:15. In v11 and
    // later the stored B:15 is authoritative, including an explicit Off.
    const bool modernArpMode = source.parameterCount == 512 && source.parameters[0] >= 11;
    arp.mode = static_cast<ArpMode>(std::min(get(modernArpMode ? 143 : 129), 7u));
    arp.pattern = static_cast<std::uint8_t>(get(130));
    arp.octaves = static_cast<std::uint8_t>((get(131)&3)+1);arp.hold = get(132)!=0;
    arp.noteLength = static_cast<std::uint8_t>(get(133));arp.swing = static_cast<std::uint8_t>(get(134));
    arp.clock = static_cast<std::uint8_t>(get(145));arp.tempo = result.tempo;arp.tempoSync=false;
    if(source.parameterCount==512) {
        arp.userLength = static_cast<std::uint8_t>(std::min(get(383),31u)+1);
        for(std::size_t i=0;i<32;++i)
            arp.steps[i] = {static_cast<std::uint8_t>(get(384+3*i)),static_cast<std::uint8_t>(get(385+3*i)),(get(386+3*i)&1)!=0};
    }
    if(arp.mode!=ArpMode::off && arp.pattern) warn("Factory arpeggio requires the local TI pattern library.");
    if(arp.mode==ArpMode::matrix) warn("Arp>Matrix transfer function remains uncalibrated.");
    const auto rawDepth = [&](unsigned offset) {
        return static_cast<std::int8_t>(int(get(offset)) - 64);
    };
    patch.keyMode = KeyMode(std::min(get(94),5u));
    auto& ti = patch.tiModulation;
    ti.portamento = get(5);
    ti.enabled = source.parameterCount == 512;
    if (ti.enabled) {
        ti.noiseColor = get(39); ti.bendUp = get(154); ti.bendDown = get(155);
        ti.classicFmSource = std::min(get(162),6u);
        ti.classicFmAmount = get(27); ti.filterFmDepth = rawDepth(30); ti.velocityFmDepth = rawDepth(178);
        ti.punch = get(164);
    }
    for (unsigned i = 0; i < 2; ++i) {
        const unsigned offset = i == 0 ? 67 : 79;
        auto& lfo = patch.lfos[i]; lfo.rateHz = 0.01 * std::pow(4000.0, normal(get(offset)));
        const auto shape = get(offset + 1);
        lfo.waveform = shape <= 4 ? LfoWave(shape) : LfoWave::sine;
        ti.lfos[i].extraWave = shape > 4 ? std::min(shape, 67u) - 4 : 0;
        const auto clock = get(146 + i);
        if (clock && clock < beats.size()) { lfo.tempoSync = true; lfo.beatsPerCycle = beats[clock]; }
        else if (clock) warn("Unknown LFO clock divider; using free rate.");
        if (ti.enabled) {
            ti.lfos[i].envelope = get(offset + 2) != 0;
            ti.lfos[i].mono = get(offset + 3) != 0;
            ti.lfos[i].contour = rawDepth(offset + 4);
            ti.lfos[i].keyFollow = get(offset + 5);
            ti.lfos[i].trigger = get(offset + 6);
            ti.lfos[i].destination = get(207 + i * 2);
            ti.lfos[i].amount = rawDepth(208 + i * 2);
        }
    }
    if (ti.enabled) {
        for (unsigned i = 0; i < 5; ++i) {
            ti.lfo1Depths[i] = rawDepth(74 + i);
            ti.lfo2Depths[i] = rawDepth(86 + i);
        }
        ti.lfo3Rate = .01 * std::pow(4000., normal(get(135)));
        ti.lfo3Wave = std::min(get(136), 67u);
        ti.lfos[2].mono = get(137) != 0;
        ti.lfos[2].keyFollow = get(138);
        ti.lfos[2].destination = std::min(get(139), 6u);
        ti.lfos[2].amount = get(140);
        ti.lfos[2].fade = get(141);
        const auto clock = get(149);
        if(clock && clock < beats.size()) { ti.lfo3Sync = true; ti.lfo3Beats = beats[clock]; }
    } else {
        route(ModSource::lfo1, ModDestination::pulseWidth, patch.ti2ClassicPulseWidth?ti2::classicPulseDepth(get(76)):0.45*bipolar(get(76)));
        route(ModSource::lfo2, ModDestination::cutoff1, 8.0*bipolar(get(88)));
        route(ModSource::lfo2, ModDestination::cutoff2, 8.0*bipolar(get(89)));
        route(ModSource::lfo2, ModDestination::pan, bipolar(get(90)));
        if(source.parameters[74] == source.parameters[75])
            route(ModSource::lfo1, ModDestination::pitch, 12.0*bipolar(get(74)));
    }

    if (!ti.enabled) {
        const auto matrixSource = [](unsigned from) {
            switch (from) {
            case 2: return ModSource::aftertouch;
            case 3: return ModSource::modWheel;
            case 19: return ModSource::amplitudeEnvelope;
            case 20: return ModSource::filterEnvelope;
            case 21: return ModSource::lfo1;
            case 22: return ModSource::lfo2;
            case 24: return ModSource::velocity;
            case 26: return ModSource::key;
            case 38: return ModSource::envelope1;
            case 39: return ModSource::envelope2;
            default: return ModSource::none;
            }
        };
        struct MatrixOffsets { std::size_t source; std::array<std::size_t,3> destinations; };
        constexpr std::array<MatrixOffsets,6> matrixOffsets{{
            {192,{{193,346,348}}}, {195,{{196,198,350}}}, {200,{{201,203,205}}},
            {231,{{232,352,354}}}, {234,{{235,356,358}}}, {237,{{238,360,362}}}
        }};
        const auto matrixTarget = [&](ModMatrixSlot& slot, std::size_t target, std::size_t sourceOffset, std::size_t destinationOffset) {
            const auto from = source.parameters[sourceOffset], to = source.parameters[destinationOffset];
            if (!to) return;
            const double amount = bipolar(source.parameters[destinationOffset+1]);
            ModDestination nativeDestination = ModDestination::none;
            double scale = 1.0;
            switch (to) {
            case 1: nativeDestination = ModDestination::amplitude; break;
            case 3: nativeDestination = ModDestination::pan; break;
            case 4: nativeDestination = ModDestination::pitch; scale = 48; break;
            case 20: nativeDestination = ModDestination::oscillatorMix; break;
            case 24: nativeDestination = ModDestination::cutoff1; scale = 8; break;
            case 25: nativeDestination = ModDestination::cutoff2; scale = 8; break;
            default: break;
            }
            if (nativeDestination != ModDestination::none) slot.targets[target] = {nativeDestination,amount*scale};
            if (from && amount!=0.0) {
                if (slot.source==ModSource::none || nativeDestination==ModDestination::none)
                    warn("Unsupported matrix source/destination " + std::to_string(from) + "/" + std::to_string(to));
                else mapped[sourceOffset] = mapped[destinationOffset] = mapped[destinationOffset+1] = true;
            }
        };
        for (std::size_t i=0;i<matrixOffsets.size();++i) {
            const auto& offsets=matrixOffsets[i];
            auto& slot=patch.modulationMatrix[i];
            slot.source=matrixSource(source.parameters[offsets.source]);
            const auto targets=tiMatrixOriginalTargetCounts[i];
            for (std::size_t n=0;n<targets;++n) matrixTarget(slot,n,offsets.source,offsets.destinations[n]);
        }
    } else {
        // Retain route addresses for older project chunks that predate the raw matrix.
        std::size_t legacySlots = 0;
        for (unsigned offset : {76u,88u,89u,90u}) legacySlots += source.parameters[offset] != 64;
        legacySlots += source.parameters[74] == source.parameters[75] && source.parameters[74] != 64;
        struct MatrixRoute {
            std::size_t sourceOffset, destinationOffset, amountOffset;
            std::size_t slot, leg;
        };
        // Visit the original routes before the TI extensions, in wire-page order.
        constexpr std::array<MatrixRoute,18> rows{{
            {192,193,194,0,0}, {195,196,197,1,0}, {195,198,199,1,1},
            {200,201,202,2,0}, {200,203,204,2,1}, {200,205,206,2,2},
            {231,232,233,3,0}, {234,235,236,4,0}, {237,238,239,5,0},
            {192,346,347,0,1}, {192,348,349,0,2}, {195,350,351,1,2},
            {231,352,353,3,1}, {231,354,355,3,2}, {234,356,357,4,1},
            {234,358,359,4,2}, {237,360,361,5,1}, {237,362,363,5,2}
        }};
        for (const auto& row : rows) {
            const auto [sourceOffset,destinationOffset,amountOffset,slot,leg] = row;
            auto& group = ti.slots[slot];
            group.source = get(sourceOffset);
            group.destinations[leg] = get(destinationOffset);
            group.amounts[leg] = rawDepth(amountOffset);
            auto& originalSlot = result.performance.matrix[slot];
            originalSlot.source = group.source;
            auto& originalLeg = originalSlot.legs[leg];
            originalLeg.destination = group.destinations[leg];
            originalLeg.amount = source.parameters[amountOffset];
            if (originalLeg.amount != 64 && originalLeg.destination && virusMatrixDestination(originalLeg.destination) &&
                virusMatrixSource(originalSlot.source) != ModSource::none)
                originalLeg.nativeRoute = static_cast<std::int8_t>(legacySlots++);
        }
        patch.modulationEnvelopes[0] = envelope(336); patch.modulationEnvelopes[1] = envelope(341);
        result.performance.nativeRouteCount = static_cast<std::uint8_t>(legacySlots);
    }

    auto& fx = patch.effects;
    fx.chorusMix = normal(get(105)); fx.chorusRateHz = 0.01 * std::pow(1000.0, normal(get(106)));
    fx.chorusDepthMs = 8.0 * normal(get(107));
    if (fx.chorusMix > 0.0 && source.parameters[103] != 0) warn("Non-classic chorus type is approximated by native chorus.");
    // Off is an execution gate, not a destructive edit of the retained Send.
    // Tape families also have their own type rather than the Classic Mode.
    fx.delayMix = normal(get(113));
    fx.delaySeconds = std::max(0.001, 0.6936 * normal(get(114))); fx.delayFeedback = 0.95 * normal(get(115));
    const auto delayClock = get(148);
    if (delayClock && delayClock < 17) { fx.delaySync = true; fx.delayBeats = beats[delayClock]; }
    else if (delayClock) warn("Unsupported delay clock divider; using free delay time.");
    if (fx.delayMix > 0.0) warn("Virus delay routing, ratios, color and send law are approximated by native ping-pong delay.");
    fx.drive = 1.0 + 19.0 * normal(get(229));
    fx.distortionMix = source.parameterCount == 512 ? normal(get(328)) : 1.0;
    if (get(228)) {
        warn("Virus distortion playback uses native approximations.");
    }
    if (source.parameterCount == 512) {
        fx.reverbMix = normal(get(258));
        fx.reverbSize = normal(get(260)); fx.reverbDamping = 0.95 * normal(get(261));
        if (fx.reverbMix > 0.0) warn("Virus reverb type, predelay, feedback and send law are approximated by native reverb.");
        // OS 5.1.7.00's observed TI2 handler P:$05368F clamps to five,
        // then the allocator adds one. Independent raw5/6/7 reference renders
        // are byte-identical. Native-authored presets still support eight lanes.
        const auto unisonRaw = get(504);
        const auto unison = std::min(unisonRaw,5u);
        patch.unison = static_cast<UnisonCount>(unison+1);
        if(unisonRaw>5) warn("TI2 OS 5.1.7 reference unison path clamps this setting to six lanes; other firmware profiles are unvalidated.");
        patch.unisonDetuneCents = 100.0*normal(get(505));patch.unisonStereoSpread = normal(get(506));
        if(unison) warn(patch.ti2UnisonMix?
            "Fixed-phase unison uses coherent lane starts and the recovered sum/pan/taper law; complete tuning and voice parity remain unvalidated.":
            "Free-phase unison uses native detune/pan distributions; TI allocation and LFO-phase offsets remain uncalibrated.");
        if (source.parameters[508] || source.parameters[510]) warn("External input/Atomizer modes are not synthesized.");
    }
    // Preserve the established render path until Expanded Effects is enabled.
    // These physical mappings are native approximations, not recovered TI laws.
    // v9/v10 store the old Classic chorus ordinal zero. The firmware upgrade
    // moves it to modern Classic (one); v11/v12 zero remains actual Off.
    // Keep the original source bytes and modern user-selected Off intact.
    fx.chorusType=static_cast<std::uint8_t>(usesLegacyTIParameterLayout(source)&&get(103)==0?1:std::min(get(103),6u));
    fx.chorusSecondaryMix=normal(get(104));fx.chorusDelayMs=.05+39.95*normal(get(108));
    fx.chorusFeedback=.95*bipolar(get(109));fx.chorusBalance=bipolar(source.parameters[109]);
    fx.chorusWaveform=static_cast<std::uint8_t>(std::min(get(110),5u));fx.chorusCrossoverHz=cutoff(get(111));
    fx.phaserStages=static_cast<std::uint8_t>(std::min(get(212),5u)+1);fx.phaserMix=normal(get(213));
    fx.phaserRateHz=.01*std::pow(2000.,normal(get(214)));fx.phaserDepth=normal(get(215));
    fx.phaserFrequencyHz=cutoff(get(216));fx.phaserFeedback=.95*bipolar(get(217));fx.phaserSpread=normal(get(218));
    fx.eqLowFrequencyHz=20*std::pow(100.,normal(get(173)));fx.eqHighFrequencyHz=1000*std::pow(20.,normal(get(174)));
    fx.eqMidGainDb=virusEqGainDb(get(220));fx.eqMidFrequencyHz=cutoff(get(221));fx.eqMidQ=.1*std::pow(120.,normal(get(222)));
    fx.eqLowGainDb=virusEqGainDb(get(223));fx.eqHighGainDb=virusEqGainDb(get(224));
    fx.characterAmount=normal(get(225));fx.characterTuneHz=20*std::pow(50.,normal(get(226)));
    fx.distortionType=static_cast<std::uint8_t>(std::min(get(228),25u));
    fx.delayMode=static_cast<std::uint8_t>(get(112)<=22?source.parameters[112]:1);
    fx.delayModRateHz=.01*std::pow(2000.,normal(get(116)));fx.delayModDepthMs=50*normal(get(117));
    fx.delayWaveform=static_cast<std::uint8_t>(std::min(get(118),5u));fx.delayColor=bipolar(get(119));
    if(source.parameterCount==512) {
        fx.reverbMode=static_cast<std::uint8_t>(std::min(get(257),3u));fx.reverbType=static_cast<std::uint8_t>(std::min(get(259),3u));
        fx.reverbColor=bipolar(get(262));fx.reverbPredelayMs=500*normal(get(263));
        const auto clock=get(264);fx.reverbSync=clock>0&&clock<17;if(fx.reverbSync)fx.reverbBeats=std::clamp(beats[clock],.0625,4.);
        fx.reverbFeedback=.95*bipolar(get(265));fx.delayType=static_cast<std::uint8_t>(std::min(get(266),3u));
        fx.tapeRatio=static_cast<std::uint8_t>(std::min(get(268),6u));
        fx.tapeLeftClock=static_cast<std::uint8_t>(std::min(get(269),8u));fx.tapeRightClock=static_cast<std::uint8_t>(std::min(get(270),8u));
        fx.delayBandwidthHz=cutoff(get(273));fx.filterBankType=static_cast<std::uint8_t>(std::min(get(275),11u));
        fx.filterBankMix=normal(get(276));const auto frequency=get(277);
        fx.filterBankFrequencyHz=cutoff(frequency);fx.frequencyShiftHz=20000*bipolar(frequency);fx.combNote=96*normal(frequency);fx.vowelMorph=normal(frequency);
        fx.filterBankStereoPhase=180*bipolar(get(278));fx.filterBankShapeL=bipolar(get(279));fx.filterBankShapeR=bipolar(get(280));
        // XFade raw279 is shared Filter Type; raw280 Shape R belongs to Frequency Shifter.
        if(fx.filterBankType>=5 && fx.filterBankType<=8)fx.filterBankShapeR=fx.filterBankShapeL;
        fx.filterBankSlope=normal(source.parameters[280]);fx.filterBankResonanceQ=.5+19.5*normal(get(281));
        fx.characterType=static_cast<std::uint8_t>(std::min(get(282),8u));
        fx.distortionTreble=normal(get(326));fx.distortionHighCutHz=cutoff(get(327));
        fx.distortionQuality=static_cast<std::uint8_t>(1+std::min(get(329),3u));fx.distortionTone=bipolar(get(330));
        fx.atomizerMode=static_cast<std::uint8_t>(std::min(get(510),16u));
    }
    if(source.parameters[27])warn(patch.ti2WavePhase?
        "Native wavetable FM requires original TI2 wave/oscillator resources; source mixing and upstream modulation remain under validation.":
        "Classic FM uses a native depth approximation for internal sources on the TI modulation path.");
    if (source.parameters[94] > 5) warn("Unknown key mode; using Hold.");
    if (source.parameters[49]) warn("Per-filter saturation is retained but not synthesized.");
    for (std::size_t i = 240; i < 250; ++i) mapped[i] = true;
    for (std::size_t i = 0; i < std::min(source.parameterCount, source.parameters.size()); ++i)
        if (!mapped[i]) result.unmappedParameters.push_back(i);
    patch = sanitized(patch, 192000.0); return result;
}
} // namespace virion
