// SPDX-License-Identifier: GPL-3.0
#pragma once

// Round 6: N members with our own clock mixing into one bus, under both
// frontiers. F1 pushes from per-member clock threads into PushMixer, the copy of
// the product's mixer. F2 has no per-member thread: one bus clock pulls every
// member's LoopReader for exactly the same count.
//
// Off unless SPECTRA_POC_ROUND6 is set, so every take from the earlier rounds is
// still reproducible from this binary.
void round6_start(void);
void round6_stop(void);
