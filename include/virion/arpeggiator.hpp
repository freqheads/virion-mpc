#pragma once
#include "arp_settings.hpp"
#include <bitset>
#include <istream>
#include <limits>
#include <string>
#include <vector>

namespace virion {
struct ArpPatternEvent { std::uint32_t length = 0, duration = 0; std::uint8_t velocity = 0; };
struct ArpPatternLibrary { std::array<std::vector<ArpPatternEvent>, 64> patterns; };
inline bool loadArpPatterns(std::istream& input, ArpPatternLibrary& destination, std::string* error = nullptr) {
    const auto fail = [error](const char* text) { if (error) *error = text; return false; };
    std::string header; unsigned version = 0, count = 0;
    if (!(input >> header >> version >> count) || header != "VirionArpPatterns" || version != 1 || count != 64)
        return fail("Invalid arp pattern library header");
    ArpPatternLibrary candidate;
    for (unsigned index = 0; index < 64; ++index) {
        unsigned identity = 0, size = 0;
        if (!(input >> identity >> size) || identity != index || size > 512 || (index == 0 ? size != 0 : size == 0))
            return fail("Invalid arp pattern index or size");
        std::uint64_t total = 0;
        for (unsigned i = 0; i < size; ++i) {
            std::uint32_t length = 0, duration = 0; unsigned velocity = 0;
            if (!(input >> length >> duration >> velocity) || length >= 0xff0000 || duration > 0xffffff || velocity > 127)
                return fail("Invalid arp pattern event");
            candidate.patterns[index].push_back({length, duration, static_cast<std::uint8_t>(velocity)});
            total += duration;
        }
        if (index && !total) return fail("Zero-duration arp pattern");
    }
    std::string extra;
    if (input >> extra || input.bad()) return fail("Trailing or unreadable arp pattern data");
    destination = std::move(candidate); if (error) error->clear(); return true;
}

// Original fixed-storage sample scheduler. Factory pattern *data* can be loaded
// from the user's TI firmware; the render path never executes that firmware.
class Arpeggiator {
public:
    struct Step { unsigned duration = 0, gate = 0; int velocityOffset = 0; bool active = false; };
    bool configure(ArpSettings settings, const ArpPatternLibrary* library,
                   bool repeatTIKeyOctaveEndpoints = false) {
        settings = sanitized(settings);
        std::array<ArpPatternEvent, 512> raw{}; std::size_t count = 0;
        std::array<ArpPatternEvent, 32> user{}; std::size_t userCount = 0;
        if (settings.mode != ArpMode::off) {
            for (unsigned i = 0; i < settings.userLength; ++i) {
                const auto& step = settings.steps[i];
                if (i && !step.enabled) continue;
                unsigned gap = 1;
                while (i + gap < settings.userLength && !settings.steps[i+gap].enabled) ++gap;
                user[userCount++] = {step.length * gap * 512U, gap * 65536U,
                    static_cast<std::uint8_t>(step.enabled ? std::max<unsigned>(step.velocity, 1) : 0)};
            }
            if (settings.pattern == 0) {
                count = userCount;
                std::copy_n(user.begin(), userCount, raw.begin());
            } else {
                if (!library) return false;
                const auto& source = library->patterns[settings.pattern];
                if (source.empty() || source.size() > raw.size()) return false;
                count = source.size(); std::copy(source.begin(), source.end(), raw.begin());
            }
        }
        std::array<Step, 512> compiled{};
        std::uint64_t total = 0, position = 0;
        const auto clock = clocks_[settings.clock];
        for (std::size_t i = 0; i < count; ++i) {
            compiled[i] = compileStep(raw[i], position, clock, settings.swing, settings.noteLength);
            total += compiled[i].duration;
            position += raw[i].duration;
        }
        if (count && !total) return false;
        const bool preserveModulatedCursor = running_ && patternOffset_ &&
            activePattern_ != settings_.pattern && settings.pattern == settings_.pattern;
        settings_ = settings; program_ = compiled; stepCount_ = count;
        repeatTIKeyOctaveEndpoints_ = repeatTIKeyOctaveEndpoints;
        baseEvents_ = raw;
        userEvents_ = user;
        userEventCount_ = userCount;
        library_ = library;
        if (!preserveModulatedCursor) patternIndex_ = count ? patternIndex_ % count : 0;
        activePattern_ = checkedPattern_ = 64; // Rebind the pattern at the next scheduling boundary.
        dirty_ = true;
        return true;
    }
    const ArpSettings& settings() const { return settings_; }
    std::size_t programSize() const { return stepCount_; }
    const Step& programStep(std::size_t index) const { return program_.at(index); }
    void reset() {
        keys_.fill(0); held_.reset(); order_.fill(0); velocities_.fill(0);
        sequenceCount_ = playingCount_ = scheduledCount_ = 0; serial_ = time_ = 0;
        patternIndex_ = noteIndex_ = 0; running_ = false; dirty_ = true; matrix_ = 0; random_ = 1; lastPitch_ = -1; lastIndex_ = 0; goingDown_ = false;
        pendingChord_.reset(); chord_ = {}; previousChord_ = {}; previousFramesPerTick_ = 0; lead_ = 0; overflow_ = false;
        nextReleaseCheck_ = noRelease_;
        clockRate_ = clockTempo_ = 0;
        lengthOffset_ = swingOffset_ = patternOffset_ = 0;
        activePattern_ = 64;
    }
    void noteOn(int note, int velocity) {
        if (note < 0 || note > 127 || velocity <= 0 || velocity > 127) return;
        const auto key = static_cast<std::size_t>(note);
        bool any = false; for (auto count : keys_) any = any || count != 0;
        if (settings_.hold && !any) {
            held_.reset(); lastPitch_ = -1; lastIndex_ = 0; goingDown_ = false;
            noteIndex_ = settings_.mode == ArpMode::asPlayed ? 1 : 0;
        }
        if (settings_.mode == ArpMode::chord && running_) pendingChord_.set(key);
        if (!held_.test(key)) order_[key] = ++serial_;
        keys_[key] = 1;
        held_.set(key); velocities_[key] = velocity; dirty_ = true;
        if (!running_) {
            running_ = true; nextFrame_ = static_cast<long double>(time_);
            nextStepFrame_ = static_cast<std::uint64_t>(std::llround(nextFrame_));
            noteIndex_ = settings_.mode == ArpMode::asPlayed ? 1 : 0;
            patternIndex_ = 0; rawPosition_ = 0; lastPitch_ = -1; lastIndex_ = 0; goingDown_ = false;
            chord_ = {}; previousChord_ = {};
            if (!playingCount_ && !scheduledCount_) lead_ = 0;
        }
    }
    void noteOff(int note) {
        if (note < 0 || note > 127) return;
        const auto key = static_cast<std::size_t>(note);
        keys_[key] = 0;
        if (!keys_[key] && !settings_.hold) { held_.reset(key); dirty_ = true; }
        if (held_.none()) running_ = false;
    }
    double matrixValue() const { return matrix_; }
    bool healthy() const { return !overflow_; }
    // The offset is applied to the next unscheduled step. Already queued hits
    // and playing note release timestamps retain their original timing.
    // If using alternate factory patterns, the configured library must remain
    // available while those patterns can be selected.
    void setTIMatrixModulation(double length, double swing, double pattern) {
        lengthOffset_ = bounded(length, -1., 1., 0.);
        swingOffset_ = bounded(swing, -1., 1., 0.);
        patternOffset_ = bounded(pattern, -1., 1., 0.);
    }
    template<class Emit> void tick(double sampleRate, double hostTempo, Emit emit) {
        if (nextReleaseCheck_ <= time_ && playingCount_) {
            nextReleaseCheck_ = noRelease_;
            std::size_t remaining = 0;
            for (std::size_t index = 0; index < playingCount_; ++index) {
                const auto note = playing_[index];
                if (note.off <= time_) {
                    emit(false, note.note, 0);
                } else {
                    if (remaining != index) playing_[remaining] = note;
                    ++remaining;
                    nextReleaseCheck_ = std::min(nextReleaseCheck_, note.off);
                }
            }
            playingCount_ = remaining;
        }
        while (scheduledCount_ && scheduled_[0].due <= time_) {
            const auto event = scheduled_[0];
            std::move(scheduled_.begin()+1, scheduled_.begin()+static_cast<std::ptrdiff_t>(scheduledCount_), scheduled_.begin());
            --scheduledCount_;
            if (event.matrix) matrix_ = event.velocity / 127.0;
            else play(event.note, event.velocity, event.off, emit);
        }
        if (dirty_) rebuild();
        if (!sequenceCount_ && running_) {
            for (std::size_t i = 0; i < playingCount_; ++i) emit(false, playing_[i].note, 0);
            playingCount_ = 0; nextReleaseCheck_ = noRelease_; running_ = false; matrix_ = 0;
        }
        if (pendingChord_.any()) {
            const auto& chord = chord_.start <= time_ ? chord_ : previousChord_;
            if (chord.active && chord.end > time_) for (std::size_t key = 0; key < 128; ++key) if (pendingChord_.test(key)) {
                const int pitch = static_cast<int>(key) + chord.transpose; bool already = false;
                for (std::size_t i = 0; i < playingCount_; ++i) already = already || playing_[i].note == pitch;
                if (!already && pitch < 128) play(pitch, velocities_[key] + chord.velocityOffset, chord.end, emit);
            }
            pendingChord_.reset();
        }
        const double tempo = settings_.tempoSync ? bounded(hostTempo, 20, 300, 120) : settings_.tempo;
        const double rate = bounded(sampleRate, 8000, 192000, 48000);
        if (tempo != clockTempo_ || rate != clockRate_) {
            const long double framesPerTick = static_cast<long double>(rate) * 60 / (tempo * 48);
            if (previousFramesPerTick_ > 0 && framesPerTick != previousFramesPerTick_ && nextFrame_ > time_) {
                nextFrame_ = time_ + (nextFrame_ - time_) * framesPerTick / previousFramesPerTick_;
                nextStepFrame_ = static_cast<std::uint64_t>(std::llround(nextFrame_));
            }
            previousFramesPerTick_ = framesPerTick;
            leadPerFrame_ = static_cast<long double>(tempo) * 768 / (60 * rate);
            clockTempo_ = tempo;
            clockRate_ = rate;
        }
        const long double framesPerTick = previousFramesPerTick_;
        unsigned guard = 0;
        while (running_ && stepCount_ && nextStepFrame_ <= time_ + static_cast<std::uint64_t>(lead_) && guard++ < 512) {
            const auto length = modulatedControl(settings_.noteLength, lengthOffset_, 127);
            auto swing = modulatedControl(settings_.swing, swingOffset_, 127);
            const auto requested = modulatedControl(settings_.pattern, patternOffset_, 63);
            const auto pattern = selectPattern(requested, swing);
            const auto& event = pattern.events[patternIndex_];
            const auto step = activePattern_ == settings_.pattern && length == settings_.noteLength && swing == settings_.swing ?
                program_[patternIndex_] : compileStep(event, rawPosition_, clocks_[settings_.clock], swing, length);
            const auto due = nextStepFrame_;
            const auto gateEnd = std::max(due + 1, static_cast<std::uint64_t>(std::llround(nextFrame_ + step.gate * framesPerTick)));
            schedule({due, 0, 0, step.active ? std::clamp(100 + step.velocityOffset, 0, 127) : 0, true}, emit);
            if (settings_.mode == ArpMode::chord) {
                const auto octave = noteIndex_++ % settings_.octaves;
                previousChord_ = chord_;
                chord_ = {due, gateEnd, static_cast<int>(12 * octave), step.velocityOffset, step.active};
                for (std::size_t note = 0; note < 128; ++note) if (held_.test(note)) {
                    const auto pitch = note + 12 * octave;
                    if (step.active && pitch < 128) schedule({due, gateEnd, static_cast<int>(pitch), std::clamp(velocities_[note] + step.velocityOffset, 1, 127), false}, emit);
                }
            } else {
                const auto index = nextIndex(); const int note = sequence_[index];
                lastPitch_ = note; lastIndex_ = index;
                if (step.active && settings_.mode != ArpMode::matrix)
                    schedule({due, gateEnd, note, std::clamp(velocities_[static_cast<std::size_t>(origins_[index])] + step.velocityOffset, 1, 127), false}, emit);
            }
            nextFrame_ += step.duration * framesPerTick;
            nextStepFrame_ = static_cast<std::uint64_t>(std::llround(nextFrame_));
            patternIndex_ = (patternIndex_ + 1) % pattern.count;
            rawPosition_ = patternIndex_ ? rawPosition_ + event.duration : 0;
        }
        if (running_) lead_ = std::min<long double>(896, lead_ + leadPerFrame_);
        else if (!playingCount_ && !scheduledCount_) lead_ = 0;
        ++time_;
    }
private:
    static unsigned modulatedControl(unsigned base, double offset, int maximum) {
        if (!offset) return base;
        return unsigned(std::clamp(int(base) + int(std::lround(maximum * offset)), 0, maximum));
    }
    struct PatternView {
        const ArpPatternEvent* events = nullptr;
        std::size_t count = 0;
    };
    PatternView patternView(unsigned index) const {
        if (index == settings_.pattern) return {baseEvents_.data(), stepCount_};
        if (index == 0) return {userEvents_.data(), userEventCount_};
        if (!library_) return {};
        const auto& pattern = library_->patterns[index];
        if (pattern.size() > baseEvents_.size()) return {};
        return {pattern.data(), pattern.size()};
    }
    PatternView selectPattern(unsigned index, unsigned& swing) {
        auto pattern = patternView(index);
        if (index != settings_.pattern || swing != settings_.swing) {
            if (index != checkedPattern_ || swing != checkedSwing_) {
                checkedPattern_ = index;
                checkedSwing_ = swing;
                checkedPatternPlayable_ = false;
                std::uint64_t position = 0;
                for (std::size_t i = 0; i < pattern.count; ++i) {
                    const auto& event = pattern.events[i];
                    if (stepDuration(event, position, clocks_[settings_.clock], swing)) {
                        checkedPatternPlayable_ = true;
                        break;
                    }
                    position += event.duration;
                }
            }
            if (!checkedPatternPlayable_) {
                index = settings_.pattern;
                swing = settings_.swing;
                pattern = patternView(index);
            }
        }
        if (index != activePattern_) {
            activePattern_ = index;
            patternIndex_ %= pattern.count;
            rawPosition_ = 0;
            for (std::size_t i = 0; i < patternIndex_; ++i) rawPosition_ += pattern.events[i].duration;
        }
        return pattern;
    }
    static unsigned stepDuration(const ArpPatternEvent& event, std::uint64_t position, unsigned clock, unsigned swing) {
        const auto finish = position + event.duration;
        const auto warped = (warp(finish, swing) - warp(position, swing)) / (1LL << 22);
        return static_cast<unsigned>(rounded(warped * clock * 64));
    }
    static Step compileStep(const ArpPatternEvent& event, std::uint64_t position, unsigned clock, unsigned swing, unsigned length) {
        const auto duration = stepDuration(event, position, clock, swing);
        const auto gate = std::min<std::int64_t>(duration,
            std::max<std::int64_t>(1, rounded(static_cast<std::int64_t>(event.length) * clock * length)));
        return {duration, static_cast<unsigned>(gate), static_cast<int>(event.velocity) - 100, event.velocity != 0};
    }
    static std::int64_t rounded(std::int64_t product) {
        const auto integral = product / (1LL << 23), remainder = product % (1LL << 23);
        return integral + (remainder > (1LL << 22) || (remainder == (1LL << 22) && integral % 2));
    }
    static std::int64_t warp(std::uint64_t position, unsigned swing) {
        const auto first = (1LL << 22) + static_cast<std::int64_t>(swing) * (1LL << 14);
        const auto second = (1LL << 23) - first;
        const auto pairs = position / 131072;
        const auto rest = static_cast<std::int64_t>(position % 131072);
        return static_cast<std::int64_t>(pairs) * 131072 * (1LL << 22) +
            std::min<std::int64_t>(rest, 65536) * first + std::max<std::int64_t>(0, rest - 65536) * second;
    }
    void rebuild() {
        const auto previous = sequence_; const auto previousCount = sequenceCount_;
        std::array<int, 128> notes{}; std::size_t count = 0;
        for (int note = 0; note < 128; ++note) if (held_.test(static_cast<std::size_t>(note))) notes[count++] = note;
        if (settings_.mode == ArpMode::asPlayed)
            std::sort(notes.begin(), notes.begin()+static_cast<std::ptrdiff_t>(count), [this](int a, int b) { return order_[static_cast<std::size_t>(a)] < order_[static_cast<std::size_t>(b)]; });
        sequenceCount_ = 0;
        for (unsigned octave = 0; octave < settings_.octaves; ++octave) for (std::size_t i = 0; i < count; ++i) {
            const int note = notes[i] + static_cast<int>(12 * octave);
            if (note > 127) continue;
            sequence_[sequenceCount_] = note; origins_[sequenceCount_++] = notes[i];
        }
        if (sequenceCount_) noteIndex_ %= sequenceCount_;
        if (settings_.mode == ArpMode::asPlayed && lastPitch_ >= 0 && lastIndex_ < previousCount) {
            bool present = false;
            for (std::size_t i = 0; i < sequenceCount_; ++i) present = present || sequence_[i] == lastPitch_;
            if (!present) {
                std::array<unsigned, 128> available{};
                for (std::size_t i = 0; i < sequenceCount_; ++i) ++available[static_cast<std::size_t>(sequence_[i])];
                std::size_t before = 0;
                for (std::size_t i = 0; i < lastIndex_; ++i) {
                    auto& count = available[static_cast<std::size_t>(previous[i])];
                    if (count) { --count; ++before; }
                }
                lastIndex_ = before;
            }
        }
        dirty_ = false;
    }
    std::size_t nextIndex() {
        if (settings_.mode == ArpMode::random) {
            random_ = static_cast<std::uint32_t>(static_cast<std::uint64_t>(random_) * 48271 % 2147483647);
            return random_ % sequenceCount_;
        }
        if (settings_.mode == ArpMode::asPlayed) {
            if (lastPitch_ < 0) lastIndex_ = 0;
            else if (lastIndex_ >= sequenceCount_ || sequence_[lastIndex_] != lastPitch_)
                for (std::size_t i = 0; i < sequenceCount_; ++i) if (sequence_[i] == lastPitch_) { lastIndex_ = i; break; }
            return (lastIndex_ + 1) % sequenceCount_;
        }
        const auto higher = [&] {
            for (std::size_t i = 0; i < sequenceCount_; ++i) if (sequence_[i] > lastPitch_) return i;
            return sequenceCount_;
        };
        const auto lower = [&] {
            for (std::size_t i = sequenceCount_; i > 0; --i) if (sequence_[i-1] < lastPitch_) return i-1;
            return sequenceCount_;
        };
        if (settings_.mode == ArpMode::down) {
            if (lastPitch_ < 0) return sequenceCount_ - 1;
            const auto next = lower(); return next < sequenceCount_ ? next : sequenceCount_ - 1;
        }
        if (settings_.mode == ArpMode::upDown) {
            auto next = goingDown_ ? lower() : higher();
            if (next == sequenceCount_) {
                goingDown_ = !goingDown_;
                // TI2 retriggers the turning octave for one held key. A
                // chord reverses directly to the next distinct pitch.
                if (repeatTIKeyOctaveEndpoints_ && sequenceCount_ > 1 && held_.count() == 1 &&
                    lastIndex_ < sequenceCount_ && sequence_[lastIndex_] == lastPitch_) return lastIndex_;
                next = goingDown_ ? lower() : higher();
            }
            return next < sequenceCount_ ? next : 0;
        }
        const auto next = higher(); return next < sequenceCount_ ? next : 0;
    }
    struct Scheduled { std::uint64_t due = 0, off = 0; int note = 0, velocity = 0; bool matrix = false; };
    template<class Emit> void schedule(Scheduled event, Emit emit) {
        if (event.due <= time_) {
            if (event.matrix) matrix_ = event.velocity / 127.0;
            else play(event.note, event.velocity, event.off, emit);
            return;
        }
        for (std::size_t i = 0; i < scheduledCount_; ++i)
            if (scheduled_[i].due == event.due && scheduled_[i].matrix == event.matrix && (event.matrix || scheduled_[i].note == event.note)) {
                scheduled_[i] = event; return;
            }
        if (scheduledCount_ == scheduled_.size()) { overflow_ = true; running_ = false; return; }
        auto position = scheduledCount_++;
        while (position && scheduled_[position-1].due > event.due) {
            scheduled_[position] = scheduled_[position-1]; --position;
        }
        scheduled_[position] = event;
    }
    template<class Emit> void play(int note, int velocity, std::uint64_t off, Emit emit) {
        for (std::size_t i = 0; i < playingCount_; ++i) if (playing_[i].note == note) {
            emit(false, note, 0); playing_[i] = playing_[--playingCount_]; break;
        }
        emit(true, note, std::clamp(velocity, 1, 127));
        off = std::max(off, time_ + 1);
        if (playingCount_ < playing_.size()) {
            playing_[playingCount_++] = {note, off};
            // A retrigger may remove the earliest note. Its old deadline still
            // prompts a safe scan without another pass through the chord here.
            nextReleaseCheck_ = std::min(nextReleaseCheck_, off);
        }
    }
    inline static constexpr std::array<unsigned, 18> clocks_{{3,3,6,12,24,48,96,9,18,36,72,8,16,32,64,128,144,192}};
    struct Playing { int note = 0; std::uint64_t off = 0; };
    ArpSettings settings_;
    std::array<Step, 512> program_{};
    std::array<ArpPatternEvent, 512> baseEvents_{};
    std::array<ArpPatternEvent, 32> userEvents_{};
    const ArpPatternLibrary* library_ = nullptr;
    std::size_t userEventCount_ = 0;
    std::uint64_t rawPosition_ = 0;
    unsigned activePattern_ = 64, checkedPattern_ = 64, checkedSwing_ = 0;
    bool checkedPatternPlayable_ = false;
    bool repeatTIKeyOctaveEndpoints_ = false;
    double lengthOffset_ = 0, swingOffset_ = 0, patternOffset_ = 0;
    std::size_t stepCount_ = 0, patternIndex_ = 0, noteIndex_ = 0;
    std::array<std::uint16_t, 128> keys_{};
    std::bitset<128> held_;
    std::array<std::uint64_t, 128> order_{};
    std::array<int, 128> velocities_{};
    std::array<int, 512> sequence_{}, origins_{};
    std::size_t sequenceCount_ = 0;
    std::array<Playing, 128> playing_{};
    std::size_t playingCount_ = 0;
    inline static constexpr std::uint64_t noRelease_ = std::numeric_limits<std::uint64_t>::max();
    std::uint64_t nextReleaseCheck_ = noRelease_;
    std::uint64_t time_ = 0, serial_ = 0;
    std::uint32_t random_ = 1;
    long double nextFrame_ = 0;
    std::uint64_t nextStepFrame_ = 0;
    bool dirty_ = true, running_ = false, goingDown_ = false, overflow_ = false;
    int lastPitch_ = -1;
    std::size_t lastIndex_ = 0;
    std::bitset<128> pendingChord_;
    struct Chord { std::uint64_t start = 0, end = 0; int transpose = 0, velocityOffset = 0; bool active = false; };
    Chord chord_{}, previousChord_{};
    std::array<Scheduled, 4096> scheduled_{};
    std::size_t scheduledCount_ = 0;
    long double lead_ = 0;
    long double previousFramesPerTick_ = 0, leadPerFrame_ = 0;
    double clockRate_ = 0, clockTempo_ = 0;
    double matrix_ = 0;
};
} // namespace virion
