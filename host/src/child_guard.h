// SPDX-License-Identifier: GPL-3.0
#pragma once

namespace spectra::host {

// Makes sure the programs a plugin started do not outlive this process, even
// when it is killed or crashes and runs none of its own cleanup.
//
// Windows does it by itself, with a job object that ends its members when the
// last handle to it closes. Elsewhere a small shell process waits on a socket
// that closes with this process, and then ends the process groups still listed;
// it needs each child to lead a group of its own.
//
// Both from the Qt thread.
void guard_child(long long pid);
void release_child(long long pid);   // it ended: its number may be given to another program

}  // namespace spectra::host
