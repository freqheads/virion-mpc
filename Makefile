CXX ?= c++
CXXFLAGS ?= -O2 -std=c++17 -Wall -Wextra -Werror -pedantic
# Override DSP_LAB_INCLUDE for a CMake-only header installation.
DSP_LAB_INCLUDE ?= $(shell "$(PYTHON)" -c 'from dsp_lab.cpp import get_include; print(get_include())')
CPPFLAGS += -Iinclude -I"$(DSP_LAB_INCLUDE)"
PYTHON ?= python3

.PHONY: all test demo clean comparison-test comparison-suite source-packet-test phase-consistency-test
all test: build/ti2-fine-runtime-test build/ti2-source-history-test build/ti2-classic-cycle-shapes-test
# Keep shared-header edits/pin upgrades visible to incremental make builds.
# Escape spaces in each dependency path, preserving the list separators.
dsp_lab_empty :=
dsp_lab_space := $(dsp_lab_empty) $(dsp_lab_empty)
dsp_lab_dependency_dir := $(subst $(dsp_lab_space),\$(dsp_lab_space),$(DSP_LAB_INCLUDE))/dsp_lab
DSP_LAB_RUNTIME_HEADERS := runtime.hpp runtime_delay.hpp runtime_dynamics.hpp runtime_fft.hpp runtime_filters.hpp runtime_limiter.hpp runtime_smoothing.hpp
HEADERS := $(wildcard include/virion/*.hpp) $(addprefix $(dsp_lab_dependency_dir)/,$(DSP_LAB_RUNTIME_HEADERS))
all: build/ti2-classic-cycle-test build/ti2-classic-cycle-engine-test build/ti2-fine-state-test build/ti2-classic-pitch-test build/classic-keyfollow-test build/legacy-unison-import-test build/native-output-rate-test build/serial-filter-balance-test build/effects-test build/ti2-section-gain-test build/patch-update-test build/ti2-classic-test build/ti2-oscillator-engine-test build/ti2-filter-test build/ti2-envelope-engine-test build/ti2-kernel-test build/ti2-envelope-tables-test build/virus-import-test build/sysex-test build/wave-tool build/wavetable-test build/arpeggiator-test build/virus-bank-test build/oscillator-stack-test build/benchmark build/triangle-test build/engine-test build/features-test build/preset-test build/render-demo build/preset-tool build/render-sequence build/classic-shape-test

build:
	mkdir -p $@

build/ti2-fine-runtime-test: tests/ti2_fine_runtime_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/ti2-source-history-test: tests/ti2_source_history_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/ti2-classic-cycle-shapes-test: tests/ti2_classic_cycle_shapes_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/ti2-classic-cycle-test: tests/ti2_classic_cycle_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/ti2-classic-cycle-engine-test: tests/ti2_classic_cycle_engine_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/ti2-fine-state-test: tests/ti2_fine_state_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/ti2-section-gain-test: tests/ti2_section_gain_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/patch-update-test: tests/patch_update_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/engine-test: tests/engine_test.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

build/benchmark: scripts/benchmark.cpp scripts/patch_files.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

build/wave-tool: scripts/wave_tool.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

build/wavetable-test: tests/wavetable_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/arpeggiator-test: tests/arpeggiator_test.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

build/virus-bank-test: tests/virus_bank_test.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

build/oscillator-stack-test: tests/oscillator_stack_test.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

build/triangle-test: tests/triangle_test.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

build/features-test: tests/features_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/preset-test: tests/preset_test.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

build/render-demo: scripts/render_demo.cpp scripts/patch_files.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

build/render-sequence: scripts/render_sequence.cpp scripts/patch_files.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

build/preset-tool: scripts/preset_tool.cpp scripts/patch_files.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

build/sysex-test: tests/sysex_test.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

test: build/ti2-classic-cycle-test build/ti2-classic-cycle-engine-test build/ti2-fine-state-test build/ti2-classic-pitch-test build/classic-keyfollow-test build/legacy-unison-import-test build/native-output-rate-test build/serial-filter-balance-test build/effects-test build/ti2-section-gain-test build/patch-update-test build/ti2-classic-test build/ti2-oscillator-engine-test build/benchmark build/ti2-filter-test build/ti2-envelope-engine-test build/ti2-kernel-test build/ti2-envelope-tables-test build/render-sequence build/virus-import-test build/sysex-test build/render-demo build/preset-tool build/wavetable-test build/arpeggiator-test build/virus-bank-test build/oscillator-stack-test build/triangle-test build/engine-test build/features-test build/preset-test build/classic-shape-test build/wave-tool
	./build/ti2-classic-cycle-test
	./build/ti2-fine-runtime-test
	./build/ti2-source-history-test
	./build/ti2-classic-cycle-shapes-test
	./build/ti2-classic-cycle-engine-test
	./build/classic-shape-test
	./build/ti2-fine-state-test
	./build/ti2-classic-pitch-test
	./build/classic-keyfollow-test
	./build/native-output-rate-test
	./build/ti2-section-gain-test
	./build/patch-update-test
	./build/legacy-unison-import-test
	./build/serial-filter-balance-test
	./build/effects-test
	./build/ti2-effect-send-test
	./build/ti2-classic-test
	./build/ti2-oscillator-engine-test
	./build/ti2-filter-test
	./build/ti2-envelope-engine-test
	./build/ti2-kernel-test
	./build/ti2-envelope-tables-test
	./build/wavetable-test
	./build/arpeggiator-test
	./build/virus-bank-test
	./build/oscillator-stack-test
	./build/triangle-test
	./build/engine-test
	./build/features-test
	./build/preset-test
	./build/sysex-test
	./build/virus-import-test
	"$(PYTHON)" tests/cli_test.py
	"$(PYTHON)" tests/effect_extraction_test.py

demo: build/render-demo
	./build/render-demo build/virion-engine-pad.wav pad
	./build/render-demo build/virion-engine-pluck.wav pluck
	./build/render-demo build/virion-engine-motion.wav motion

clean:
	rm -rf build

comparison-test: all
	"$(PYTHON)" tests/comparison_test.py
	"$(PYTHON)" tests/bank_test.py
	"$(PYTHON)" tests/wave_import_test.py
	"$(PYTHON)" tests/reference_pipeline_test.py
	"$(PYTHON)" tests/experiment_campaign_test.py
	"$(PYTHON)" tests/campaign_candidate_test.py
	"$(PYTHON)" tests/osc_filter_ablation_test.py
	"$(PYTHON)" tests/source_isolation_test.py
	"$(PYTHON)" tests/edm_source_isolation_test.py
	"$(PYTHON)" tests/source_filter_isolation_test.py
	"$(PYTHON)" tests/source_filter_mechanism_test.py
	"$(PYTHON)" tests/source_filter_campaign_test.py
	"$(PYTHON)" tests/edm_phase_timing_test.py
	"$(PYTHON)" tests/source_cli_test.py

comparison-suite: all
	"$(PYTHON)" comparison/suite.py build/comparison

# Optional research tooling: install requirements-dsp-lab.txt first.
source-packet-test:
	"$(PYTHON)" tests/ti2_source_packets_test.py

# Optional phase research package adds the shared phase_evolution API.
phase-consistency-test:
	"$(PYTHON)" tests/ti2_phase_consistency_test.py

build/virus-import-test: tests/virus_import_test.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

build/ti2-kernel-test: tests/ti2_kernel_test.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

build/ti2-envelope-tables-test: tests/ti2_envelope_tables_test.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

build/ti2-envelope-engine-test: tests/ti2_envelope_engine_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/ti2-filter-test: tests/ti2_filter_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/ti2-oscillator-engine-test: tests/ti2_oscillator_engine_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/verify-wavetable-samples: research/verify_wavetable_samples.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

build/ti2-classic-test: tests/ti2_classic_test.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

build/effects-test: tests/effects_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/serial-filter-balance-test: tests/serial_filter_balance_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/native-output-rate-test: tests/native_output_rate_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/legacy-unison-import-test: tests/legacy_unison_import_test.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

build/classic-keyfollow-test: tests/classic_keyfollow_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/ti2-classic-pitch-test: tests/ti2_classic_pitch_test.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

build/classic-shape-test: tests/classic_shape_test.cpp mpc/Virion/src/Visuals.hpp mpc/Virion/src/FilterVisualResponse.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

all test: build/ti2-effect-send-test
build/ti2-effect-send-test: tests/ti2_effect_send_test.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@
