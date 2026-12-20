# Paired native and Ostirus CPU comparison

On an Apple M2 Pro, source1b95cb8 engine/importer (feature4855781) rendered three preselected EDM workloads with eight held notes48–55, velocity100,48kHz/block256. Five paired trials alternate native/reference order. Each excludes setup, I/O and one sounding second of warmup, measuring three sounding seconds. Process CPU time includes every thread and is expressed as percent of one CPU core.

| EDM patch | Native median core CPU | Ostirus median core CPU | Reduction |
|---|---:|---:|---:|
|bank01-patch072|8.4298%|32.2832%|73.89%|
|bank02-patch043|10.2727%|35.4843%|71.05%|
|bank01-patch010|5.18857%|32.2915%|83.93%|

All five native trials are below all five original trials in each workload. Both100-agent campaigns and all render/build/test jobs were complete; the other chat explicitly held a quiet window. Original DSP-fault and shared-memory-fallback guards pass. Raw receipts, exact commands and source/resource hashes are retained privately; the numeric report contains each trial, ranges and command hashes.

This establishes substantially lower CPU for these current implementations in these three desktop workloads. It does not establish efficiency for equivalent audio: full TI2 sound parity remains unfinished, both engines have different audible behavior, and the expanded native effects comparison profile remains off. The imported legacy unison fields are corrected in this measurement. No formal statistical significance test or full256-preset CPU census is claimed.

The standalone48k benchmark excludes MPC output conversion and display-thread overhead, plugin hosting costs and actual MPC hardware. Do not substitute the host simulator single-program timing or infer device performance. The measured CPU reduction is not evidence of sound equivalence.
