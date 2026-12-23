#pragma once
#include "patch.hpp"
#include "effects_common.hpp"
#include "extended_effects.hpp"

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
        setSettings(EffectsSettings{}, 120.0, true); reset();
    }
    void setSettings(EffectsSettings settings, double tempo = 120.0, bool immediate = false) {
        settings = sanitized(settings);
        expanded_ = settings.expanded;
        extended_.setSettings(settings, tempo);
        const double delayTime = settings.delaySync ? bounded(60.0 * settings.delayBeats /
            bounded(tempo, 20.0, 300.0, 120.0), 0.001, 2.0, 0.375) : settings.delaySeconds;
        const std::array<double, controlCount> values{{settings.drive, settings.distortionMix,
            settings.chorusRateHz, settings.chorusDepthMs, settings.chorusMix, delayTime,
            settings.delayFeedback, settings.delayMix, settings.reverbSize,
            settings.reverbDamping, settings.reverbMix}};
        for (std::size_t i = 0; i < values.size(); ++i) {
            if (immediate) controls_[i].reset(values[i]); else controls_[i].target(values[i]);
        }
    }
    void setPresets(const ti2::EffectPresets& value) { extended_.setPresets(value); }
    void setTI2SendCurve(const std::array<std::int32_t,33>* sustain){extended_.setTI2SendCurve(sustain);}
    // clearDelayBuffers may be false only while every ring retains its
    // prepared/full-reset contents and cursor (no intervening process call).
    void reset(bool clearDelayBuffers = true) {
        extended_.reset(clearDelayBuffers);
        if(clearDelayBuffers) {
            for (auto& line : chorus_) line.reset();
            chorusHistorySafe_ = true;
            for (auto& line : delay_) line.reset();
            for (auto& channel : comb_) for (auto& line : channel) line.reset();
            for (auto& channel : allpass_) for (auto& line : channel) line.reset();
        }
        damping_ = {}; phase_ = 0.0; normalizationValid_=false;
    }
    Stereo process(Stereo input) {
        if (expanded_) return extended_.process(input);
        std::array<double, controlCount> c{};
        for (std::size_t i = 0; i < c.size(); ++i) c[i] = controls_[i].next();
        Stereo result = input;
        if (c[distortionMix] > 0.0) {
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
        // A zero wet mix can skip reads only while every stored value is safe
        // to subtract. Quiet inputs still use the full signed-zero path.
        const auto leftMagnitude = std::abs(result.left);
        const auto rightMagnitude = std::abs(result.right);
        if (chorusHistorySafe_ && !(leftMagnitude <= 1e100 && rightMagnitude <= 1e100))
            chorusHistorySafe_ = false;
        if (chorusHistorySafe_ && c[chorusMix] == 0.0 &&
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

        const double delayedLeft = delay_[0].read(rate_ * c[delayTime]);
        const double delayedRight = delay_[1].read(rate_ * c[delayTime]);
        delay_[0].write(result.left + delayedRight * c[delayFeedback]);
        delay_[1].write(result.right + delayedLeft * c[delayFeedback]);
        result.left = blend(result.left, delayedLeft, c[delayMix]);
        result.right = blend(result.right, delayedRight, c[delayMix]);

        const double feedback = 0.55 + 0.4 * c[reverbSize];
        std::array<double, 2> wet{};
        for (std::size_t channel = 0; channel < 2; ++channel) {
            const double signal = channel == 0 ? result.left : result.right;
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
        return {blend(result.left, wet[0], c[reverbMix]), blend(result.right, wet[1], c[reverbMix])};
    }
private:
    ExtendedEffects extended_;
    bool expanded_ = false;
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
