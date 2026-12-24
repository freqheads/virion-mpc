#pragma once
#include "patch.hpp"
#include "effects_common.hpp"
#include "extended_effects.hpp"
#include "ti2_distortion.hpp"

namespace virion {
// Original stereo algorithmic effects, not a model of Virus effects.
class Effects {
public:
    void prepare(double rate) {
        rate_ = bounded(rate, 8000.0, 192000.0, 48000.0);
        for (auto& line : chorus_) line.prepare(static_cast<std::size_t>(rate_ * 0.04) + 4);
        for (auto& line : delay_) line.prepare(static_cast<std::size_t>(rate_ * 2.0) + 4);
        for (std::size_t channel = 0; channel < 2; ++channel) {
            for (std::size_t i = 0; i < 4; ++i) {
                combLength_[channel][i] = std::round(rate_ * (combSeconds_[i] + channel * 0.00079));
                comb_[channel][i].prepare(static_cast<std::size_t>(combLength_[channel][i]) + 4);
            }
            for (std::size_t i = 0; i < 2; ++i) {
                allpassLength_[channel][i] = std::round(rate_ * (allpassSeconds_[i] + channel * 0.00031));
                allpass_[channel][i].prepare(static_cast<std::size_t>(allpassLength_[channel][i]) + 4);
            }
        }
        for (auto& value : controls_) value.prepare(rate_);
        extended_.prepare(rate_);
        tiDistortion_.prepare(rate_);
        matrixOffsets_ = {};
        setSettings(EffectsSettings{}, 120.0, true); reset();
    }
    void setSettings(EffectsSettings settings, double tempo = 120.0, bool immediate = false,
                     bool importedTI = false) {
        baseSettings_ = sanitized(settings);
        tempo_ = tempo;
        expanded_ = baseSettings_.expanded;
        tiDistortion_.configure(importedTI && !expanded_ ? baseSettings_.distortionType : 0u,
                                baseSettings_.distortionHighCutHz);
        const auto effective = modulatedSettings();
        extended_.setSettings(expanded_ || legacyModules_ ? effective : baseSettings_, tempo);
        setLegacyControls(effective, immediate);
    }
    static constexpr unsigned tiLegacyModuleForMatrixDestination(unsigned id) {
        if (id == 65 || id == 66) return chorusModule;
        if (id == 70 || id == 71 || id == 92) return delayModule;
        if (id >= 102 && id <= 107) return phaserModule;
        if (id >= 110 && id <= 112) return reverbModule;
        if (id >= 117 && id <= 119) return eqModule;
        if (id == 78 || id == 81 || id == 96) return filterBankModule;
        return 0;
    }
    static constexpr unsigned tiLegacyModuleForSoftDestination(unsigned id) {
        if (id == 25 || id == 26) return chorusModule;
        if (id == 30 || id == 31 || id == 84) return delayModule;
        if (id >= 94 && id <= 99) return phaserModule;
        if (id == 102 || id == 103) return reverbModule;
        if (id >= 112 && id <= 114) return eqModule;
        if (id == 88 || id == 127) return filterBankModule;
        return 0;
    }
    // Rebind before setSettings. The existing module states and all shared
    // delay/reverb histories survive changes to this mask.
    void setTILegacyModules(unsigned mask) { legacyModules_ = mask; }
    static constexpr bool supportsTIMatrixDestination(unsigned destination, bool expanded, unsigned legacyModules = 0) {
        if (tiLegacyModuleForMatrixDestination(destination) & legacyModules) return true;
        switch (destination) {
        case 62: case 63: case 64: case 67: case 68: case 69: case 72:
        case 95: case 108: case 109: case 127:
            return true;
        case 65: case 66: case 70: case 71: case 78: case 81: case 92: case 96:
        case 102: case 103: case 104: case 105: case 106: case 107:
        case 110: case 111: case 112: case 117: case 118: case 119:
            return expanded;
        default:
            return false;
        }
    }
    // Additive native-control coordinates keyed by TI destination ordinal.
    // Called at control rate; modulated settings are derived from the preset
    // each time, so an offset never feeds back into its own base value.
    void setTIMatrixModulation(const std::array<double, 128>& offsets) {
        bool changed = false;
        for (const auto id : matrixDestinations_) {
            const double value = bounded(offsets[id], -1.0, 1.0, 0.0);
            changed |= matrixOffsets_[id] != value && supportsTIMatrixDestination(id, expanded_, legacyModules_);
            matrixOffsets_[id] = value;
        }
        if (!changed) return;
        applyMatrixModulation(false);
    }
    void setPresets(const ti2::EffectPresets& value) { extended_.setPresets(value); }
    void setTI2SendCurve(const std::array<std::int32_t,33>* sustain,
                         bool legacy = true, bool expanded = true){
        extended_.setTI2SendCurve(sustain,expanded);
        legacyClassicDelaySend_=sustain!=nullptr && legacy;
        legacyDelayMix_=-1.0;
    }
    // clearDelayBuffers may be false only while every ring retains its
    // prepared/full-reset contents and cursor (no intervening process call).
    void reset(bool clearDelayBuffers = true) {
        bool hadModulation = false;
        for (const auto id : matrixDestinations_) {
            hadModulation |= matrixOffsets_[id] != 0.0 && supportsTIMatrixDestination(id, expanded_, legacyModules_);
            matrixOffsets_[id] = 0.0;
        }
        if (hadModulation) applyMatrixModulation(true);
        extended_.reset(clearDelayBuffers);
        tiDistortion_.reset();
        if(clearDelayBuffers) {
            for (auto& line : chorus_) line.reset();
            chorusHistorySafe_ = true;
            for (auto& line : delay_) line.reset();
            for (auto& channel : comb_) for (auto& line : channel) line.reset();
            for (auto& channel : allpass_) for (auto& line : channel) line.reset();
        }
        damping_ = {}; phase_ = 0.0; normalizationValid_=false;
    }
private:
    void setLegacyControls(const EffectsSettings& settings, bool immediate) {
        const double delayTime = settings.delaySync ? bounded(60.0 * settings.delayBeats /
            bounded(tempo_, 20.0, 300.0, 120.0), 0.001, 2.0, 0.375) : settings.delaySeconds;
        const std::array<double, controlCount> values{{settings.drive, settings.distortionMix,
            settings.chorusRateHz, settings.chorusDepthMs, settings.chorusMix, delayTime,
            settings.delayFeedback, settings.delayMix, settings.reverbSize,
            settings.reverbDamping, settings.reverbMix}};
        for (std::size_t i = 0; i < values.size(); ++i) {
            if (immediate) controls_[i].reset(values[i]); else controls_[i].target(values[i]);
        }
    }
    void applyMatrixModulation(bool immediate) {
        const auto effective = modulatedSettings();
        if (expanded_ || legacyModules_) extended_.setModulatedSettings(effective);
        if (!expanded_) setLegacyControls(effective, immediate);
    }
    EffectsSettings modulatedSettings() const {
        auto s = baseSettings_;
        const auto linear = [&](unsigned id, double& target, double range, double lo, double hi) {
            const double offset = matrixOffsets_[id];
            if (offset) target = std::clamp(target + range * offset, lo, hi);
        };
        const auto exponential = [&](unsigned id, double& target, double ratio, double lo, double hi) {
            const double offset = matrixOffsets_[id];
            if (offset) target = std::clamp(target * std::pow(ratio, offset), lo, hi);
        };
        // Use the existing native effect parameter units. Delay and reverb
        // retain their selected modes and tempo-sync policy.
        if (s.chorusType) {
            linear(62, s.chorusMix, 1, 0, 1);
            exponential(63, s.chorusRateHz, 1000, .01, 10);
            linear(64, s.chorusDepthMs, 8, 0, 8);
        }
        if (s.delayMode || s.delayType) {
            linear(67, s.delayMix, 1, 0, 1);
            if (!s.delaySync && (s.delayType != 1 || !expanded_)) linear(68, s.delaySeconds, .6936, .001, 2);
            linear(69, s.delayFeedback, .95, 0, .95);
        }
        if (s.reverbMode) {
            linear(72, s.reverbMix, 1, 0, 1);
            linear(108, s.reverbSize, 1, 0, 1);
            linear(109, s.reverbDamping, .95, 0, .95);
        }
        if (s.distortionType) {
            linear(95, s.drive, 19, 1, 20);
            linear(127, s.distortionMix, 1, 0, 1);
        }
        if (s.chorusType && (expanded_ || (legacyModules_ & chorusModule))) {
            linear(65, s.chorusDelayMs, 39.95, .05, 40);
            if (s.chorusType == 4) linear(66, s.chorusBalance, 2, -1, 1);
            else linear(66, s.chorusFeedback, 1.9, -.95, .95);
        }
        if ((s.delayMode || s.delayType) && (expanded_ || (legacyModules_ & delayModule))) {
            exponential(70, s.delayModRateHz, 2000, .01, 20);
            linear(71, s.delayModDepthMs, 50, 0, 50);
            linear(92, s.delayColor, 2, -1, 1);
        }
        if (s.reverbMode && (expanded_ || (legacyModules_ & reverbModule))) {
            linear(110, s.reverbColor, 2, -1, 1);
            if (!s.reverbSync) linear(111, s.reverbPredelayMs, 500, 0, 500);
            if (s.reverbMode >= 2) linear(112, s.reverbFeedback, 1.9, -.95, .95);
        }
        if (s.filterBankType && (expanded_ || (legacyModules_ & filterBankModule))) {
            linear(78, s.filterBankResonanceQ, 19.5, .5, 20);
            linear(81, s.filterBankSlope, 1, 0, 1);
            if (s.filterBankType == 2) linear(96, s.frequencyShiftHz, 40000, -20000, 20000);
            else if (s.filterBankType == 3) linear(96, s.vowelMorph, 1, 0, 1);
            else if (s.filterBankType == 4) linear(96, s.combNote, 96, 0, 96);
            else exponential(96, s.filterBankFrequencyHz, 1024, 20, 20000);
        }
        if (expanded_ || (legacyModules_ & phaserModule)) {
            linear(102, s.phaserMix, 1, 0, 1);
            exponential(103, s.phaserRateHz, 2000, .01, 20);
            linear(104, s.phaserDepth, 1, 0, 1);
            exponential(105, s.phaserFrequencyHz, 1024, 20, 18000);
            linear(106, s.phaserFeedback, 1.9, -.95, .95);
            linear(107, s.phaserSpread, 1, 0, 1);
        }
        if (expanded_ || (legacyModules_ & eqModule)) {
            linear(117, s.eqMidGainDb, 48, -24, 24);
            exponential(118, s.eqMidFrequencyHz, 1024, 20, 20000);
            exponential(119, s.eqMidQ, 120, .1, 12);
        }
        return s;
    }
public:
    Stereo process(Stereo input) {
        return process(input, [](Stereo signal) { return signal; });
    }
    template <typename BusHighpass>
    Stereo process(Stereo input, BusHighpass busHighpass) {
        if (expanded_) return extended_.process(busHighpass(input));
        std::array<double, controlCount> c{};
        for (std::size_t i = 0; i < c.size(); ++i) c[i] = controls_[i].next();
        const bool rateBeforeHighpass = tiDistortion_.oldRateReducer() && !(legacyModules_ & eqModule);
        if (rateBeforeHighpass) input = processTIDistortion(input, c[drive], c[distortionMix]);
        input = busHighpass(input);
        Stereo result = legacyModules_ & eqModule ? extended_.processTIEqualizer(input) : input;
        if (tiDistortion_.enabled()) {
            if (!rateBeforeHighpass) result = processTIDistortion(result, c[drive], c[distortionMix]);
        } else if (c[distortionMix] > 0.0) {
            // The observed smoothed drive changes only while this control moves.
            // Retain the original tanh expression and do not skip smoother steps.
            if(!normalizationValid_ || normalizationDrive_!=c[drive] ||
               std::signbit(normalizationDrive_)!=std::signbit(c[drive])) {
                normalizationDrive_=c[drive];normalization_=std::tanh(c[drive]);normalizationValid_=true;
            }
            const double normal=normalization_;
            result.left = blend(result.left, std::tanh(c[drive] * result.left) / normal, c[distortionMix]);
            result.right = blend(result.right, std::tanh(c[drive] * result.right) / normal, c[distortionMix]);
        }
        if (legacyModules_ & filterBankModule) result = extended_.processTIFilterBank(result);
        // A zero wet mix can skip reads only while every stored value is safe
        // to subtract. Quiet inputs still use the full signed-zero path.
        const auto leftMagnitude = std::abs(result.left);
        const auto rightMagnitude = std::abs(result.right);
        if (chorusHistorySafe_ && !(leftMagnitude <= 1e100 && rightMagnitude <= 1e100))
            chorusHistorySafe_ = false;
        if ((legacyModules_ & chorusModule) && baseSettings_.chorusType) {
            result = extended_.processTIChorus(result,chorus_,phase_);
        } else if (chorusHistorySafe_ && c[chorusMix] == 0.0 &&
            leftMagnitude >= 1e-20 && rightMagnitude >= 1e-20) {
            chorus_[0].write(result.left); chorus_[1].write(result.right);
        } else {
            const double modLeft = std::sin(2.0 * pi * phase_);
            const double modRight = std::sin(2.0 * pi * (phase_ + 0.25));
            const double chorusLeft = chorus_[0].read(rate_ * (0.012 + 0.001 * c[chorusDepth] * modLeft));
            const double chorusRight = chorus_[1].read(rate_ * (0.012 + 0.001 * c[chorusDepth] * modRight));
            chorus_[0].write(result.left); chorus_[1].write(result.right);
            result.left = blend(result.left, chorusLeft, c[chorusMix]);
            result.right = blend(result.right, chorusRight, c[chorusMix]);
        }
        phase_ += c[chorusRate] / rate_; if (phase_ >= 1.0) phase_ -= 1.0;
        if (legacyModules_ & phaserModule) result = extended_.processTIPhaser(result);

        if ((legacyModules_ & delayModule) && (baseSettings_.delayMode || baseSettings_.delayType)) {
            result = extended_.processTIDelay(result,delay_);
        } else {
            const double delayedLeft = delay_[0].read(rate_ * c[delayTime]);
            const double delayedRight = delay_[1].read(rate_ * c[delayTime]);
            delay_[0].write(result.left + delayedRight * c[delayFeedback]);
            delay_[1].write(result.right + delayedLeft * c[delayFeedback]);
            if (legacyClassicDelaySend_ && baseSettings_.delayType==0 &&
                baseSettings_.delayMode==1 && c[delayMix]>0.0) {
                if (legacyDelayMix_!=c[delayMix]) {
                    legacyDelayMix_=c[delayMix];
                    legacyDelaySend_=extended_.classicDelaySendWeights(legacyDelayMix_);
                }
                result.left = result.left*legacyDelaySend_[0] + delayedLeft*legacyDelaySend_[1];
                result.right = result.right*legacyDelaySend_[0] + delayedRight*legacyDelaySend_[1];
            } else {
                result.left = blend(result.left, delayedLeft, c[delayMix]);
                result.right = blend(result.right, delayedRight, c[delayMix]);
            }
        }

        const bool useTIReverb = (legacyModules_ & reverbModule) && baseSettings_.reverbMode;
        const auto reverbInput = useTIReverb ? extended_.processTIReverbIngress(result) : result;
        const double feedback = 0.55 + 0.4 * c[reverbSize];
        std::array<double, 2> wet{};
        for (std::size_t channel = 0; channel < 2; ++channel) {
            const double signal = channel == 0 ? reverbInput.left : reverbInput.right;
            for (std::size_t i = 0; i < 4; ++i) {
                const double delayed = comb_[channel][i].read(combLength_[channel][i]);
                double& damp = damping_[channel][i];
                damp = delayed * (1.0 - c[reverbDamping]) + damp * c[reverbDamping];
                if (std::abs(damp) < 1e-20) damp = 0.0;
                comb_[channel][i].write(signal * 0.2 + damp * feedback);
                wet[channel] += delayed * 0.25;
            }
            for (std::size_t i = 0; i < 2; ++i) {
                const double delayed = allpass_[channel][i].read(allpassLength_[channel][i]);
                const double output = delayed - 0.5 * wet[channel];
                allpass_[channel][i].write(wet[channel] + 0.5 * output);
                wet[channel] = output;
            }
        }
        if (useTIReverb) {
            const auto colored = extended_.processTIReverbColor({wet[0],wet[1]});
            return {blend(result.left,colored.left,c[reverbMix]),blend(result.right,colored.right,c[reverbMix])};
        }
        return {blend(result.left, wet[0], c[reverbMix]), blend(result.right, wet[1], c[reverbMix])};
    }
private:
    static constexpr unsigned eqModule = 1, filterBankModule = 2, phaserModule = 4,
        chorusModule = 8, delayModule = 16, reverbModule = 32;
    unsigned legacyModules_ = 0;
    static constexpr std::array<unsigned, 31> matrixDestinations_{{
        62, 63, 64, 65, 66, 67, 68, 69, 70, 71, 72, 78, 81, 92, 95, 96,
        102, 103, 104, 105, 106, 107, 108, 109, 110, 111, 112, 117, 118, 119, 127
    }};
    Stereo processTIDistortion(Stereo input, double drive, double mix) {
        const auto wet = tiDistortion_.process({input.left, input.right}, drive);
        if (mix == 0.0) return input;
        if (mix == 1.0) return {wet[0], wet[1]};
        const auto weight = ti2::LegacyDistortion::mixWeight(mix);
        return {blend(input.left, wet[0], weight), blend(input.right, wet[1], weight)};
    }

    EffectsSettings baseSettings_{};
    std::array<double, 128> matrixOffsets_{};
    double tempo_ = 120.0;
    ExtendedEffects extended_;
    ti2::LegacyDistortion tiDistortion_;
    bool expanded_ = false;
    bool legacyClassicDelaySend_ = false;
    double legacyDelayMix_ = -1.0;
    std::array<double,2> legacyDelaySend_{};
    bool chorusHistorySafe_ = true;
    enum Control : std::size_t { drive, distortionMix, chorusRate, chorusDepth, chorusMix,
        delayTime, delayFeedback, delayMix, reverbSize, reverbDamping, reverbMix, controlCount };
    static double blend(double dry, double wet, double mix) { return dry + mix * (wet - dry); }
    static constexpr std::array<double, 4> combSeconds_{{0.0297, 0.0371, 0.0411, 0.0437}};
    static constexpr std::array<double, 2> allpassSeconds_{{0.005, 0.0017}};
    std::array<Smoother, controlCount> controls_{};
    std::array<DelayLine, 2> chorus_, delay_;
    std::array<std::array<DelayLine, 4>, 2> comb_;
    std::array<std::array<DelayLine, 2>, 2> allpass_;
    std::array<std::array<double, 4>, 2> damping_{}, combLength_{};
    std::array<std::array<double, 2>, 2> allpassLength_{};
    double rate_ = 48000.0, phase_ = 0.0;
    double normalizationDrive_=0,normalization_=0;bool normalizationValid_=false;
};
} // namespace virion
