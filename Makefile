CXX ?= c++
CXXFLAGS ?= -O2 -std=c++17 -Wall -Wextra -Werror -pedantic
# Override DSP_LAB_INCLUDE for a CMake-only header installation.
DSP_LAB_INCLUDE ?= $(shell "$(PYTHON)" -c 'from dsp_lab.cpp import get_include; print(get_include())')
CPPFLAGS += -Iinclude -I"$(DSP_LAB_INCLUDE)"
PYTHON ?= python3

.PHONY: all test demo clean comparison-test comparison-suite source-packet-test phase-consistency-test vital-test vital-prototype vital-source-check
all test: build/effect-bypass-test
all test: build/ti-velocity-controls-test
all test: build/ti-unison-lfo-phase-test
all test: build/ti2-phaser-words-test build/ti2-phaser-tables-test build/ti2-phaser-control-words-test build/ti2-phaser-test build/ti2-phaser-runtime-test
all test: build/ti-initial-phase-modulation-test
all test: build/legacy-parameter-upgrade-test
all test: build/imported-classic-chorus-test
all test: build/imported-classic-chorus-history-test
all test: build/imported-expanded-bp-test
all test: build/imported-expanded-fx-chain-test
all test: build/imported-room-send-test
all test: build/ti2-effect-wave-shaper-test
all test: build/static-equalizer-test build/independent-filter2-test
all test: build/ti-mix-gain-test
all test: build/ti2-osc3-pwm-test build/ti2-osc3-transition-test

all test: build/ti2-fine-runtime-test build/ti2-source-history-test build/ti2-classic-cycle-shapes-test
all test: build/vital-wavetable-default-test
all test: build/key-mode-test
all test: build/paired-filter-test
all test: build/polyphony-budget-test
all test: build/rhythm-delay-stability-test
all test: build/unison-audio-sharing-test
all test: build/legacy-ring-import-test
all test: build/ti2-rectifier-equalizer-order-test build/mono-lfo-clock-test build/ti2-equalizer-order-test build/ti2-equalizer-controls-test build/ti2-classic-delay-test build/ti2-routed-delay-test
all test: build/static-classic-fm-test build/ti2-noise-curve-test
all test: build/ti2-oscillator-volume-modulation-test build/ti2-room-reverb-test build/ti2-saturation-drive-test build/ti2-analog-drive-test
all test: build/ti2-lfo1-section-word-test build/ti2-lfo1-section-source-test build/ti2-lfo1-section-consumer-test
all test: build/ti2-lfo-triangle-envelope-test build/ti2-classic-multitap-send-test build/ti2-arp-phaser-frequency-test build/ti2-classic-bandwidth-test
all test: build/ti2-lfo-saw-test
all test: build/ti2-digital-highpass-order-test
all test: build/ti2-triangle-wavetable-index-test
all test: build/ti2-triangle-equalizer-frequency-test build/ti2-triangle-fixed-cutoff-test build/ti2-arp-phaser-fractional-test
# Keep shared-header edits/pin upgrades visible to incremental make builds.
# Escape spaces in each dependency path, preserving the list separators.
dsp_lab_empty :=
dsp_lab_space := $(dsp_lab_empty) $(dsp_lab_empty)
dsp_lab_dependency_dir := $(subst $(dsp_lab_space),\$(dsp_lab_space),$(DSP_LAB_INCLUDE))/dsp_lab
DSP_LAB_RUNTIME_HEADERS := words.hpp runtime_integer.hpp runtime_clock.hpp runtime_event_clock.hpp runtime_addressing.hpp runtime_memory.hpp runtime_accumulator_flags.hpp runtime_division.hpp runtime.hpp runtime_delay.hpp runtime_dynamics.hpp runtime_fft.hpp runtime_filters.hpp runtime_fixed_filters.hpp runtime_fixed_interpolation.hpp runtime_limiter.hpp runtime_smoothing.hpp
HEADERS := $(wildcard include/virion/*.hpp) $(addprefix $(dsp_lab_dependency_dir)/,$(DSP_LAB_RUNTIME_HEADERS))
# Original-behavior components stay in the ordinary native regression gate.
# Firmware/interpreter qualification is a separate, private-resource cohort.
TI2_COMPLETION_SOURCES := $(wildcard tests/ti2_control_*_test.cpp tests/ti2_character_*_test.cpp tests/ti2_filterbank_controls_test.cpp tests/ti2_filterbank_comb_test.cpp tests/ti2_distortion_classic_word_test.cpp tests/ti2_distortion_classic_graph_test.cpp tests/ti2_distortion_common_graph_test.cpp tests/ti2_distortion_rate_test.cpp tests/ti2_classic_delay_word_test.cpp tests/ti2_classic_reverb_test.cpp tests/ti2_channel_volume_test.cpp tests/ti2_performance_controllers_test.cpp tests/ti2_performance_matrix_engine_test.cpp tests/ti2_musical_clock_test.cpp tests/ti2_insert_bus_test.cpp tests/ti2_voice_gain_test.cpp tests/ti2_graph_clock_test.cpp tests/ti2_program_owners_test.cpp tests/ti2_controller_lifecycle_test.cpp tests/ti2_biquad_denominator_test.cpp tests/ti2_filterbank_xfade_test.cpp tests/ti2_voice_control_test.cpp tests/ti2_voice_two_pass_test.cpp tests/ti2_amp_envelope_owner_test.cpp tests/ti2_patch_volume_state_test.cpp tests/ti2_matrix_target_test.cpp tests/ti2_lfo_word_source_test.cpp tests/ti2_postmix_test.cpp tests/ti2_engine_word_bus_test.cpp tests/ti2_voice_vector_context_test.cpp tests/ti2_voice_work_owner_test.cpp tests/ti2_singleton_event_owner_test.cpp tests/ti2_phase_history_test.cpp tests/ti2_word_output_test.cpp tests/ti2_filter_coefficient_owner_test.cpp tests/ti2_source_owner_test.cpp tests/ti2_graph_budget_test.cpp tests/ti2_main_highpass_test.cpp tests/ti2_work_retirement_test.cpp tests/ti2_quality_owner_test.cpp tests/ti2_graph_budget_owners_test.cpp tests/ti2_part_control_owner_test.cpp tests/ti2_oscillator_source_init_test.cpp tests/ti2_primary_word_ingress_test.cpp tests/ti2_lfo_control_owner_test.cpp tests/ti2_primary_control_frontend_test.cpp tests/ti2_resource_completion_test.cpp tests/ti2_lfo_clock_owner_test.cpp tests/ti2_primary_saw_word_test.cpp tests/ti2_primary_saw_source_test.cpp tests/ti2_analog_boost_word_test.cpp tests/ti2_lfo_remaining_wave_test.cpp tests/ti2_primary_coupled_source_test.cpp tests/ti2_primary_coupled_word_test.cpp tests/ti2_primary_control_receivers_test.cpp tests/ti2_shared_noise_owner_test.cpp tests/ti2_matrix_word_source_test.cpp tests/ti2_filterbank_vowel_test.cpp tests/ti2_primary_pitch_range_test.cpp tests/ti2_filterbank_ring_test.cpp tests/ti2_matrix_primary_receivers_test.cpp tests/ti2_noise_color_test.cpp tests/ti2_matrix_source_receivers_test.cpp tests/ti2_fx_global_owner_test.cpp tests/ti2_filterbank_frequency_shift_test.cpp)
TI2_COMPLETION_SOURCES += tests/ti2_canonical_primary_source_test.cpp tests/ti2_canonical_classic_filter_test.cpp tests/ti2_canonical_filter_voice_test.cpp tests/ti2_canonical_midi_output_test.cpp tests/ti2_canonical_note_live_test.cpp tests/ti2_note_call_context_test.cpp tests/ti2_canonical_source_voice_init_test.cpp tests/ti2_note_owner_test.cpp tests/ti2_canonical_source_init_test.cpp tests/ti2_canonical_live_controls_test.cpp tests/ti2_canonical_control_receivers_test.cpp tests/ti2_physical_note_control_test.cpp tests/ti2_auxiliary_receivers_test.cpp tests/ti2_canonical_startup_test.cpp tests/ti2_live_queue_adoption_test.cpp tests/ti2_program_context_test.cpp tests/ti2_arpeggiator_test.cpp tests/ti2_live_controls_test.cpp tests/ti2_live_parameter_bindings_test.cpp tests/ti2_canonical_memory_test.cpp tests/ti2_compiled_source_test.cpp tests/ti2_descriptor_compiler_test.cpp tests/ti2_filter_routing_words_test.cpp tests/ti2_filterbank_comb_memory_test.cpp tests/ti2_program_code_relocation_test.cpp tests/ti2_source_bindings_test.cpp tests/ti2_wave_cache_fft_test.cpp tests/ti2_wave_cache_producer_test.cpp tests/ti2_wave_cache_service_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_lfo_custom_canonical_test.cpp tests/ti2_canonical_midi_router_test.cpp tests/ti2_canonical_voice_chain_test.cpp tests/ti2_canonical_voice_noise_test.cpp tests/ti2_original_parameters_test.cpp tests/ti2_envelope_parameters_test.cpp tests/ti2_canonical_voice_envelope_test.cpp tests/ti2_canonical_voice_controls_test.cpp tests/ti2_canonical_primary_frontend_test.cpp tests/ti2_canonical_source_cache_test.cpp tests/ti2_canonical_third_source_test.cpp tests/ti2_canonical_voice_graph_test.cpp tests/ti2_canonical_voice_replay_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_canonical_receiver_registry_test.cpp tests/ti2_canonical_receiver_services_test.cpp tests/ti2_canonical_boot_defaults_test.cpp tests/ti2_canonical_control_ingress_test.cpp tests/ti2_canonical_input_mixer_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_canonical_full_voice_initialization_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_canonical_special_keyboard_test.cpp tests/ti2_canonical_arpeggiator_input_test.cpp tests/ti2_canonical_note_input_test.cpp tests/ti2_canonical_midi_note_input_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_canonical_program_note_test.cpp tests/ti2_canonical_midi_program_notes_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_canonical_note_queue_test.cpp tests/ti2_canonical_note_queue_integration_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_canonical_system_values_test.cpp tests/ti2_canonical_midi_controls_router_test.cpp tests/ti2_canonical_midi_control_queue_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_canonical_note_preparation_test.cpp tests/ti2_canonical_note_on_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_canonical_load_governor_test.cpp tests/ti2_canonical_control_service_test.cpp tests/ti2_canonical_global_input_test.cpp tests/ti2_canonical_global_programs_test.cpp tests/ti2_canonical_pending_release_test.cpp tests/ti2_canonical_global_input_mixer_test.cpp tests/ti2_canonical_midi_controls_test.cpp tests/ti2_canonical_global_reset_test.cpp tests/ti2_canonical_selected_lfo_timing_test.cpp tests/ti2_canonical_arpeggiator_test.cpp tests/ti2_canonical_global_frame_test.cpp tests/ti2_canonical_program_messages_test.cpp tests/ti2_canonical_key_scale_test.cpp tests/ti2_canonical_note_release_test.cpp tests/ti2_canonical_transport_test.cpp tests/ti2_canonical_midi_echo_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_canonical_program_supervisor_test.cpp tests/ti2_canonical_work_voice_graph_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_canonical_source_clock_frame_test.cpp tests/ti2_canonical_pre_serial_frame_test.cpp tests/ti2_canonical_post_serial_frame_test.cpp tests/ti2_canonical_post_cache_frame_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_canonical_pre_output_frame_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_canonical_special_audio_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_canonical_work_transition_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_canonical_alternate_voice_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_canonical_pending_activation_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_canonical_buffer_owner_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_canonical_cache_workspace_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_canonical_cache_resources_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_canonical_cache_service_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_canonical_quality_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_canonical_retained_tail_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_canonical_program_cleanup_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_canonical_input_frame_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_canonical_builder_budget_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_canonical_builder_workspace_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_canonical_graph_storage_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_canonical_program_builder_test.cpp tests/ti2_canonical_program_publication_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_canonical_output_frame_test.cpp tests/ti2_canonical_wait_epoch_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_canonical_esai_irq_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_canonical_audio_peripherals_test.cpp tests/ti2_canonical_esai_clock_test.cpp tests/ti2_canonical_esai_interface_test.cpp tests/ti2_canonical_esai_interrupt_test.cpp tests/ti2_canonical_esai_full_clock_test.cpp tests/ti2_canonical_esai_irq_dispatch_test.cpp tests/ti2_canonical_dax_test.cpp tests/ti2_canonical_irq_arbitration_test.cpp tests/ti2_canonical_serial_sync_test.cpp tests/ti2_canonical_resource_dma_test.cpp tests/ti2_canonical_resource_dma_interrupt_test.cpp tests/ti2_canonical_resource_execution_test.cpp tests/ti2_canonical_serial_producer_test.cpp tests/ti2_canonical_serial_resource_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_canonical_board_prelude_test.cpp tests/ti2_canonical_timers_test.cpp tests/ti2_canonical_hdi_interrupt_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_canonical_fixed_filter_nodes_test.cpp tests/ti2_canonical_filter_coefficient_nodes_test.cpp tests/ti2_canonical_fixed_character_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_canonical_graph_nodes_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_canonical_postmix_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_canonical_shared_lfo_frame_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_canonical_eq_phaser_frame_test.cpp tests/ti2_canonical_reverb_frame_test.cpp tests/ti2_canonical_threaded_fx_graph_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_canonical_graph_construction_test.cpp tests/ti2_constructor_catalog_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_canonical_fx_code_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_canonical_compiled_fx_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_classic_delay_retune_stream_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_classic_delay_retune_runtime_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_canonical_program_fx_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_distortion_common_stream_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_distortion_common_runtime_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_distortion_rate_stream_test.cpp tests/ti2_distortion_rate_runtime_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_distortion_legacy_rate_stream_test.cpp tests/ti2_distortion_legacy_rate_runtime_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_distortion_legacy_common_stream_test.cpp tests/ti2_distortion_legacy_common_runtime_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_distortion_primary_stream_test.cpp tests/ti2_distortion_primary_runtime_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_distortion_wave_stream_test.cpp tests/ti2_distortion_wave_runtime_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_distortion_spice_stream_test.cpp tests/ti2_distortion_spice_runtime_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_ordinary_envelope_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_pitch_parameters_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_distortion_parameters_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_matrix_parameters_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_analog_boost_runtime_test.cpp tests/ti2_equalizer_stream_test.cpp tests/ti2_equalizer_runtime_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_canonical_source_midi_frame_test.cpp tests/ti2_canonical_source_midi_pre_serial_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_canonical_delay_construction_test.cpp tests/ti2_canonical_tape_scalars_test.cpp tests/ti2_canonical_tape_arithmetic_test.cpp tests/ti2_canonical_tape_gates_test.cpp tests/ti2_canonical_tape_color_test.cpp tests/ti2_canonical_tape_saturation_audio_test.cpp tests/ti2_canonical_tape_switch_test.cpp tests/ti2_canonical_tape_saturation_controls_test.cpp
TI2_COMPLETION_SOURCES += tests/ti2_classic_delay_static_test.cpp tests/ti2_classic_delay_static_runtime_test.cpp tests/ti2_effect_tempo_test.cpp
TI2_COMPLETION_BINS := $(patsubst tests/%_test.cpp,build/%-test,$(TI2_COMPLETION_SOURCES))
.PHONY: ti2-completion-test
all: $(TI2_COMPLETION_BINS)
test: ti2-completion-test
ti2-completion-test: $(TI2_COMPLETION_BINS)
	@set -e; for binary in $(TI2_COMPLETION_BINS); do "$$binary"; done
$(TI2_COMPLETION_BINS): build/%-test: tests/%_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@
build/ti2_classic_delay_static_runtime-test build/ti2_effect_tempo-test: tests/ti2_classic_delay_static_fixture.hpp
build/ti2_classic_delay_retune_runtime-test: tests/ti2_classic_delay_static_fixture.hpp tests/ti2_distortion_legacy_rate_fixture.hpp
build/ti2_analog_boost_runtime-test: desktop/DesktopContent.hpp
build/ti2_character_bus-test: desktop/DesktopContent.hpp tests/ti2_character_fixture.hpp
build/ti2_control_classic_eq_phaser-test build/ti2_control_classic_chorus-test build/ti2_distortion_classic_word-test build/ti2_distortion_classic_graph-test: tests/ti2_distortion_native_fixture.hpp
build/ti2_distortion_common_stream-test: tests/ti2_distortion_native_fixture.hpp
build/ti2_distortion_common_runtime-test: tests/ti2_distortion_common_fixture.hpp tests/ti2_distortion_native_fixture.hpp
build/ti2_distortion_rate_runtime-test: desktop/DesktopContent.hpp tests/ti2_distortion_rate_fixture.hpp tests/ti2_distortion_native_fixture.hpp
build/ti2_distortion_rate_stream-test: tests/ti2_distortion_native_fixture.hpp
build/ti2_distortion_legacy_rate_stream-test: tests/ti2_distortion_native_fixture.hpp
build/ti2_distortion_legacy_rate_runtime-test: desktop/DesktopContent.hpp tests/ti2_distortion_legacy_rate_fixture.hpp tests/ti2_distortion_native_fixture.hpp
build/ti2_distortion_legacy_common_stream-test: tests/ti2_distortion_native_fixture.hpp tests/ti2_distortion_common_fixture.hpp
build/ti2_distortion_legacy_common_runtime-test: desktop/DesktopContent.hpp tests/ti2_distortion_native_fixture.hpp tests/ti2_distortion_legacy_common_fixture.hpp
build/ti2_distortion_primary_stream-test: tests/ti2_distortion_native_fixture.hpp
build/ti2_distortion_primary_runtime-test: desktop/DesktopContent.hpp tests/ti2_distortion_native_fixture.hpp tests/ti2_distortion_primary_fixture.hpp
build/ti2_distortion_wave_stream-test build/ti2_distortion_wave_runtime-test: tests/ti2_distortion_wave_fixture.hpp
build/ti2_distortion_wave_runtime-test: desktop/DesktopContent.hpp
build/effects-test build/virus-import-test build/ti2-fallback-mix-consumer-test build/ti2-effect-wave-shaper-test: tests/ti2_distortion_wave_fixture.hpp
build/effects-test build/virus-import-test build/ti2-fallback-mix-consumer-test: tests/ti2_distortion_primary_fixture.hpp
build/features-test: tests/ti2_distortion_primary_fixture.hpp tests/ti2_distortion_native_fixture.hpp
build/ti2_equalizer_runtime-test: tests/ti2_equalizer_fixture.hpp tests/ti2_distortion_common_fixture.hpp tests/ti2_distortion_legacy_rate_fixture.hpp tests/ti2_distortion_legacy_common_fixture.hpp
build/ti2_distortion_spice_stream-test: tests/ti2_distortion_native_fixture.hpp
build/ti2_distortion_spice_runtime-test: desktop/DesktopContent.hpp tests/ti2_distortion_native_fixture.hpp tests/ti2_distortion_spice_fixture.hpp
build/ti2_control_varislope-test build/ti2_control_tape_delay-test build/ti2_control_modern_chorus-test: tests/ti2_distortion_native_fixture.hpp
build/ti2_filterbank_comb_memory-test build/ti2_control_filterbank_comb_memory-test: tests/ti2_filterbank_comb_memory_fixture.hpp
build/ti2_control_modern_chorus-test build/ti2_control_filterbank_comb_memory-test: tests/ti2_modern_chorus_native_fixture.hpp
# The external GPL-3.0 Vital dependency is explicit and opt-in. These flags are
# passed only to the named prototype binaries, never to the default targets.
VITAL_FRAMEWORK_INCLUDE ?=
VITAL_CPPFLAGS = -DVIRION_ENABLE_VITAL=1 $(shell "$(PYTHON)" -c 'import shlex, sys; from pathlib import Path; from dsp_lab.cpp import vital_include_flags; print(shlex.join(vital_include_flags(Path(sys.argv[1]))))' "$(VITAL_FRAMEWORK_INCLUDE)")
VITAL_CXXFLAGS ?= -ffp-contract=off
vital_framework_dependency_dir := $(subst $(dsp_lab_space),\$(dsp_lab_space),$(VITAL_FRAMEWORK_INCLUDE))
VITAL_HEADERS := $(dsp_lab_dependency_dir)/runtime_vital.hpp
ifneq ($(strip $(VITAL_FRAMEWORK_INCLUDE)),)
VITAL_HEADERS += $(vital_framework_dependency_dir)/poly_values.h
endif
all: build/ti2-classic-cycle-test build/ti2-classic-cycle-engine-test build/ti2-fine-state-test build/ti2-classic-pitch-test build/classic-keyfollow-test build/legacy-unison-import-test build/native-output-rate-test build/serial-filter-balance-test build/effects-test build/ti2-section-gain-test build/patch-update-test build/ti2-classic-test build/ti2-oscillator-engine-test build/ti2-filter-test build/ti2-envelope-engine-test build/ti2-kernel-test build/ti2-envelope-tables-test build/virus-import-test build/sysex-test build/wave-tool build/wavetable-test build/arpeggiator-test build/virus-bank-test build/oscillator-stack-test build/benchmark build/triangle-test build/engine-test build/features-test build/preset-test build/render-demo build/preset-tool build/render-sequence build/classic-shape-test

build:
	mkdir -p $@

build/ti2-oscillator-volume-modulation-test: tests/ti2_oscillator_volume_modulation_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/ti2-saturation-drive-test: tests/ti2_saturation_drive_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -DVIRION_PRESET_FEATURE_AUDIT -DVIRION_EFFECTS_TEST_COUNTERS $< tests/allocation_probe.cpp -o $@

build/ti2-analog-drive-test: tests/ti2_analog_drive_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -DVIRION_PRESET_FEATURE_AUDIT -DVIRION_EFFECTS_TEST_COUNTERS $< tests/allocation_probe.cpp -o $@

build/ti2-lfo-saw-test: tests/ti2_lfo_saw_test.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

build/ti2-digital-highpass-order-test: tests/ti2_digital_highpass_order_test.cpp tests/ti2_distortion_legacy_common_fixture.hpp tests/ti2_distortion_common_fixture.hpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/ti2-lfo1-section-word-test: tests/ti2_lfo1_section_word_test.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

build/ti2-lfo1-section-source-test: tests/ti2_lfo1_section_source_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/ti2-lfo1-section-consumer-test: tests/ti2_lfo1_section_consumer_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/ti2-triangle-wavetable-index-test: tests/ti2_triangle_wavetable_index_test.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

build/ti2-triangle-equalizer-frequency-test: tests/ti2_triangle_equalizer_frequency_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/ti2-triangle-fixed-cutoff-test: tests/ti2_triangle_fixed_cutoff_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/ti2-arp-phaser-fractional-test: tests/ti2_arp_phaser_fractional_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/ti2-lfo-triangle-envelope-test: tests/ti2_lfo_triangle_envelope_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

.PHONY: test-lfo-triangle-envelope
test-lfo-triangle-envelope: build/ti2-lfo-triangle-envelope-test build/ti2-triangle-wavetable-index-test build/ti2-triangle-equalizer-frequency-test build/ti2-triangle-fixed-cutoff-test build/ti2-arp-phaser-fractional-test
	./build/ti2-lfo-triangle-envelope-test
	./build/ti2-triangle-wavetable-index-test
	./build/ti2-triangle-equalizer-frequency-test
	./build/ti2-triangle-fixed-cutoff-test
	./build/ti2-arp-phaser-fractional-test

build/legacy-ring-import-test: tests/legacy_ring_import_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/ti2-arp-phaser-frequency-test: tests/ti2_arp_phaser_frequency_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) tests/ti2_arp_phaser_frequency_test.cpp tests/allocation_probe.cpp -o $@

build/ti2-classic-bandwidth-test: tests/ti2_classic_bandwidth_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/ti2-classic-multitap-send-test: tests/ti2_classic_multitap_send_test.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

build/ti2-classic-delay-test: tests/ti2_classic_delay_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/ti2-routed-delay-test: tests/ti2_routed_delay_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/ti2-noise-curve-test: tests/ti2_noise_curve_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/static-classic-fm-test: tests/static_classic_fm_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/ti2-rectifier-equalizer-order-test: tests/ti2_rectifier_equalizer_order_test.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

build/mono-lfo-clock-test: tests/mono_lfo_clock_test.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

build/ti2-equalizer-order-test: tests/ti2_equalizer_order_test.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

build/ti2-equalizer-controls-test: tests/ti2_equalizer_controls_test.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

build/unison-audio-sharing-test: tests/unison_audio_sharing_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/static-equalizer-test: tests/static_equalizer_test.cpp tests/ti2_distortion_legacy_rate_fixture.hpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/ti2-osc3-transition-test: tests/ti2_osc3_transition_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/ti2-osc3-pwm-test: tests/ti2_osc3_pwm_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/ti-mix-gain-test: tests/ti_mix_gain_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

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

build/paired-filter-test: tests/paired_filter_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/polyphony-budget-test: tests/polyphony_budget_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp mpc/Virion/src/PatchComplexity.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/patch-update-test: tests/patch_update_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/key-mode-test: tests/key_mode_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/engine-test: tests/engine_test.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

build/benchmark: scripts/benchmark.cpp scripts/patch_files.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

build/wave-tool: scripts/wave_tool.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

build/wavetable-test: tests/wavetable_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/vital-wavetable-default-test: tests/vital_wavetable_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

vital-source-check:
	@"$(PYTHON)" -c 'import sys; from pathlib import Path; from dsp_lab.cpp import vital_include_flags; vital_include_flags(Path(sys.argv[1]))' "$(VITAL_FRAMEWORK_INCLUDE)"

build/vital-wavetable-test: tests/vital_wavetable_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) $(VITAL_HEADERS) | build vital-source-check
	@test -f "$(VITAL_FRAMEWORK_INCLUDE)/poly_values.h" || { echo "Set VITAL_FRAMEWORK_INCLUDE to the pinned external Vital src/synthesis/framework directory" >&2; exit 2; }
	$(CXX) $(CPPFLAGS) $(VITAL_CPPFLAGS) $(CXXFLAGS) $(VITAL_CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/render-sequence-vital: scripts/render_sequence.cpp scripts/patch_files.hpp $(HEADERS) $(VITAL_HEADERS) | build vital-source-check
	@test -f "$(VITAL_FRAMEWORK_INCLUDE)/poly_values.h" || { echo "Set VITAL_FRAMEWORK_INCLUDE to the pinned external Vital src/synthesis/framework directory" >&2; exit 2; }
	$(CXX) $(CPPFLAGS) $(VITAL_CPPFLAGS) $(CXXFLAGS) $(VITAL_CXXFLAGS) $< -o $@

build/vital-wavetable-probe: tests/vital_wavetable_probe.cpp $(HEADERS) $(VITAL_HEADERS) | build vital-source-check
	@test -f "$(VITAL_FRAMEWORK_INCLUDE)/poly_values.h" || { echo "Set VITAL_FRAMEWORK_INCLUDE to the pinned external Vital src/synthesis/framework directory" >&2; exit 2; }
	$(CXX) $(CPPFLAGS) $(VITAL_CPPFLAGS) $(CXXFLAGS) $(VITAL_CXXFLAGS) $< -o $@

build/vital-benchmark: scripts/benchmark.cpp scripts/patch_files.hpp $(HEADERS) $(VITAL_HEADERS) | build vital-source-check
	@test -f "$(VITAL_FRAMEWORK_INCLUDE)/poly_values.h" || { echo "Set VITAL_FRAMEWORK_INCLUDE to the pinned external Vital src/synthesis/framework directory" >&2; exit 2; }
	$(CXX) $(CPPFLAGS) $(VITAL_CPPFLAGS) $(CXXFLAGS) $(VITAL_CXXFLAGS) $< -o $@

vital-test: build/vital-wavetable-default-test build/vital-wavetable-test
	./build/vital-wavetable-default-test
	./build/vital-wavetable-test

vital-prototype: vital-test build/render-sequence-vital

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
	./build/ti-velocity-controls-test
	./build/ti2-phaser-words-test
	./build/ti2-phaser-tables-test
	./build/ti2-phaser-control-words-test
	./build/ti2-phaser-test
	./build/ti2-phaser-runtime-test
	./build/ti-unison-lfo-phase-test
	./build/ti-initial-phase-modulation-test
	./build/legacy-parameter-upgrade-test
	./build/legacy-ring-import-test
	./build/ti2-equalizer-controls-test
	./build/ti2-classic-delay-test
	./build/ti2-routed-delay-test
	./build/static-classic-fm-test
	./build/ti2-noise-curve-test
	./build/independent-filter2-test
	./build/static-equalizer-test
	./build/ti-mix-gain-test
	./build/ti2-osc3-pwm-test
	./build/ti2-osc3-transition-test
	./build/ti2-osc3-transition-test --portable-classic
	./build/paired-filter-test
	./build/polyphony-budget-test
	./build/vital-wavetable-default-test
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
	./build/ti2-oscillator-volume-modulation-test
	./build/ti2-saturation-drive-test
	./build/ti2-analog-drive-test
	./build/ti2-lfo1-section-word-test
	./build/ti2-lfo1-section-source-test
	./build/ti2-lfo1-section-consumer-test
	./build/ti2-lfo-triangle-envelope-test
	./build/ti2-lfo-saw-test
	./build/ti2-triangle-wavetable-index-test
	./build/ti2-triangle-equalizer-frequency-test
	./build/ti2-triangle-fixed-cutoff-test
	./build/ti2-arp-phaser-fractional-test
	./build/ti2-digital-highpass-order-test
	./build/ti2-classic-multitap-send-test
	./build/ti2-arp-phaser-frequency-test
	./build/ti2-classic-bandwidth-test
	./build/patch-update-test
	./build/legacy-unison-import-test
	./build/serial-filter-balance-test
	./build/effects-test
	./build/ti2-equalizer-order-test
	./build/mono-lfo-clock-test
	./build/ti2-rectifier-equalizer-order-test
	./build/ti2-room-reverb-test
	./build/ti2-room-feedback2-graph-test
	./build/assignable-lfo-endpoint-test
	./build/ti2-fallback-mix-consumer-test --verify /dev/null
	./build/static-classic-chorus-dispatch-test
	./build/static-phaser-admission-test
	./build/imported-classic-chorus-test
	./build/imported-expanded-bp-test
	./build/imported-expanded-fx-chain-test
	./build/imported-classic-chorus-history-test
	./build/imported-room-send-test
	./build/effect-bypass-test
	./build/ti2-effect-wave-shaper-test
	./build/rhythm-delay-stability-test
	./build/unison-efficiency-test
	./build/unison-audio-sharing-test
	./build/cpu-spike-efficiency-test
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
	./build/key-mode-test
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

build/virus-import-test: tests/virus_import_test.cpp tests/ti2_phaser_fixture.hpp tests/ti2_character_fixture.hpp $(HEADERS) | build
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

build/decode-ti2-wave-bank: research/decode_ti2_wave_bank.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

build/ti2-classic-test: tests/ti2_classic_test.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

build/effects-test: tests/effects_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/imported-classic-chorus-test: tests/imported_classic_chorus_test.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

build/imported-expanded-bp-test: tests/imported_expanded_bp_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/imported-expanded-fx-chain-test: tests/imported_expanded_fx_chain_test.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

build/imported-classic-chorus-history-test: tests/imported_classic_chorus_history_test.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

build/imported-room-send-test: tests/imported_room_send_test.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

build/ti2-effect-wave-shaper-test: tests/ti2_effect_wave_shaper_test.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

build/effect-bypass-test: tests/effect_bypass_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/ti-velocity-controls-test: tests/ti_velocity_controls_test.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

build/ti-unison-lfo-phase-test: tests/ti_unison_lfo_phase_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/ti-initial-phase-modulation-test: tests/ti_initial_phase_modulation_test.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

build/legacy-parameter-upgrade-test: tests/legacy_parameter_upgrade_test.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

build/ti2-phaser-words-test: tests/ti2_phaser_words_test.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

build/ti2-phaser-tables-test: tests/ti2_phaser_tables_test.cpp tests/allocation_probe.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/ti2-phaser-control-words-test: tests/ti2_phaser_control_words_test.cpp tests/allocation_probe.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/ti2-phaser-test: tests/ti2_phaser_test.cpp tests/allocation_probe.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/ti2-phaser-runtime-test: tests/ti2_phaser_runtime_test.cpp tests/ti2_phaser_fixture.hpp tests/allocation_probe.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/rhythm-delay-stability-test: tests/rhythm_delay_stability_test.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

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

all test: build/unison-efficiency-test
build/unison-efficiency-test: tests/unison_efficiency_test.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

all test: build/cpu-spike-efficiency-test
build/cpu-spike-efficiency-test: tests/cpu_spike_efficiency_test.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@

build/independent-filter2-test: tests/independent_filter2_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

.PHONY: test-independent-filter2
test-independent-filter2: build/independent-filter2-test
	./build/independent-filter2-test

all test: build/static-phaser-admission-test

build/static-phaser-admission-test: tests/static_phaser_admission_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

all test: build/static-classic-chorus-dispatch-test

build/static-classic-chorus-dispatch-test: tests/static_classic_chorus_dispatch_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

all test: build/ti2-fallback-mix-consumer-test

build/ti2-fallback-mix-consumer-test: tests/ti2_fallback_mix_consumer_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

all test: build/assignable-lfo-endpoint-test

build/assignable-lfo-endpoint-test: tests/assignable_lfo_endpoint_test.cpp tests/ti2_oscillator_volume_modulation_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/ti2-room-reverb-test: tests/ti2_room_reverb_test.cpp tests/allocation_probe.cpp tests/allocation_probe.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< tests/allocation_probe.cpp -o $@

build/ti2_character_effect-test build/effects-test: tests/ti2_character_effect_fixture.hpp

all test: build/ti2-room-feedback2-graph-test

build/ti2-room-feedback2-graph-test: tests/ti2_room_feedback2_graph_test.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@
