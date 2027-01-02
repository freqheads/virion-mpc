#pragma once

#include "DesktopContent.hpp"
#include "../mpc/Virion/src/Visuals.hpp"
#include "../mpc/Virion/src/StoredFilterPlot.hpp"
#include "../mpc/Virion/src/EqResponse.hpp"
#include "SourcePlotKernels.inc"

namespace virion::desktop {

enum class PlotKind { source, filter, lfo, envelope, equalizer };
struct PlotLine { std::vector<float> levels; bool highlighted = true; };
struct PlotData { std::vector<PlotLine> lines; bool available = false; };

inline plot_source::TableSource plotTable(const Content& content, unsigned id) {
    if (id >= WavetableLibrary::tableCount) return {};
    const auto* decoded = content.nativeWaves();
    const bool hasDecoded = decoded && decoded->has(id);
    const auto& sampled = content.sampledWaves().tables[id];
    const auto* table = sampled.ready() ? &sampled : nullptr;
    return {hasDecoded && (content.oscillatorTables() || !table) ? decoded : nullptr, table, id};
}

// These previews use the same native oscillator, envelope and coefficient
// models as MPC. Their Engine is owned by the editor, never the audio callback.
inline PlotData makePlot(const Patch& original, const Content& content, Engine& preview,
                         PlotKind kind, unsigned index, unsigned sourceMask=0) {
    const auto patch = sanitized(original, 48000.);
    PlotData result;
    if (!preview.setPatch(patch,sourceMask)) return result;
    result.available = true;
    constexpr double rate = 48000.;
    if (kind == PlotKind::source) {
        if (index >= 3) return {};
        const auto source = unsigned(virion_visual::waveformSource(patch, int(index)));
        const auto wave = source == 0 ? patch.oscillator1 : source == 1 ? patch.oscillator2 : patch.oscillator3;
        if (wave == Waveform::wavetable) {
            const auto table = plotTable(content, patch.wavetableIds[source]);
            if (!table.frames()) return {};
            if (table.frames() > 1) for (unsigned layer = 0; layer < 8; ++layer) {
                const auto position = layer / 7.;
                PlotLine line; line.highlighted = false; line.levels.resize(97);
                for (unsigned point = 0; point < 97; ++point)
                    line.levels[point] = float(plot_source::tableProjection(
                        table.sample(patch, source, point / 96., position, true), position));
                result.lines.push_back(std::move(line));
            }
            PlotLine active; active.levels.resize(97);
            const auto position = patch.wavetablePositions[source];
            for (unsigned point = 0; point < 97; ++point)
                active.levels[point] = float(plot_source::tableProjection(
                    table.sample(patch, source, point / 96., position), position));
            result.lines.push_back(std::move(active));
        } else {
            PlotLine line; line.levels.resize(97);
            if (wave == Waveform::saw && patch.ti2HyperSaw[source]) {
                if (!content.oscillatorTables()) return {};
                plot_source::hyperSawScope(line.levels.data(), *content.oscillatorTables(),
                    patch.hyperDensity[source], patch.hyperSpread[source], patch.hyperSync[source]);
            } else {
                plot_source::curve(line.levels.data(), 96, [&](int point, int count) {
                    return virion_visual::wave(patch, int(index), std::fmod(double(point) * 4 / count, 1.),
                        content.sampledWaves(), content.classicWaves(), content.oscillatorTables());
                }, true, true);
            }
            result.lines.push_back(std::move(line));
        }
    } else if (kind == PlotKind::filter) {
        if (index >= 2) return {};
        const auto model = preview.staticFilterDisplay(patch, index, rate);
        Filter filter;
        const bool recovered = preview.configureStaticFilter(filter, model);
        const virion_visual::filter_plot::Response response(filter, model.mode, model.cutoff, model.resonance,
                                                            rate, model.cascade, recovered);
        virion_visual::filter_plot::Axis axis; axis.updateRate(rate);
        PlotLine line; line.levels.resize(289);
        for (unsigned point = 0; point < 289; ++point)
            line.levels[point] = float(virion_visual::filterResponseLevel(response(axis.atBin(int(point)))));
        result.lines.push_back(std::move(line));
    } else if (kind == PlotKind::lfo) {
        if (index >= 2) return {};
        PlotLine line; line.levels.resize(97);
        const auto wave = tiLfoWaveform(patch.lfos[index].waveform, patch.tiModulation.lfos[index].extraWave);
        plot_source::lfoScope(line.levels.data(), wave, content.oscillatorTables());
        result.lines.push_back(std::move(line));
    } else if (kind == PlotKind::equalizer) {
        const auto bands = Effects::baseEqualizerCoefficients(patch, rate, content.equalizerTables());
        PlotLine line; line.levels.resize(4097);
        for (unsigned point = 0; point < 4097; ++point)
            line.levels[point] = virion_visual::equalizerLevel(bands,
                virion_visual::equalizerDelay(virion_visual::equalizerFrequencyAt(point / 4096.), rate));
        result.lines.push_back(std::move(line));
    } else {
        if (index >= 4) return {};
        const auto& settings = index == 0 ? patch.amplitude : index == 1 ? patch.filterEnvelope : patch.modulationEnvelopes[index - 2];
        Envelope envelope;
        EnvelopeRates rates = prepareEnvelopeRates(settings, rate);
        ti2::EnvelopeParameters native;
        const auto* tables = content.envelopeTables();
        if (index < 2 && (index == 0 ? patch.ti2Amplitude : patch.ti2FilterEnvelope)) {
            if (!tables) return {};
            auto raw = index == 0 ? patch.ti2AmplitudeControls : patch.ti2FilterEnvelopeControls;
            if (index == 1) raw[3] = patch.filterEnvelopeSlope;
            native = index == 0 ? ti2::envelopeParameters(*tables, raw, 0x3e8000) :
                                  ti2::filterEnvelopeParameters(*tables, raw, 0x3e8000);
            envelope.configureTI2(&native);
        } else if (index >= 2) {
            static const ti2::EnvelopeTables empty;
            const plot_source::ModulationEnvelopeContext context{tables != nullptr, tables ? *tables : empty, rate};
            rates.sustainStep = context.modulationSustainStep(patch.modulationEnvelopeSlopes[index - 2]);
        }
        const double duration = std::clamp(settings.attack + settings.decay + settings.release + 1., 2., 8.);
        const auto frames = unsigned(std::lround(duration * rate));
        const auto release = unsigned(std::lround(frames * .65));
        envelope.start();
        unsigned processed = 0;
        double level = 0.;
        PlotLine line; line.levels.resize(97);
        for (unsigned point = 0; point < 97; ++point) {
            const auto target = unsigned(std::lround(double(point) * frames / 96));
            while (processed < target) {
                if (processed == release) envelope.stop(settings.release, rate);
                level = envelope.process(settings, rates);
                ++processed;
            }
            line.levels[point] = float(std::clamp(level, 0., 1.));
        }
        result.lines.push_back(std::move(line));
    }
    return result;
}

} // namespace virion::desktop
