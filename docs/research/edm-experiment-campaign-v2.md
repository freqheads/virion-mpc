# Recovered-kernel DSP experiment campaign

Completed 100 of 100 requested independent worker agents; 100 probes measured.

Each worker rerenders a distinct authored probe through the frozen native engine and calibrated TI2 reference, using the user’s Downloads firmware. Both recovered envelope and filter resources are enabled. No gain, pitch, phase or time fitting is applied.

This campaign measures the committed all-filter baseline before concurrent native DSP changes. It does not validate complete EDM-patch equivalence. Worker reviews reference earlier firmware instruction/data-flow evidence and inspect the preserved native baseline source.

See [numeric results and worker ledger](edm-experiment-campaign-v2.json). Firmware, recovered tables, samples and rendered audio remain private.

Median spectral magnitude RMSE: 9.774 → 7.400 dB. 41 of 100 probes improve on that metric. These values do not imply waveform or full-device parity.

| Worker | Family | Raw | Spectral RMSE (dB) | Level delta (dB) |
| --- | --- | ---: | ---: | ---: |
| c201 | filter_cutoff | 16 | 2.315 | 3.086 |
| c202 | filter_cutoff | 40 | 2.691 | 3.009 |
| c203 | filter_cutoff | 64 | 3.444 | 3.006 |
| c204 | filter_cutoff | 96 | 3.749 | 3.005 |
| c205 | filter_cutoff | 127 | 3.968 | 3.005 |
| c206 | filter_resonance | 0 | 3.444 | 3.006 |
| c207 | filter_resonance | 24 | 3.026 | 3.005 |
| c208 | filter_resonance | 64 | 2.376 | 3.004 |
| c209 | filter_resonance | 96 | 2.235 | 3.004 |
| c210 | filter_resonance | 127 | 2.113 | 3.004 |
| c211 | amp_attack | 0 | 3.968 | 3.005 |
| c212 | amp_attack | 16 | 2.218 | 3.005 |
| c213 | amp_attack | 32 | 1.803 | 3.005 |
| c214 | amp_attack | 64 | 1.886 | 3.005 |
| c215 | amp_attack | 96 | 2.196 | 2.993 |
| c216 | amp_decay | 0 | 3.194 | 2.985 |
| c217 | amp_decay | 16 | 2.686 | 2.998 |
| c218 | amp_decay | 32 | 3.034 | 3.005 |
| c219 | amp_decay | 64 | 3.561 | 3.008 |
| c220 | amp_decay | 96 | 3.989 | 3.008 |
| c221 | amp_release | 0 | 3.968 | 3.005 |
| c222 | amp_release | 16 | 4.341 | 3.005 |
| c223 | amp_release | 32 | 4.344 | 3.005 |
| c224 | amp_release | 64 | 4.352 | 3.006 |
| c225 | amp_release | 96 | 4.362 | 3.009 |
| c226 | amp_sustain | 0 | 2.977 | 3.005 |
| c227 | amp_sustain | 32 | 3.179 | 3.004 |
| c228 | amp_sustain | 64 | 3.558 | 3.005 |
| c229 | amp_sustain | 96 | 3.844 | 3.005 |
| c230 | amp_sustain | 127 | 3.968 | 3.005 |
| c231 | classic_morph | 0 | 19.259 | 2.943 |
| c232 | classic_morph | 32 | 6.875 | 4.689 |
| c233 | classic_morph | 64 | 9.021 | 6.430 |
| c234 | classic_morph | 96 | 6.171 | -0.236 |
| c235 | classic_morph | 127 | 9.707 | 8.966 |
| c236 | classic_spectral_wave | 0 | 3.968 | 3.005 |
| c237 | classic_spectral_wave | 1 | 3.311 | 2.999 |
| c238 | classic_spectral_wave | 2 | 19.259 | 2.943 |
| c239 | classic_spectral_wave | 31 | 14.154 | 2.974 |
| c240 | classic_spectral_wave | 63 | 16.235 | 5.280 |
| c241 | wavetable_identity | 1 | 26.186 | 3.607 |
| c242 | wavetable_identity | 15 | 19.112 | 5.966 |
| c243 | wavetable_identity | 31 | 27.071 | 3.567 |
| c244 | wavetable_identity | 63 | 26.429 | 5.582 |
| c245 | wavetable_identity | 99 | 14.196 | 5.401 |
| c246 | wavetable_position | 0 | 21.236 | 5.986 |
| c247 | wavetable_position | 32 | 15.730 | 4.395 |
| c248 | wavetable_position | 64 | 26.186 | 3.607 |
| c249 | wavetable_position | 96 | 19.734 | 3.030 |
| c250 | wavetable_position | 127 | 16.889 | 6.395 |
| c251 | hypersaw_density | 0 | 4.753 | 5.854 |
| c252 | hypersaw_density | 32 | 12.194 | 5.923 |
| c253 | hypersaw_density | 64 | 10.782 | 5.474 |
| c254 | hypersaw_density | 96 | 13.024 | 6.189 |
| c255 | hypersaw_density | 127 | 16.771 | 5.876 |
| c256 | hypersaw_detune | 0 | 7.059 | 8.974 |
| c257 | hypersaw_detune | 32 | 8.651 | 6.145 |
| c258 | hypersaw_detune | 64 | 16.771 | 5.876 |
| c259 | hypersaw_detune | 96 | 19.813 | 5.916 |
| c260 | hypersaw_detune | 127 | 19.760 | 5.845 |
| c261 | advanced_oscillator_mode | 3 | 18.000 | 4.583 |
| c262 | advanced_oscillator_mode | 4 | 21.904 | 16.412 |
| c263 | advanced_oscillator_mode | 5 | 30.682 | 17.718 |
| c264 | advanced_oscillator_mode | 6 | 22.547 | 17.147 |
| c265 | advanced_oscillator_mode | 7 | 26.173 | 22.098 |
| c266 | oscillator_detune | 0 | 3.902 | 3.006 |
| c267 | oscillator_detune | 16 | 4.491 | 3.006 |
| c268 | oscillator_detune | 32 | 4.277 | 3.006 |
| c269 | oscillator_detune | 64 | 4.564 | 3.006 |
| c270 | oscillator_detune | 127 | 5.069 | 3.005 |
| c271 | unison | 0 | 3.968 | 3.005 |
| c272 | unison | 1 | 2.606 | -1.506 |
| c273 | unison | 2 | 13.037 | -5.333 |
| c274 | unison | 4 | 19.243 | -8.764 |
| c275 | unison | 7 | 20.518 | -11.438 |
| c276 | hard_sync | 52 | 20.797 | 12.487 |
| c277 | hard_sync | 57 | 19.469 | 8.840 |
| c278 | hard_sync | 64 | 20.415 | 6.412 |
| c279 | hard_sync | 71 | 15.997 | 6.721 |
| c280 | hard_sync | 76 | 9.660 | 6.352 |
| c281 | lfo_pitch_rate | 0 | 4.740 | 3.005 |
| c282 | lfo_pitch_rate | 32 | 6.475 | 3.005 |
| c283 | lfo_pitch_rate | 64 | 7.689 | 3.005 |
| c284 | lfo_pitch_rate | 96 | 6.714 | 3.005 |
| c285 | lfo_pitch_rate | 127 | 7.597 | 3.005 |
| c286 | chorus_mix | 0 | 9.021 | 6.430 |
| c287 | chorus_mix | 32 | 12.402 | 4.330 |
| c288 | chorus_mix | 64 | 13.860 | 3.222 |
| c289 | chorus_mix | 96 | 16.426 | 6.661 |
| c290 | chorus_mix | 127 | 18.677 | 12.116 |
| c291 | delay_send | 0 | 9.021 | 6.430 |
| c292 | delay_send | 32 | 7.394 | 3.906 |
| c293 | delay_send | 64 | 6.737 | 2.613 |
| c294 | delay_send | 96 | 7.627 | 3.675 |
| c295 | delay_send | 127 | 31.604 | 21.826 |
| c296 | reverb_send | 0 | 9.021 | 6.430 |
| c297 | reverb_send | 32 | 7.096 | 4.007 |
| c298 | reverb_send | 64 | 5.379 | 0.687 |
| c299 | reverb_send | 96 | 7.406 | -4.095 |
| c300 | reverb_send | 127 | 15.090 | 4.575 |
