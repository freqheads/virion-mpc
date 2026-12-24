#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <dsp_lab/runtime_delay.hpp>
#include <dsp_lab/runtime_filters.hpp>

namespace virion::ti2 {
// Analytic approximations of the TI2 insert's selector-specific transfers.
// Coefficients and shaper nodes are generated here from their control laws.
class LegacyDistortion {
public:
    void prepare(double rate) {
        rate_ = rate;
        for (unsigned i = 0; i < low_.size(); ++i) {
            const auto hz = std::min(0.49 * rate, 32.0 * std::exp2((double(i) - 2.0) / 3.0));
            const auto warped = std::tan(3.14159265358979323846 * hz / rate);
            low_[i] = warped / (1.0 + warped);
        }
        for (unsigned i = 0; i < 21; ++i) rateNodes_[i] = std::exp2(i / 4.0) / 128.0;
        rateNodes_[21] = std::sqrt(.125);
        rateNodes_[22] = 65.0 / 128.0;
        for (auto& delay : wetDelay_) delay.prepare(static_cast<unsigned>(std::ceil(13.2 * rate / 48000.0)) + 3);
        setHighCutDelay(highCutHz_);
        (void)curveBank();
        (void)gainBank();
        reset();
    }

    void configure(unsigned type, double highCutHz) {
        const auto next = (type >= 1 && type <= 5) || (type >= 7 && type <= 12) ? type : 0;
        if (next != type_) reset();
        type_ = next;
        if (highCutHz != highCutHz_) setHighCutDelay(highCutHz);
    }

    bool enabled() const { return type_ != 0; }
    bool oldRateReducer() const { return type_ == 9; }

    static double mixWeight(double mix) {
        // Original raw127 expands to 128. Interpolate the last interval
        // during modulation so there is no discontinuity at maximum Mix.
        const auto raw = 127.0 * mix;
        return (raw + std::max(0.0, raw - 126.0)) / 128.0;
    }

    void reset() {
        previousInput_ = {};
        previousOutput_ = {};
        held_ = {};
        phase_ = 0;
        for (auto& delay : wetDelay_) delay.reset();
        lastDrive_ = -1.0;
    }

    std::array<double, 2> process(std::array<double, 2> input, double drive) {
        if (drive != lastDrive_) {
            const auto raw = (drive - 1.0) * (127.0 / 19.0);
            update(raw);
            lastDrive_ = drive;
        }
        if (type_ == 9) {
            const auto out = held_;
            phase_ += step_;
            if (phase_ >= cycle_) {
                phase_ -= cycle_;
                held_ = input;
            }
            return out;
        }
        std::array<double, 2> out{};
        for (unsigned channel = 0; channel < out.size(); ++channel) {
            auto value = input[channel];
            if (!std::isfinite(value)) value = 0.0;
            if (type_ <= 4) {
                const auto& curve = curveBank()[type_ - 1][value < 0.0 ? 0 : 1];
                const double coordinate = std::min(std::abs(value * preGain_), 256.0);
                const auto bottom = std::min(255u, unsigned(coordinate));
                const auto magnitude = curve[bottom] + (coordinate - bottom) * (curve[bottom + 1] - curve[bottom]);
                out[channel] = std::copysign(postGain_ * magnitude, value);
            } else if (type_ == 5) {
                out[channel] = postGain_ * std::clamp(preGain_ * value, -1.0, 1.0);
            } else if (type_ == 8) {
                const auto u = std::clamp(bitReducerInputScale_ * value, -1.0, 1.0);
                out[channel] = std::nearbyint(u * preGain_) * postGain_;
            } else if (type_ == 12) {
                const auto u = std::clamp(preGain_ * value, -1.0, 1.0);
                out[channel] = postGain_ * u * (2.0 - std::abs(u));
            } else {
                if (type_ == 7) value *= value <= 0.0 ? rectifierLow_ : rectifierHigh_;
                out[channel] = dsp_lab::runtime::biquadValue<dsp_lab::runtime::BiquadArithmetic::sequential>(
                    value, b0_, b1_, 0.0, a1_, 0.0, previousInput_[channel], 0.0,
                    previousOutput_[channel], 0.0);
                previousInput_[channel] = value;
                previousOutput_[channel] = std::abs(out[channel]) < 1e-30 ? 0.0 : out[channel];
            }
            if (type_ <= 5 || type_ == 7 || type_ == 12) {
                const auto wet = out[channel];
                auto& delay = wetDelay_[channel];
                if (shaperDelay_ >= 1.0) out[channel] = delay.read(shaperDelay_);
                else if (shaperDelay_ > 0.0) out[channel] += shaperDelay_ * (delay.read(1.0) - wet);
                delay.write(wet);
            }
        }
        return out;
    }

private:
    void setHighCutDelay(double hz) {
        highCutHz_ = hz;
        // Interpolate the measured wet group delay at the control points.
        // High Cut zero bypasses this stage. This models the delay component
        // of High Cut.
        constexpr std::array<double, 7> raw{{0, 1, 16, 40, 64, 96, 127}};
        constexpr std::array<double, 7> delay{{0, .01, .14, .86, 1.98, 5.22, 13.2}};
        const auto position = hz >= 20000.0 ? 127.0 :
            std::clamp(12.7 * std::log2(hz / 20.0), 0.0, 127.0);
        const auto next = std::upper_bound(raw.begin() + 1, raw.end() - 1, position);
        const auto i = static_cast<unsigned>(next - raw.begin() - 1);
        const auto fraction = (position - raw[i]) / (raw[i + 1] - raw[i]);
        shaperDelay_ = (delay[i] + fraction * (delay[i + 1] - delay[i])) * rate_ / 48000.0;
    }

    using CurveBank = std::array<std::array<std::array<double, 257>, 2>, 4>;
    static const CurveBank& curveBank() {
        static const auto curves = [] {
            constexpr double shape[4][2][2]{
                {{.625,.085},{.3125,.17}}, {{1.05,.05},{.13125,.4}},
                {{.375,.2},{.09375,.8}}, {{.1625,.8},{.08125,1.6}}
            };
            CurveBank result{};
            for (unsigned type = 0; type < result.size(); ++type)
                for (unsigned side = 0; side < 2; ++side)
                    for (unsigned node = 0; node < result[type][side].size(); ++node)
                        result[type][side][node] = shape[type][side][0] *
                            (2.0 / 3.14159265358979323846) * std::atan(shape[type][side][1] * node);
            return result;
        }();
        return curves;
    }

    using GainBank = std::array<std::array<double, 9>, 6>;
    static const GainBank& gainBank() {
        static const auto gains = [] {
            // The four voicing curves express attenuation in dB at the
            // control knots. Digital uses its own gain curve.
            constexpr double profile[4][3]{
                {-11.502877,-4.544533,4.520526}, {-11.794839,-3.756171,4.553773},
                {-10.576509,1.411610,2.136188}, {-5.578676,.370376,1.107828}
            };
            GainBank result{};
            for (unsigned i = 0; i < 9; ++i) {
                const double t = i / 8.0;
                result[0][i] = .125 * std::pow(10.0, .9 * t);
                for (unsigned curve = 0; curve < 4; ++curve) {
                    const auto& c = profile[curve];
                    result[curve + 1][i] = std::pow(10.0, t * (c[0] + t * (c[1] + t * c[2])) / 20.0);
                }
                const double digitalDb = t * (6.825543 + t * (-71.786791 + t * (108.456235 - 47.295701 * t)));
                result[5][i] = (3.0 / 128.0) * std::pow(10.0, digitalDb / 20.0);
            }
            return result;
        }();
        return gains;
    }

    void update(double raw) {
        const double q = raw / 128.0;
        if (type_ <= 5 || type_ == 8) {
            const double position = 8.0 * q;
            const auto node = std::min(7u, unsigned(position));
            const auto interpolate = [node, position](const auto& knots) {
                return knots[node] + (position - node) * (knots[node + 1] - knots[node]);
            };
            if (type_ == 8) {
                constexpr std::array<double, 9> steps{{512,256,128,64,128.0/3.0,32,64.0/3.0,16,8}};
                preGain_ = interpolate(steps);
                postGain_ = 1.0 / (preGain_ * bitReducerInputScale_);
            } else {
                const auto& gains = gainBank();
                const auto input = interpolate(gains[0]);
                const auto output = interpolate(gains[type_]);
                if (type_ == 5) {
                    preGain_ = 2048.0 * input * input * digitalInputScale_;
                    postGain_ = 2.0 * output / digitalInputScale_;
                } else {
                    // Shared physical scale from controlled tone probes of
                    // the four voicings, across Drive and oscillator levels.
                    preGain_ = 153.0 * input;
                    postGain_ = 1.61 * output;
                }
            }
            return;
        }
        if (type_ == 12) {
            const double k = std::max(0.0, .625 * q - .09375);
            const double a = std::max(0.0, .328125 - k);
            preGain_ = std::exp2((64.0 / 3.0) * k - 1.0);
            postGain_ = std::min(1.0, std::exp2((64.0 / 3.0) * ((4.0 / 3.0) * a * a - .140625)));
            return;
        }
        if (type_ == 9) {
            const auto position = 22.0 * std::min(1.0, (1.0 - q) * (1.0 + 129.0 / 16384.0));
            const auto bottom = std::min(21u, unsigned(position));
            const auto increment = rateNodes_[bottom] +
                (position - bottom) * (rateNodes_[bottom + 1] - rateNodes_[bottom]);
            step_ = increment >= .5 ? cycle_ :
                static_cast<std::uint32_t>(std::llround(std::min(1.0, increment * 46875.0 / rate_) * cycle_));
            return;
        }
        constexpr auto cutoffAdjustment = -26908.0 / 65536.0;
        const auto position = type_ == 7 ? 0.0 :
            std::clamp(((type_ == 11 ? raw : 128.0 - raw) + cutoffAdjustment) * (31.0 / 128.0), 0.0, 31.0);
        const auto bottom = std::min(30u, unsigned(position));
        const auto low = low_[bottom] + (position - bottom) * (low_[bottom + 1] - low_[bottom]);
        const bool highPass = type_ != 10;
        b0_ = highPass ? 1.0 - low : low;
        b1_ = highPass ? -b0_ : b0_;
        a1_ = 2.0 * low - 1.0;
        rectifierLow_ = 1.0 + q;
        rectifierHigh_ = rectifierLow_ * (1.0 - 2.0 * q);
    }

    std::array<double, 32> low_{};
    std::array<double, 23> rateNodes_{};
    std::array<double, 2> previousInput_{}, previousOutput_{}, held_{};
    std::array<dsp_lab::runtime::DelayLine<double>, 2> wetDelay_;
    static constexpr std::uint32_t cycle_ = 1u << 23;
    static constexpr double digitalInputScale_ = .28;
    static constexpr double bitReducerInputScale_ = 2.0 * digitalInputScale_;
    std::uint32_t phase_ = 0, step_ = cycle_;
    unsigned type_ = 0;
    double rate_ = 48000.0, highCutHz_ = 20.0, shaperDelay_ = 0.0, rectifierLow_ = 1.0, rectifierHigh_ = 1.0;
    double lastDrive_ = -1.0, b0_ = 0.0, b1_ = 0.0, a1_ = 0.0;
    double preGain_ = 1.0, postGain_ = 1.0;
};
} // namespace virion::ti2
