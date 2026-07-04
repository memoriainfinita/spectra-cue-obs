// SPDX-License-Identifier: GPL-3.0
#pragma once
#include <string>

#include <spectra/show.h>

namespace spectra {

// Next cue in list order after `cue_id`. From the last child of a group
// it walks up to the group's next sibling. Empty string = end of list.
// A group is one step at its own level; entering it is group-mode logic.
std::string next_in_sequence(const CueList& list, const std::string& cue_id);

}  // namespace spectra
