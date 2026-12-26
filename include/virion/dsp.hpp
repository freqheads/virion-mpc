#pragma once
#include <dsp_lab/runtime_smoothing.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include "ti2_envelope.hpp"
#include "ti2_filter.hpp"
#include "ti2_analog.hpp"

// Original portable prototype. No firmware, waveform dumps or Virus DSP emulation.
namespace virion {
constexpr double pi = 3.14159265358979323846;
inline double bounded(double value, double low, double high, double fallback) {
    return std::isfinite(value) ? std::clamp(value, low, high) : fallback;
}

enum class Waveform { sine, saw, pulse, triangle, wavetable, classic };
struct EnvelopeSettings {
    double attack = 0.01, decay = 0.15, sustain = 0.65, release = 0.25;
};

// Engine-owned coefficients for sanitized role settings and sample rate.
struct EnvelopeRates { double attack = 0.0, decay = 0.0; };
inline EnvelopeRates prepareEnvelopeRates(const EnvelopeSettings& settings, double sampleRate) {
    return {1.0 / std::max(1.0, settings.attack * sampleRate),
        (1.0 - settings.sustain) / std::max(1.0, settings.decay * sampleRate)};
}

class Envelope {
public:
    enum class Stage { idle, attack, decay, sustain, release };
    void configureTI2(const ti2::EnvelopeParameters* parameters) {
        ti2Enabled_=parameters!=nullptr;
        if(parameters)ti2Envelope_.configure(*parameters);
    }
    void updateTI2(const ti2::EnvelopeParameters& parameters) {
        if(ti2Enabled_)ti2Envelope_.update(parameters);
    }
    void start() { if(ti2Enabled_){ti2Envelope_.start();return;} level_ = 0.0; stage_ = Stage::attack; }
    void stop(double seconds, double sampleRate) {
        if(ti2Enabled_){ti2Envelope_.stop();return;}
        if (stage_ == Stage::idle || stage_ == Stage::release) return;
        releaseStep_ = level_ / std::max(1.0, seconds * sampleRate);
        stage_ = Stage::release;
    }
    double process(const EnvelopeSettings& settings, double sampleRate) {
        return processStage(settings,sampleRate,nullptr);
    }
    double process(const EnvelopeSettings& settings, const EnvelopeRates& rates, bool retireQuietRelease=true) {
        return processStage(settings,0.0,&rates,retireQuietRelease);
    }
    bool active() const { return ti2Enabled_?ti2Envelope_.active():stage_ != Stage::idle; }
    bool releasing() const { return ti2Enabled_?ti2Envelope_.releasing():stage_ == Stage::release; }
    double level() const { return ti2Enabled_?ti2Envelope_.level():level_; }
private:
    // Both entry points share the same stage transitions and retirement rule.
    double processStage(const EnvelopeSettings& settings,double sampleRate,const EnvelopeRates* rates,
                        bool retireQuietRelease=true) {
        if(ti2Enabled_)return ti2Envelope_.process(retireQuietRelease);
        switch (stage_) {
        case Stage::idle: return 0.0;
        case Stage::attack:
            level_ = std::min(1.0, level_ + (rates?rates->attack:1.0/std::max(1.0,settings.attack*sampleRate)));
            if (level_ >= 1.0) stage_ = Stage::decay;
            break;
        case Stage::decay:
            level_ = std::max(settings.sustain, level_ -
                (rates?rates->decay:(1.0-settings.sustain)/std::max(1.0,settings.decay*sampleRate)));
            if (level_ <= settings.sustain) stage_ = Stage::sustain;
            break;
        case Stage::sustain: level_ = settings.sustain; break;
        case Stage::release:
            level_ = std::max(0.0, level_ - releaseStep_);
            if (level_ < 1e-12) { level_ = 0.0; stage_ = Stage::idle; }
            break;
        }
        return level_;
    }
    bool ti2Enabled_=false;
    ti2::AudibleEnvelope ti2Envelope_;
    Stage stage_ = Stage::idle;
    double level_ = 0.0, releaseStep_ = 0.0;
};

class Oscillator {
public:
    void reset(double phase = 0.0) {
        if (!std::isfinite(phase)) phase = 0.0;
        phase_ = phase - std::floor(phase);
    }
    static double raw(Waveform waveform, double phase, double pulseWidth) {
        phase -= std::floor(phase);
        if (waveform == Waveform::saw) return 2.0 * phase - 1.0;
        if (waveform == Waveform::pulse) return (phase < pulseWidth ? 1.0 : -1.0) - (2.0 * pulseWidth - 1.0);
        if (waveform == Waveform::triangle) return 4.0 * std::abs(phase - 0.5) - 1.0;
        return std::sin(2.0 * pi * phase);
    }
    double phase() const { return phase_; }
    void advance(double increment) {
        phase_ += bounded(increment, -0.45, 0.45, 0.0);
        if (phase_ >= 1.0) phase_ -= 1.0;
        if (phase_ < 0.0) phase_ += 1.0;
    }
    // Quantized phase adapter for recovered TI2 table sampling. Pitch/control
    // conversion upstream remains the portable engine's adapter.
    void advance24(double increment) {
        constexpr double unit=16777216.0;
        const auto phase=static_cast<uint32_t>(phase_*unit);
        const auto step=static_cast<int32_t>(std::llround(bounded(increment,-0.45,0.45,0.0)*unit));
        phase_=double((phase+static_cast<uint32_t>(step))&0xffffffu)/unit;
    }
    double process(Waveform waveform, double increment, double pulseWidth, bool narrowPulse = false) {
        // Two-sample polynomial discontinuity correction, not a perfect bandlimit.
        const double step = bounded(increment, -0.45, 0.45, 0.0);
        const double dt = std::abs(step);
        double value = 0.0;
        if (waveform == Waveform::saw) {
            value = 2.0 * phase_ - 1.0 - blep(phase_, dt);
        } else if (waveform == Waveform::pulse) {
            // Linear BLEP corrections can overlap: narrow TI duties must not be
            // widened to one phase step. The default preserves older presets.
            const double width = narrowPulse?bounded(pulseWidth,0.0,1.0,0.5):std::clamp(pulseWidth, dt, 1.0 - dt);
            if(narrowPulse && (width==0.0 || width==1.0)){advance(step);return 0.0;}
            double shifted = phase_ - width;
            if (shifted < 0.0) shifted += 1.0;
            value = (phase_ < width ? 1.0 : -1.0) + blep(phase_, dt) - blep(shifted, dt);
            // Remove the pulse's analytic DC offset for asymmetric widths.
            value -= 2.0 * width - 1.0;
        } else if (waveform == Waveform::triangle) {
            double shifted = phase_ + 0.5;
            if (shifted >= 1.0) shifted -= 1.0;
            // Integrated discontinuity correction smooths the two slope corners.
            value = 4.0 * std::abs(phase_ - 0.5) - 1.0 +
                4.0 * dt * (blamp(shifted, dt) - blamp(phase_, dt));
        } else if (waveform == Waveform::sine) value = std::sin(2.0 * pi * phase_);
        advance(step);
        return value;
    }
private:
    static double blamp(double phase, double dt) {
        if (phase < dt) { const double t = 1.0 - phase / dt; return t*t*t / 3.0; }
        if (phase > 1.0 - dt) { const double t = 1.0 + (phase - 1.0) / dt; return t*t*t / 3.0; }
        return 0.0;
    }
    static double blep(double phase, double dt) {
        if (phase < dt) { const double t = phase / dt; return 2.0*t - t*t - 1.0; }
        if (phase > 1.0 - dt) { const double t = (phase - 1.0) / dt; return t*t + 2.0*t + 1.0; }
        return 0.0;
    }
    double phase_ = 0.0;
};

enum class FilterMode { lowpass12, lowpass24, highpass12, highpass24, bandpass, notch, bypass,
    analog1, analog2, analog3, analog4 };
inline bool analogFilterMode(FilterMode mode) {return mode>=FilterMode::analog1 && mode<=FilterMode::analog4;}

class FilterStage {
public:
    void configure(double cutoff, double q, double sampleRate) {
        const double g = std::tan(pi * bounded(cutoff, 20.0, sampleRate * 0.45, 1000.0) / sampleRate);
        k_ = 1.0 / bounded(q, 0.5, 10.0, 0.707);
        a1_ = 1.0 / (1.0 + g * (g + k_));
        a2_ = g * a1_; a3_ = g * a2_;
    }
    // Copy only coefficients; integrator history remains lane-local.
    void copyCoefficientsFrom(const FilterStage& other) noexcept {
        k_=other.k_;a1_=other.a1_;a2_=other.a2_;a3_=other.a3_;
    }
    double process(double input, FilterMode mode = FilterMode::lowpass12) {
        // Topology-preserving state-variable lowpass, two integrator states.
        const double v3 = input - state2_;
        const double v1 = a1_ * state1_ + a2_ * v3;
        const double v2 = state2_ + a2_ * state1_ + a3_ * v3;
        state1_ = 2.0 * v1 - state1_;
        state2_ = 2.0 * v2 - state2_;
        if (std::abs(state1_) < 1e-20) state1_ = 0.0;
        if (std::abs(state2_) < 1e-20) state2_ = 0.0;
        const double high = input - k_ * v1 - v2;
        switch (mode) {
        case FilterMode::highpass12: case FilterMode::highpass24: return high;
        case FilterMode::bandpass: return k_ * v1;
        case FilterMode::notch: return high + v2;
        case FilterMode::bypass: return input;
        default: return v2;
        }
    }
private:
    double k_ = 1.0;
    double a1_ = 1.0, a2_ = 0.0, a3_ = 0.0;
    double state1_ = 0.0, state2_ = 0.0;
};


class Filter {
public:
    // Read-only snapshots for the product's static response display.
    bool recoveredCoefficients(std::array<int32_t,10>& coefficients) const noexcept {
        if(!recoveredEnabled_)return false;
        coefficients=recovered_.c;return true;
    }
    ti2::AnalogCoefficients analogCoefficients() const noexcept {return analogCoefficients_;}
    void injectAnalogNoise(int32_t noise) noexcept {analogNoise_=noise;injectAnalogNoise_=true;}
    void configureAnalog(ti2::AnalogCoefficients coefficients,int32_t noise=0) {analogCoefficients_=coefficients;analogNoise_=noise;injectAnalogNoise_=true;}
    void configureTI2(const std::array<int32_t,10>& coefficients) {
        recovered_.c=coefficients;recoveredEnabled_=true;
        // Exact identity second section: keep its complete histories advancing.
        cascade_=coefficients[5]!=4194304 || coefficients[6] || coefficients[7] || coefficients[8] || coefficients[9];
    }
    void configure(double cutoff, double q, double rate,bool cascade=false) {
        cascade_=cascade;
        recoveredEnabled_=false;
        stages_[0].configure(cutoff,q,rate);
        stages_[1].copyCoefficientsFrom(stages_[0]);
    }
    // A generic configuration template never owns another lane's history.
    void copyGenericConfigurationFrom(const Filter& other) noexcept {
        cascade_=other.cascade_;recoveredEnabled_=false;
        for(unsigned i=0;i<2;++i)stages_[i].copyCoefficientsFrom(other.stages_[i]);
    }
    // Word API requires signed24 input and wordKernel(mode). No bypass,
    // generic fallback, input clamp or new history/noise ownership here.
    bool wordKernel(FilterMode mode) const noexcept {
        return mode!=FilterMode::bypass && (analogFilterMode(mode)||recoveredEnabled_);
    }
    bool recoveredWordKernel(FilterMode mode) const noexcept {
        return recoveredEnabled_ && mode!=FilterMode::bypass && !analogFilterMode(mode);
    }
    // Engine guarantees identical per-voice coefficient/cascade designs for
    // all admitted ordinary lanes. Histories are independent, never mixed.
    static std::array<int32_t,2> processRecoveredPair(Filter& a,Filter& b,
                                                     int32_t x0,int32_t x1) {
        return ti2::Cascade::stepPair(a.recovered_,b.recovered_,x0,x1,a.cascade_);
    }
    static int32_t inputWord(double input) {
        return static_cast<int32_t>(std::llround(bounded(input*1048576.0,-8388608,8388607,0)));
    }
    int32_t processWord(int32_t word,FilterMode mode) {
        if(analogFilterMode(mode)) {
            const auto feedback=int32_t(std::clamp(int64_t(analog_.value[4])+(injectAnalogNoise_?analogNoise_:0),int64_t{-8388608},int64_t{8388607}));
            injectAnalogNoise_=false;
            auto output=analog_.step(word,analogCoefficients_,unsigned(mode)-unsigned(FilterMode::analog1)+1,feedback);
            // Mode-specific post gain stays outside the ladder feedback.
            if(mode==FilterMode::analog1)output=ti2::filterWord(2*int64_t(output)*analogCoefficients_.onePoleGain);
            return output;
        }
        return recovered_.step(word,cascade_);
    }
    // Generic lowpass24 always runs both stages. Call only for the
    // floating-point backend, with the same lane-local integrators.
    double processGenericLowpass24(double input) {
        return stages_[1].process(stages_[0].process(input,FilterMode::lowpass24),FilterMode::lowpass24);
    }
    double process(double input, FilterMode mode = FilterMode::lowpass12) {
        if (mode == FilterMode::bypass) return input;
        if(wordKernel(mode))return processWord(inputWord(input),mode)/1048576.0;
        const double first = stages_[0].process(input, mode);
        if (cascade_ || mode == FilterMode::lowpass24 || mode == FilterMode::highpass24)
            return stages_[1].process(first, mode);
        return first;
    }
private:
    int32_t analogNoise_=0;bool injectAnalogNoise_=false;
    ti2::AnalogState analog_;
    ti2::AnalogCoefficients analogCoefficients_;
    bool recoveredEnabled_=false,cascade_=false;
    ti2::Cascade recovered_;
    std::array<FilterStage, 2> stages_{};
};
struct TI2FilterCoordinates {
    unsigned cutoff=0;
    int32_t resonance=0;
};
inline TI2FilterCoordinates ti2FilterCoordinates(double hz,double q,double rate) {
    const auto cutoffRaw=int32_t(std::llround(std::clamp(std::log2(hz/20.0)*127.0/10.0,0.0,127.0)*65536));
    const auto resonance=int32_t(std::llround(std::sqrt(std::clamp((q-.5)/9.5,0.0,1.0))*127.0*65536));
    return {ti2::filterCutoff(cutoffRaw,rate==44100?69238:-26908),resonance};
}
inline void configureTI2FilterModelAtCoordinates(Filter& filter,const ti2::FilterTables& tables,
                                                TI2FilterCoordinates coordinates,FilterMode mode,
                                                bool serial6,unsigned drive,int32_t noise=0) {
    auto shape=ti2::FilterShape::lowpass;
    if(mode==FilterMode::highpass12 || mode==FilterMode::highpass24)shape=ti2::FilterShape::highpass;
    else if(mode==FilterMode::bandpass)shape=ti2::FilterShape::bandpass;
    else if(mode==FilterMode::notch)shape=ti2::FilterShape::notch;
    const bool cascade=serial6 || mode==FilterMode::lowpass24 || mode==FilterMode::highpass24;
    if(analogFilterMode(mode)) {
        filter.configureAnalog(ti2::analogCoefficients(tables,coordinates.cutoff,coordinates.resonance,drive),noise);
        return;
    }
    filter.configureTI2(ti2::filterCoefficients(tables,coordinates.cutoff,coordinates.resonance,shape,cascade));
}
inline void configureTI2FilterModel(Filter& filter,const ti2::FilterTables& tables,double hz,double q,
                                   FilterMode mode,bool serial6,double rate,unsigned drive,int32_t noise=0) {
    configureTI2FilterModelAtCoordinates(filter,tables,ti2FilterCoordinates(hz,q,rate),mode,serial6,drive,noise);
}
using Lowpass = Filter;

class Smoother {
public:
    void prepare(double rate, double milliseconds = 5.0) {
        coefficient_ = 1.0 - std::exp(-1.0 / (rate * milliseconds * 0.001));
    }
    void reset(double value) { current_ = target_ = value; }
    void target(double value) { target_ = value; }
    // Read-only setup guard; does not advance a control or alter smoothing.
    bool settledAt(double value) const noexcept { return current_==value && target_==value; }
    // Reuse only the exact current fixed point; do not snap it to target.
    // Fine-runtime admission continues to use the stricter settledAt guard.
    bool stationaryAt(double value) const noexcept {
        if(current_!=value || std::signbit(current_)!=std::signbit(value))return false;
        const auto next=dsp_lab::runtime::smooth<double,dsp_lab::runtime::SmoothingForm::delta,
            dsp_lab::runtime::Settle::absoluteTolerance>(current_,target_,coefficient_,1e-12);
        return next==value && std::signbit(next)==std::signbit(value);
    }
    double next() {
        // Preserve double delta arithmetic and the absolute settling threshold.
        current_=dsp_lab::runtime::smooth<double,dsp_lab::runtime::SmoothingForm::delta,
            dsp_lab::runtime::Settle::absoluteTolerance>(current_,target_,coefficient_,1e-12);
        return current_;
    }
private:
    double current_ = 0.0, target_ = 0.0, coefficient_ = 1.0;
};

class Noise {
public:
    Noise() = default;
    explicit Noise(std::uint32_t seed) : state_(seed ? seed : 1) {}
    double next() {
        // Deterministic audio noise, not a cryptographic random generator.
        state_ ^= state_ << 13; state_ ^= state_ >> 17; state_ ^= state_ << 5;
        return static_cast<double>(state_) / 2147483648.0 - 1.0;
    }
private:
    std::uint32_t state_ = 1;
};

enum class LfoWave { sine, triangle, saw, square, sampleHold, sampleGlide };
struct LfoSettings {
    LfoWave waveform = LfoWave::sine;
    double rateHz = 1.0;
    bool tempoSync = false;
    double beatsPerCycle = 1.0;
};
class Lfo {
public:
    double process(LfoWave wave, double hz, double sampleRate) {
        double output = 0.0;
        switch (wave) {
        case LfoWave::triangle: output = 1.0 - 4.0 * std::abs(phase_ - 0.5); break;
        case LfoWave::saw: output = 2.0 * phase_ - 1.0; break;
        case LfoWave::square: output = phase_ < 0.5 ? 1.0 : -1.0; break;
        case LfoWave::sampleHold: output = held_; break;
        case LfoWave::sampleGlide: output = previous_ + (held_ - previous_) * phase_; break;
        default: output = std::sin(2.0 * pi * phase_); break;
        }
        advance(hz,sampleRate);
        return output;
    }
    double phase() const { return phase_; }
    bool wrapped() const { return wrapped_; }
    void resetPhase(double phase) { phase_ = phase; wrapped_ = false; }
    void advance(double hz, double sampleRate) {
        phase_ += hz / sampleRate;
        wrapped_ = phase_ >= 1.0;
        if (wrapped_) { phase_ -= 1.0; previous_ = held_; held_ = noise_.next(); }
    }
private:
    double phase_ = 0.0, held_ = 0.0, previous_ = 0.0;
    bool wrapped_ = false;
    Noise noise_;
};
} // namespace virion
