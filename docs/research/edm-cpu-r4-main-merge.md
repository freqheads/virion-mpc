# R4 integration with current main

The R4 CPU improvements are merged with main commit `5bade5a`, preserving the
TI2 six-slot matrix and its eighteen targets. The shared prepared route and
destination arrays now each hold all fifty possible legacy/matrix routes.
The original route order, audio/control partition and inactive `none` behavior
are preserved. A regression exercises all fifty routes and a held-note removal.

Combined native/comparison tests, the new sanitizer regression, canonical MPC
adapter/resources/live AMP edits, and SDK host checks pass. All 256 actual EDM
programs under both existing source profiles produce exact raw output against
`5bade5a`, under production and contraction-off compilation (33,562,628 bytes
per stream).

The [merge receipt](edm-cpu-r4-main-merge.json) records source and check hashes.
The historical [R4 timings](edm-cpu-r4-100.md) retain their frozen baselines;
this merge validation is not a new CPU benchmark or device qualification.
