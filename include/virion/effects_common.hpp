#pragma once
#include "dsp.hpp"
#include <vector>

namespace virion {
struct Stereo { double left = 0.0, right = 0.0; };

class DelayLine {
public:
    void prepare(std::size_t capacity) { samples_.assign(std::max<std::size_t>(capacity, 4), 0.0); position_ = 0; }
    void reset() { std::fill(samples_.begin(), samples_.end(), 0.0); position_ = 0; }
    double read(double delaySamples) const {
        if (samples_.empty()) return 0.0;
        const double delay = bounded(delaySamples, 1.0, static_cast<double>(samples_.size() - 2), 1.0);
        double position = static_cast<double>(position_) - delay;
        if (position < 0.0) position += static_cast<double>(samples_.size());
        // A negative sub-ULP fraction can round to exactly capacity when
        // wrapped; keep the interpolation index inside the buffer.
        if (position >= static_cast<double>(samples_.size())) position = 0.0;
        const auto first = static_cast<std::size_t>(position);
        const auto second = (first + 1) % samples_.size();
        return samples_[first] + (position - static_cast<double>(first)) * (samples_[second] - samples_[first]);
    }
    void write(double sample) {
        if (samples_.empty()) return;
        samples_[position_] = std::abs(sample) < 1e-20 ? 0.0 : sample;
        if (++position_ == samples_.size()) position_ = 0;
    }
private:
    std::vector<double> samples_;
    std::size_t position_ = 0;
};

} // namespace virion
