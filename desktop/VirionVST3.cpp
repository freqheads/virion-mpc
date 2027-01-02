#include "DesktopContent.hpp"
#include "DesktopParameters.hpp"
#include "DesktopEdits.hpp"
#include "DesktopPaths.hpp"
#include "DesktopBrowser.hpp"
#include "SoftControlRouting.inc"
#include "virion/native_output_rate.hpp"
#include "virion/preset_io.hpp"
#include "pluginterfaces/base/futils.h"
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/base/ustring.h"
#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivstmidicontrollers.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "public.sdk/source/main/pluginfactory.h"
#include "public.sdk/source/vst/vstaudioeffect.h"
#include "public.sdk/source/vst/vsteditcontroller.h"
#include "base/source/fstreamer.h"
#include "public.sdk/source/vst/utility/stringconvert.h"
#if VIRION_DESKTOP_EDITOR
#include "vstgui/plugin-bindings/vst3editor.h"
#include "EditorBrowser.hpp"
#include "EditorPlot.hpp"
#include "EditorSoftControls.hpp"
#endif

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iomanip>
#include <memory>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>

#if SMTG_OS_WINDOWS
#include "public.sdk/source/main/moduleinit.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace virion::desktop {
namespace {
using namespace Steinberg;
using namespace Steinberg::Vst;
using VstEvent = Steinberg::Vst::Event;

const FUID processorId(0x46685156, 0x4b992788, 0x0e1949ea, 0xa8f24005);
const FUID controllerId(0x46684356, 0x23e15c82, 0x441d443a, 0x8696cbe5);
constexpr ParamID programParameterId = 1000;
constexpr ParamID midiParameterBase = 1100;
constexpr std::size_t maxStateBytes = 256 * 1024;
constexpr int moduleAnchor = 0;

std::filesystem::path contentPath() {
    if (const auto folder = contentOverride(); !folder.empty()) return folder;
#if SMTG_OS_WINDOWS
    std::array<wchar_t, 32768> path{};
    const auto size = GetModuleFileNameW(getPlatformModuleHandle(), path.data(), DWORD(path.size()));
    if (!size || size >= path.size()) return {};
    auto directory = std::filesystem::path(path.data()).parent_path();
#else
    Dl_info module{};
    if (!dladdr(&moduleAnchor, &module) || !module.dli_fname) return {};
    auto directory = std::filesystem::u8path(module.dli_fname).parent_path();
#endif
    // The binary is in Contents/MacOS or Contents/<architecture>.
    if (directory.parent_path().filename() != "Contents") return {};
    return directory.parent_path() / "Resources" / "Content";
}

const Content& desktopContent() {
    static const Content content(contentPath(), userPresetFolder());
    return content;
}

bool supportedMidiController(int controller) noexcept {
    return (controller >= 0 && controller <= 127) ||
           controller == kAfterTouch || controller == kPitchBend;
}

bool isMidiParameter(ParamID id) noexcept {
    return id >= midiParameterBase && id <= midiParameterBase + kPitchBend &&
           supportedMidiController(int(id - midiParameterBase));
}

double normalized(ParamValue value) noexcept {
    return std::clamp(value, 0.0, 1.0);
}

std::size_t programIndex(ParamValue value) {
    const auto steps = int32(desktopContent().programs().size() - 1);
    return std::size_t(FromNormalized(normalized(value), steps));
}

struct State {
    Patch patch;
    std::size_t program = 0;
    unsigned sourceMask = 0;
};

std::optional<State> readState(IBStream* input) {
    if (!input) return {};
    std::array<char, 4096> buffer{};
    std::string bytes;
    for (;;) {
        int32 count = 0;
        const auto result = input->read(buffer.data(), int32(buffer.size()), &count);
        if (count < 0 || count > int32(buffer.size()) || bytes.size() + std::size_t(count) > maxStateBytes)
            return {};
        bytes.append(buffer.data(), std::size_t(count));
        if (count == 0 || result != kResultOk) break;
    }
    std::istringstream stream(bytes);
    std::string tag, program;
    if (!std::getline(stream, tag) || (tag != "VirionVST3State 1" && tag != "VirionVST3State 2") || !std::getline(stream, program))
        return {};
    State state;
    const auto parsed = std::from_chars(program.data(), program.data() + program.size(), state.program);
    if (tag == "VirionVST3State 2") {
        std::string mask;
        if (!std::getline(stream,mask)) return {};
        const auto read=std::from_chars(mask.data(),mask.data()+mask.size(),state.sourceMask);
        if (read.ec!=std::errc{} || read.ptr!=mask.data()+mask.size() || state.sourceMask>7) return {};
    }
    if (parsed.ec != std::errc{} || parsed.ptr != program.data() + program.size() ||
        !loadPreset(stream, state.patch)) return {};
    return state;
}

tresult writeState(IBStream* output, const State& state) {
    if (!output) return kInvalidArgument;
    std::ostringstream stream;
    stream << "VirionVST3State 2\n" << state.program << '\n' << state.sourceMask << '\n';
    if (!saveSparsePreset(stream, state.patch)) return kResultFalse;
    auto bytes = stream.str();
    if (bytes.size() > maxStateBytes) return kResultFalse;
    for (std::size_t offset = 0; offset < bytes.size();) {
        const auto remaining = int32(bytes.size() - offset);
        int32 count = 0;
        if (output->write(bytes.data() + offset, remaining, &count) != kResultOk ||
            count <= 0 || count > remaining) return kResultFalse;
        offset += std::size_t(count);
    }
    return kResultOk;
}

struct AutomationCursor {
    IParamValueQueue* queue = nullptr;
    int32 index = 0;
    int32 offset = 0;
    ParamValue value = 0.;
    bool active = false;

    void advance(int32 frameCount) {
        active = false;
        while (index < queue->getPointCount()) {
            if (queue->getPoint(index++, offset, value) == kResultOk && std::isfinite(value)) {
                offset = std::clamp(offset, int32(0), frameCount);
                active = true;
                break;
            }
        }
    }
};

class Processor final : public AudioEffect {
public:
    Processor() {
        setControllerClass(controllerId);
        processContextRequirements.needTempo();
    }

    static FUnknown* create(void*) { return static_cast<IAudioProcessor*>(new Processor); }

    tresult PLUGIN_API initialize(FUnknown* context) override {
        const auto result = AudioEffect::initialize(context);
        if (result != kResultOk) return result;
        try {
            state_.patch = desktopContent().programs().front().patch;
            snapshot_ = state_;
        } catch (...) {
            return kResultFalse;
        }
        addAudioOutput(STR16("Stereo Out"), SpeakerArr::kStereo);
        addEventInput(STR16("MIDI In"), 16);
        return kResultOk;
    }

    tresult PLUGIN_API setBusArrangements(SpeakerArrangement* inputs, int32 inputCount,
                                          SpeakerArrangement* outputs, int32 outputCount) override {
        if (inputCount != 0 || outputCount != 1 || !outputs || outputs[0] != SpeakerArr::kStereo)
            return kResultFalse;
        return AudioEffect::setBusArrangements(inputs, inputCount, outputs, outputCount);
    }

    tresult PLUGIN_API canProcessSampleSize(int32 sampleSize) override {
        return sampleSize == kSample32 ? kResultTrue : kResultFalse;
    }

    tresult PLUGIN_API setupProcessing(ProcessSetup& setup) override {
        if (setup.symbolicSampleSize != kSample32 || !std::isfinite(setup.sampleRate) ||
            setup.sampleRate < 8000. || setup.sampleRate > 192000.) return kResultFalse;
        try {
            const auto& content = desktopContent();
            const auto engineRate = content.needs48k() ? 48000. : setup.sampleRate;
            auto prepared = std::make_unique<Engine>(engineRate);
            content.prepare(*prepared, engineRate);
            converter_.prepare(setup.sampleRate, content.needs48k());
            engine_ = std::move(prepared);
            // The audio callback is stopped during setup.
            {
                std::lock_guard<std::mutex> lock(stateMutex_);
                if (pending_) {
                    state_ = *pending_;
                    pending_.reset();
                }
            }
            tempo_ = 120.;
            wasPlaying_=false;
            renderable_ = engine_->setPatch(state_.patch,state_.sourceMask);
        } catch (...) {
            engine_.reset();
            return kResultFalse;
        }
        return AudioEffect::setupProcessing(setup);
    }

    tresult PLUGIN_API setActive(TBool active) override {
        if (!active) {
            if (engine_) engine_->panic();
            converter_.reset();
        }
        return AudioEffect::setActive(active);
    }

    uint32 PLUGIN_API getLatencySamples() override { return uint32(converter_.latency()); }
    uint32 PLUGIN_API getTailSamples() override { return kInfiniteTail; }

    tresult PLUGIN_API setState(IBStream* input) override {
        try {
            auto restored = readState(input);
            if (!restored || !desktopContent().supportsSource(restored->patch,restored->sourceMask)) return kResultFalse;
            const std::lock_guard<std::mutex> lock(stateMutex_);
            pending_ = *restored;
            snapshot_ = *restored;
            return kResultOk;
        } catch (...) { return kResultFalse; }
    }

    tresult PLUGIN_API notify(IMessage* message) override {
        if (!message || !message->getMessageID() || std::strcmp(message->getMessageID(), "VirionLoadPatch") != 0)
            return AudioEffect::notify(message);
        try {
            const void* data = nullptr;
            uint32 size = 0;
            auto* attributes = message->getAttributes();
            if (!attributes || attributes->getBinary("patch", data, size) != kResultOk ||
                !data || size == 0 || size > maxStateBytes) return kInvalidArgument;
            std::istringstream input(std::string(static_cast<const char*>(data), size));
            State state;
            if (!loadPreset(input, state.patch) || !desktopContent().supportsSource(state.patch)) return kResultFalse;
            const std::lock_guard<std::mutex> lock(stateMutex_);
            pending_ = state;
            snapshot_ = state;
            return kResultOk;
        } catch (...) { return kResultFalse; }
    }

    tresult PLUGIN_API getState(IBStream* output) override {
        try {
            State copy;
            {
                const std::lock_guard<std::mutex> lock(stateMutex_);
                copy = snapshot_;
            }
            return writeState(output, copy);
        } catch (...) { return kResultFalse; }
    }

    tresult PLUGIN_API process(ProcessData& data) override {
        if (data.numSamples < 0 || data.numInputs != 0 || data.numOutputs < 0 || data.numOutputs > 1)
            return kInvalidArgument;
        const int32 frameCount = data.numSamples;
        float* left = nullptr;
        float* right = nullptr;
        if (frameCount && data.numOutputs == 1) {
            if (!data.outputs || data.symbolicSampleSize != kSample32) return kInvalidArgument;
            if (data.outputs[0].numChannels != 2 || !data.outputs[0].channelBuffers32)
                return kInvalidArgument;
            left = data.outputs[0].channelBuffers32[0];
            right = data.outputs[0].channelBuffers32[1];
            if (!left || !right) return kInvalidArgument;
        }

        takePendingState();
        if (engine_ && data.processContext) {
            const bool playing=(data.processContext->state&ProcessContext::kPlaying)!=0;
            if (wasPlaying_ && !playing) engine_->allNotesOff();
            wasPlaying_=playing;
        }
        if (engine_ && data.processContext && (data.processContext->state & ProcessContext::kTempoValid)
            && std::isfinite(data.processContext->tempo) && data.processContext->tempo > 0.) {
            const auto hostTempo = std::clamp(data.processContext->tempo, 20., 300.);
            if (hostTempo != tempo_) {
                engine_->setTempo(hostTempo);
                tempo_ = hostTempo;
            }
        }

        std::array<AutomationCursor, parameters.size() + kPitchBend + 2> cursors{};
        std::size_t cursorCount = 0;
        if (data.inputParameterChanges) {
            const auto count = data.inputParameterChanges->getParameterCount();
            for (int32 i = 0; i < count && cursorCount < cursors.size(); ++i) {
                auto* queue = data.inputParameterChanges->getParameterData(i);
                if (!queue) continue;
                const auto id = queue->getParameterId();
                if (id != programParameterId && !findParameter(id) && !isMidiParameter(id)) continue;
                auto& cursor = cursors[cursorCount++];
                cursor.queue = queue;
                cursor.advance(frameCount);
            }
        }

        int32 eventIndex = 0;
        const int32 eventCount = data.inputEvents ? data.inputEvents->getEventCount() : 0;
        VstEvent event{};
        const auto nextEvent = [&] {
            while (eventIndex < eventCount) {
                if (data.inputEvents->getEvent(eventIndex++, event) == kResultOk) {
                    event.sampleOffset = std::clamp(event.sampleOffset, int32(0), frameCount);
                    return true;
                }
            }
            return false;
        };
        bool hasEvent = nextEvent();
        int32 position = 0;
        auto cursorEnd = cursors.begin() + cursorCount;
        for (;;) {
            int32 next = hasEvent ? std::max(position, event.sampleOffset) : frameCount;
            for (auto i = cursors.begin(); i != cursorEnd; ++i) {
                if (i->active) next = std::min(next, std::max(position, i->offset));
            }
            render(left, right, position, next);
            position = next;

            std::optional<State> edited;
            bool selectedProgram = false;
            // A program change is the baseline for parameter edits at this offset.
            for (auto i = cursors.begin(); i != cursorEnd; ++i) {
                if (i->queue->getParameterId() != programParameterId) continue;
                while (i->active && i->offset <= position) {
                    const auto program = programIndex(i->value);
                    edited = State{desktopContent().programs()[program].patch, program};
                    selectedProgram = true;
                    i->advance(frameCount);
                }
            }
            for (auto i = cursors.begin(); i != cursorEnd; ++i) {
                const auto id = i->queue->getParameterId();
                if (isMidiParameter(id)) continue;
                while (i->active && i->offset <= position) {
                    if (!edited) edited = state_;
                    applyDesktopEdit(edited->patch, edited->sourceMask, id, normalized(i->value), desktopContent());
                    i->advance(frameCount);
                }
            }
            if (edited && (!engine_ || engine_->setPatch(edited->patch,edited->sourceMask))) {
                state_ = *edited;
                renderable_ = engine_ != nullptr;
                stateDirty_ = true;
                if (selectedProgram && engine_) {
                    engine_->panic();
                    converter_.clearHistory();
                }
            }
            for (auto i = cursors.begin(); i != cursorEnd; ++i) {
                const auto id = i->queue->getParameterId();
                if (!isMidiParameter(id)) continue;
                while (i->active && i->offset <= position) {
                    midiController(int(id - midiParameterBase), normalized(i->value));
                    i->advance(frameCount);
                }
            }
            while (hasEvent && event.sampleOffset <= position) {
                midiEvent(event);
                hasEvent = nextEvent();
            }
            if (position == frameCount) break;
        }
        if (left) {
            const auto silent = [frameCount](const float* channel) {
                return std::none_of(channel, channel + frameCount, [](float value) { return value != 0.f; });
            };
            data.outputs[0].silenceFlags = (silent(left) ? 1u : 0u) | (silent(right) ? 2u : 0u);
        }
        publishState();
        return kResultOk;
    }

private:
    void takePendingState() {
        std::optional<State> restore;
        {
            const std::unique_lock<std::mutex> lock(stateMutex_, std::try_to_lock);
            if (lock && pending_) restore.swap(pending_);
        }
        if (!restore) return;
        state_ = *restore;
        stateDirty_ = false;
        if (engine_) {
            engine_->panic();
            converter_.clearHistory();
            renderable_ = engine_->setPatch(state_.patch,state_.sourceMask);
        }
    }

    void publishState() {
        if (!stateDirty_) return;
        const std::unique_lock<std::mutex> lock(stateMutex_, std::try_to_lock);
        if (lock && !pending_) {
            snapshot_ = state_;
            stateDirty_ = false;
        }
    }

    void render(float* left, float* right, int32 first, int32 end) {
        if (!left || end <= first) return;
        if (!engine_ || !renderable_) {
            std::fill(left + first, left + end, 0.f);
            std::fill(right + first, right + end, 0.f);
            return;
        }
        converter_.render(left + first, right + first, std::size_t(end - first),
                          [this](float* l, float* r, std::size_t frames) { engine_->render(l, r, frames); });
    }

    void midiEvent(const VstEvent& event) {
        if (!engine_ || !renderable_ || event.busIndex != 0) return;
        switch (event.type) {
        case VstEvent::kNoteOnEvent:
            if (std::isfinite(event.noteOn.velocity)) {
                const auto velocity = int(std::lround(normalized(event.noteOn.velocity) * 127.));
                if (velocity == 0) engine_->noteOff(event.noteOn.pitch);
                else engine_->noteOn(event.noteOn.pitch, velocity);
            }
            break;
        case VstEvent::kNoteOffEvent:
            if (std::isfinite(event.noteOff.velocity))
                engine_->noteOff(event.noteOff.pitch, int(std::lround(normalized(event.noteOff.velocity) * 127.)));
            else engine_->noteOff(event.noteOff.pitch);
            break;
        case VstEvent::kPolyPressureEvent:
            // Virion has one patch-level pressure source.
            if (std::isfinite(event.polyPressure.pressure)) engine_->aftertouch(normalized(event.polyPressure.pressure));
            break;
        default: break;
        }
    }

    void midiController(int controller, double value) {
        if (!engine_) return;
        switch (controller) {
        case kPitchBend: engine_->midiPitchBend(value * 2. - 1.); break;
        case kAfterTouch: engine_->aftertouch(value); break;
        default: engine_->midiControllerByte(unsigned(controller),unsigned(std::lround(value*127.))); break;
        }
    }

    bool wasPlaying_=false;
    std::unique_ptr<Engine> engine_;
    NativeOutputRate converter_;
    State state_;
    double tempo_ = 120.;
    bool renderable_ = false;
    bool stateDirty_ = false;
    std::mutex stateMutex_;
    State snapshot_;
    std::optional<State> pending_;
};

class DesktopParameter final : public Steinberg::Vst::Parameter {
public:
    DesktopParameter(const ParameterInfo& info, const virion::desktop::Parameter& descriptor)
        : Steinberg::Vst::Parameter(info), descriptor_(descriptor) {}

    ParamValue toPlain(ParamValue value) const override { return descriptor_.toPlain(value); }
    ParamValue toNormalized(ParamValue value) const override { return descriptor_.toNormalized(value); }

    void toString(ParamValue value, String128 text) const override {
        UString display(text, 128);
        if (const auto* choice = descriptor_.choiceLabel(value)) display.fromAscii(choice);
        else display.printFloat(toPlain(value), descriptor_.steps ? 0 : 2);
    }

    bool fromString(const TChar* text, ParamValue& value) const override {
        if (!text) return false;
        if (descriptor_.steps > 0 && descriptor_.choiceLabel(0.) != nullptr) {
            for (int step = 0; step <= descriptor_.steps; ++step) {
                const auto normalizedStep = double(step) / descriptor_.steps;
                String128 label{};
                toString(normalizedStep, label);
                if (std::u16string_view(text) == std::u16string_view(label)) {
                    value = normalizedStep;
                    return true;
                }
            }
        }
        double plain = 0.;
        if (!UString(const_cast<TChar*>(text), 128).scanFloat(plain) || !std::isfinite(plain)) return false;
        value = toNormalized(plain);
        return true;
    }
private:
    const virion::desktop::Parameter& descriptor_;
};

class Controller final : public EditControllerEx1, public IMidiMapping
#if VIRION_DESKTOP_EDITOR
    , public VSTGUI::VST3EditorDelegate
#endif
{
public:
    static FUnknown* create(void*) { return static_cast<IEditController*>(new Controller); }

    tresult PLUGIN_API initialize(FUnknown* context) override {
        const auto result = EditControllerEx1::initialize(context);
        if (result != kResultOk) return result;
        try {
            const auto& programs = desktopContent().programs();
            addUnit(new Unit(STR16("Virion"), kRootUnitId, kNoParentUnitId, programParameterId));
            auto* list = new ProgramList(STR16("Preset"), programParameterId, kRootUnitId);
            addProgramList(list);
            for (const auto& program : programs) {
                String128 name{};
                StringConvert::convert(program.name, name);
                list->addProgram(name);
            }
            auto* programParameter = list->getParameter();
            programParameter->addRef();
            EditControllerEx1::parameters.addParameter(programParameter);
            auto* page = new StringListParameter(STR16("Editor Page"), 2000, nullptr, ParameterInfo::kIsHidden);
            for (const auto* name : {"Synth", "Filters", "Envelopes", "LFOs", "Matrix", "Arpeggiator", "Effects", "Settings"}) {
                String128 title{};
                UString(title, 128).fromAscii(name);
                page->appendString(title);
            }
            EditControllerEx1::parameters.addParameter(page);
            patch_ = programs.front().patch;
            for (const auto& descriptor : virion::desktop::parameters) {
                ParameterInfo info{};
                info.id = descriptor.id;
                info.unitId = kRootUnitId;
                info.stepCount = descriptor.steps;
                info.flags = descriptor.legacyStorageOnly ? ParameterInfo::kIsHidden : ParameterInfo::kCanAutomate;
                if (descriptor.steps && descriptor.choiceLabel(0.)) info.flags |= ParameterInfo::kIsList;
                info.defaultNormalizedValue = getParameter(programs.front().patch, descriptor.id);
                UString(info.title, 128).fromAscii(descriptor.title);
                UString(info.shortTitle, 128).fromAscii(descriptor.title);
                UString(info.units, 128).fromAscii(descriptor.units);
                EditControllerEx1::parameters.addParameter(new DesktopParameter(info, descriptor));
            }
            for (int cc = 0; cc <= kPitchBend; ++cc) {
                if (!supportedMidiController(cc)) continue;
                const std::string text = cc == kPitchBend ? "MIDI Pitch Bend" :
                    cc == kAfterTouch ? "MIDI Channel Pressure" : "MIDI CC " + std::to_string(cc);
                String128 name{};
                UString(name, 128).fromAscii(text.c_str());
                EditControllerEx1::parameters.addParameter(name, nullptr, 0,
                    cc == kPitchBend ? .5 : cc == 7 ? 1. : 0., ParameterInfo::kIsHidden,
                    midiParameterBase + ParamID(cc));
            }
        } catch (...) {
            return kResultFalse;
        }
        return kResultOk;
    }

    tresult PLUGIN_API setComponentState(IBStream* stream) override {
        try {
            const auto state = readState(stream);
            if (!state || !desktopContent().supportsSource(state->patch,state->sourceMask)) return kResultFalse;
            const auto count = desktopContent().programs().size();
            EditControllerEx1::setParamNormalized(programParameterId,
                state->program < count ? double(state->program) / double(count - 1) : 0.);
            sourceMask_=state->sourceMask;
            updateParameters(state->patch);
            return kResultOk;
        } catch (...) { return kResultFalse; }
    }

    tresult PLUGIN_API getState(IBStream* output) override {
        if (!output) return kInvalidArgument;
        try {
            const auto bytes = encodeBrowserState(browser_, getParamNormalized(2000));
            if (bytes.empty()) return kResultFalse;
            IBStreamer writer(output, kLittleEndian);
            return writer.writeInt32(int32(bytes.size())) && writer.writeRaw(bytes.data(), int32(bytes.size())) == int32(bytes.size()) ?
                kResultOk : kResultFalse;
        } catch (...) { return kResultFalse; }
    }

    tresult PLUGIN_API setState(IBStream* input) override {
        if (!input) return kInvalidArgument;
        try {
            IBStreamer reader(input, kLittleEndian);
            int32 size = 0;
            if (!reader.readInt32(size) || size <= 0 || std::size_t(size) > maximumBrowserStateBytes) return kResultFalse;
            std::string bytes(std::size_t(size), '\0');
            if (reader.readRaw(bytes.data(), size) != size) return kResultFalse;
            auto restored = decodeBrowserState(bytes);
            if (!restored) return kResultFalse;
            browser_ = std::move(restored->settings);
            EditControllerEx1::setParamNormalized(2000, restored->page);
            ++plotRevision_;
            return kResultOk;
        } catch (...) { return kResultFalse; }
    }

    tresult PLUGIN_API setParamNormalized(ParamID id, ParamValue value) override {
        if (!std::isfinite(value)) return kInvalidArgument;
        const auto previous = getParamNormalized(id);
        const auto result = EditControllerEx1::setParamNormalized(id, normalized(value));
        if (result == kResultOk && id == programParameterId && previous != normalized(value)) {
            sourceMask_=0;
            updateParameters(desktopContent().programs()[programIndex(value)].patch);
        }
        else if (result == kResultOk && virion::desktop::findParameter(id)) {
            applyDesktopEdit(patch_, sourceMask_, id, normalized(value), desktopContent());
            updateParameters(patch_);
        }
        if (result == kResultOk && isMidiParameter(id)) ++plotRevision_;
        return result;
    }

#if VIRION_DESKTOP_EDITOR
    IPlugView* PLUGIN_API createView(FIDString name) override {
        if (!name || std::strcmp(name, ViewType::kEditor) != 0) return nullptr;
        auto* editor = new VSTGUI::VST3Editor(this, "view", "virion.uidesc");
        editor->setAllowedZoomFactors({.75, 1., 1.25, 1.5, 2.});
        return editor;
    }

    bool isPrivateParameter(const ParamID id) override { return id == 2000; }

    VSTGUI::IController* createSubController(VSTGUI::UTF8StringPtr name, const VSTGUI::IUIDescription*,
                                             VSTGUI::VST3Editor*) override {
        if (!name) return nullptr;
        if (std::strcmp(name,"PresetBrowser")==0) return new EditorBrowser<Controller>(*this);
        if (std::strcmp(name,"SoftControls")==0) return new EditorSoftControls<Controller>(*this);
        return nullptr;
    }

    VSTGUI::CView* createCustomView(VSTGUI::UTF8StringPtr name, const VSTGUI::UIAttributes&,
                                     const VSTGUI::IUIDescription*, VSTGUI::VST3Editor*) override {
        if (!name) return nullptr;
        for (unsigned index = 0; index < 3; ++index)
            if (std::string(name) == "PlotSource" + std::to_string(index)) return new EditorPlot<Controller>(*this, PlotKind::source, index);
        for (unsigned index = 0; index < 2; ++index) {
            if (std::string(name) == "PlotFilter" + std::to_string(index)) return new EditorPlot<Controller>(*this, PlotKind::filter, index);
            if (std::string(name) == "PlotLfo" + std::to_string(index)) return new EditorPlot<Controller>(*this, PlotKind::lfo, index);
        }
        for (unsigned index = 0; index < 4; ++index)
            if (std::string(name) == "PlotEnvelope" + std::to_string(index)) return new EditorPlot<Controller>(*this, PlotKind::envelope, index);
        return std::strcmp(name, "PlotEqualizer") == 0 ? new EditorPlot<Controller>(*this, PlotKind::equalizer, 0) : nullptr;
    }
#endif

    int softParameter(unsigned slot) const {
        if (slot >= 3) return -1;
        const soft_controls::Context context{patch_, desktopContent(),sourceMask_};
        const auto target = context.softSoundTarget(int(slot));
        if (target <= -2) {
            const auto controller = unsigned(-2-target);
            const auto cc = controller == 13 ? unsigned(kAfterTouch) : controller == 14 ? 7u : tiMatrixControllers[controller];
            return int(midiParameterBase + cc);
        }
        return target >= 0 && virion::desktop::findParameter(unsigned(10000+target)) ? 10000+target : -1;
    }
    std::string softCaption(unsigned slot) const {
        if (!browser_.softNames[slot].empty()) return browser_.softNames[slot];
        const soft_controls::Context context{patch_, desktopContent(),sourceMask_};
        const auto caption = context.resolveSoftKnobCaption(context.softAssignment(int(slot)));
        return std::string(caption.name ? caption.name : "") + caption.suffix;
    }
    std::string softReadout(unsigned slot) {
        const auto target = softParameter(slot);
        if (target < 0) return patch_.tiModulation.softDestinations[slot] ? "Unavailable" : "Off";
        if (isMidiParameter(unsigned(target))) return std::to_string(std::lround(getParamNormalized(unsigned(target))*127.));
        String128 text{};
        if (getParamStringByValue(unsigned(target),getParamNormalized(unsigned(target)),text)!=kResultOk) return {};
        return StringConvert::convert(text);
    }
    void editSoftParameter(unsigned slot, unsigned target, double value) {
        if (target != unsigned(softParameter(slot))) return;
        // Classic Wave Select has 64 discrete original single-cycle indices.
        const auto code=patch_.tiModulation.softDestinations[slot];
        if ((code==32 || code==36) && (target==14341 || target==14342)) value=std::round(value*63.)/63.;
        if (setParamNormalized(target,value)==kResultOk) performEdit(target,getParamNormalized(target));
    }

    std::uint64_t plotRevision() const noexcept { return plotRevision_; }
    unsigned plotSourceMask() const noexcept {return sourceMask_;}
    const Patch& plotPatch() const noexcept { return patch_; }
    const Content& plotContent() const { return desktopContent(); }
    Engine& plotEngine() {
        if (!plotEngine_) {
            auto preview = std::make_unique<Engine>(48000.);
            desktopContent().prepare(*preview, 48000.);
            plotEngine_ = std::move(preview);
        }
        return *plotEngine_;
    }

    void editorSettingsChanged() {++plotRevision_;setDirty(true);}
    BrowserSettings& browserSettings() noexcept { return browser_; }
    const std::vector<Program>& programs() const noexcept { return desktopContent().programs(); }
    const Program& currentProgramEntry() { return programs()[programIndex(getParamNormalized(programParameterId))]; }

    void clearMatrixRow(unsigned row) {
        if (row>=6) return;
        const auto& slot=soft_controls::kTIRawMatrixSlots[row];
        std::array<int,7> fields{{slot.source,slot.destinations[0],slot.amounts[0],slot.destinations[1],slot.amounts[1],slot.destinations[2],slot.amounts[2]}};
        for(const auto field:fields) {
            const auto id=unsigned(10000+field);
            const auto* descriptor=virion::desktop::findParameter(id);
            if (!descriptor) continue;
            const auto value=descriptor->toNormalized(0.);
            beginEdit(id); setParamNormalized(id,value); performEdit(id,value); endEdit(id);
        }
    }

    void selectProgram(std::size_t index) {
        if (index >= programs().size()) return;
        const auto value = double(index) / double(programs().size() - 1);
        sourceMask_=0;
        beginEdit(programParameterId);
        setParamNormalized(programParameterId, value);
        updateParameters(programs()[index].patch);
        performEdit(programParameterId, value);
        endEdit(programParameterId);
    }

    bool savePatchFile(const std::filesystem::path& path) const {
        std::ofstream output(path, std::ios::binary);
        return output && saveSparsePreset(output, patch_);
    }

    bool loadPatchFile(const std::filesystem::path& path) {
        try {
            std::error_code error;
            const auto size = std::filesystem::file_size(path, error);
            if (error || size > maxStateBytes) return false;
            std::ifstream input(path, std::ios::binary);
            Patch patch;
            if (!input || !loadPreset(input, patch) || !desktopContent().canPlay(patch)) return false;
            std::ostringstream output;
            if (!saveSparsePreset(output, patch)) return false;
            const auto bytes = output.str();
            auto message = owned(allocateMessage());
            if (!message) return false;
            message->setMessageID("VirionLoadPatch");
            if (message->getAttributes()->setBinary("patch", bytes.data(), uint32(bytes.size())) != kResultOk ||
                sendMessage(message) != kResultOk) return false;
            EditControllerEx1::setParamNormalized(programParameterId, 0.);
            sourceMask_=0;
            updateParameters(patch);
            return true;
        } catch (...) { return false; }
    }

    tresult PLUGIN_API getMidiControllerAssignment(int32 bus, int16 channel, CtrlNumber cc,
                                                    ParamID& id) override {
        if (bus != 0 || channel < 0 || channel >= 16 || !supportedMidiController(cc)) return kResultFalse;
        id = midiParameterBase + ParamID(cc);
        return kResultOk;
    }

    tresult PLUGIN_API getUnitByBus(MediaType type, BusDirection direction, int32 bus,
                                     int32 channel, UnitID& unit) override {
        if (type != kEvent || direction != kInput || bus != 0 || channel < 0 || channel >= 16)
            return kResultFalse;
        unit = kRootUnitId;
        return kResultOk;
    }

    OBJ_METHODS(Controller, EditControllerEx1)
    DEFINE_INTERFACES
        DEF_INTERFACE(IMidiMapping)
    END_DEFINE_INTERFACES(EditControllerEx1)
    REFCOUNT_METHODS(EditControllerEx1)

private:
    void updateParameters(const Patch& patch) {
        patch_ = patch;
        for (const auto& descriptor : virion::desktop::parameters)
            EditControllerEx1::setParamNormalized(descriptor.id, getParameter(patch, descriptor.id));
        ++plotRevision_;
        // Legacy and MPC controls can address the same sound field. Tell the
        // host to invalidate its value caches after publishing the complete
        // projection; otherwise a saved stale alias can overwrite a restored
        // edit even though the controller's own values are already correct.
        if (componentHandler) componentHandler->restartComponent(kParamValuesChanged);
    }
    Patch patch_;
    unsigned sourceMask_=0;
    BrowserSettings browser_;
    std::uint64_t plotRevision_ = 0;
    std::unique_ptr<Engine> plotEngine_;
};
} // namespace
} // namespace virion::desktop

#ifndef VIRION_VST3_VERSION
#define VIRION_VST3_VERSION "0.1.0"
#endif

using namespace Steinberg;
using namespace Steinberg::Vst;
using namespace virion::desktop;
BEGIN_FACTORY_DEF("FreqHeads", "https://github.com/freqheads/virion-vst", "")
    DEF_CLASS2(INLINE_UID_FROM_FUID(processorId), PClassInfo::kManyInstances, kVstAudioEffectClass,
               "Virion", 0, PlugType::kInstrumentSynth, VIRION_VST3_VERSION, kVstVersionString, Processor::create)
    DEF_CLASS2(INLINE_UID_FROM_FUID(controllerId), PClassInfo::kManyInstances, kVstComponentControllerClass,
               "Virion Controller", 0, "", VIRION_VST3_VERSION, kVstVersionString, Controller::create)
END_FACTORY
