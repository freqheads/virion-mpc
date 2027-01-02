# Retained Tape tails with larger caller geometry

The earlier 256/512-word Tape fixture did not hold the clock it intended to
hold. It authored X1F75, then E04's phase prefix replaced that word from the
randomized upstream Y53EC4 in the affected cases. The retained reader history
reached its negative rail before a later positive retune. On case 6, control
visit 21, the original reader advanced R6 outside physical memory and issued
174 invalid reads. Native processing rejected without publishing stores.
That failed reference remains invalid evidence for changing DSP arithmetic.

A new declared intervention sets Y53EC4 to the same explicit clock word as
X1F75, only in the appended tail cases. Both independent banks receive these
caller inputs; native results never repair original memory. The original six
scenes and every RNG draw remain unchanged. This gets past the earlier
failure with zero original memory faults, then exposes a separate storage
limit at case 10, control visit 1: the default 8,192-entry transaction journal
fills while the original completes its boundary.

The existing native API accepts caller-owned journal types. Supplying 16,384
entries permits the complete comparison without changing any processor or
coalescing ordered stores. The largest observed transaction contains 8,298
stores, 106 more than the earlier caller could hold. The capacity is an explicit
fixture budget, not a general maximum for all graphs or controls. The original
8,192-entry cohort and native late-capacity rollback checks remain intact.

The maintained `--tape-program wet-tail-large --force-interpreter` mode keeps
the first six scenes at their earlier geometry and appends the 256/512-word
tail scenes with the upstream clock intervention and larger journal. Optimized
and UBSan runs each pass all twelve construction scenarios, 432 retained
control/audio visits and 465,581,064 exact physical P/X/Y and register checks.
Each produces 133,955 nonzero output words, including 125,314 nonzero words
after input stops, with zero differences and zero reference faults. Counts
include unchanged RAM and are not independent audio samples.

Both runs use the authenticated interpreter, genuine MMU mapping and independently
retained native/original allocations, rings and histories. Their existing native
E04/E65 contract also passes, including mode/stack/epoch/capacity rejection,
late rollback and allocation-free processing. A fresh optimized run of the
unchanged `wet-tail` mode reproduces its 432 visits, 465,581,064 checks, 38,004
nonzero outputs and 32,720 nonzero silent-tail words exactly. The larger mode
rejects a missing `--force-interpreter` before opening any input or output.

Run with the pinned DSP Lab environment:

```sh
python research/check_canonical_compiled_fx.py --tape-program wet-tail-large \
  --force-interpreter --firmware /path/to/Access\ Virus\ TI.bin \
  --original-source /path/to/gearmulator \
  --original-build /path/to/qualified-interpreter \
  --output /path/to/fresh-receipt.json
```

Add `--ubsan` for the sanitized run. The ordinary grouped, interleaved and
64/128-word wet-tail modes retain their existing geometry and journal budget.
All final sources and reference archives stay stable during qualification;
the temporary build/reference workspaces are removed. The three completed
private diagnostic sources are removed after byte-exact reconstruction from
immutable maintained Git source and retained patches. Scalar evidence and all
rejected attempts are retained.

This continuation changes the comparison fixture and driver only. Production
DSP is unchanged from `eb34b33c`; the prior native and desktop wrapper checks
remain tied to that source. No new wrapper, device, CPU, listening or full-preset
qualification is claimed. The new passing cohort does not validate the old
randomized-clock input or every larger-geometry caller. Ordinary Tape activation
still requires live controls, heap/global/program lifecycle and continuous
signed-word scheduling. Hard4 and the broader source/cache/output approximations
remain. Complete fallback removal is unfinished.

[The scalar receipt](../validation/ti2-native-tape-large-tail.json) separates
the rejected diagnostics, passing maintained cohorts, source hashes and cleanup.
