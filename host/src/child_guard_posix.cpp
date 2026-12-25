// SPDX-License-Identifier: GPL-3.0
#include "child_guard.h"

#include <string>

#include <fcntl.h>
#include <spawn.h>
#include <sys/socket.h>
#include <unistd.h>

extern char** environ;

namespace spectra::host {
namespace {

// Keeps the list of groups until its input closes, then ends them.
constexpr const char* kWatch =
    "l=' '\n"
    "while read -r op pid; do\n"
    "  case $op in\n"
    "    +) l=\"$l$pid \" ;;\n"
    "    -) case $l in *\" $pid \"*) l=\"${l%% $pid *} ${l#* $pid }\" ;; esac ;;\n"
    "  esac\n"
    "done\n"
    "for pid in $l; do kill -9 \"-$pid\" 2>/dev/null; done\n";

int start_watch() {
    int s[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, s) != 0) return -1;
    // Neither end may reach a child: one that held ours would keep the watch
    // from ever seeing it close.
    for (int fd : s) fcntl(fd, F_SETFD, FD_CLOEXEC);
#ifdef SO_NOSIGPIPE
    const int on = 1;
    setsockopt(s[0], SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on));
#endif
    posix_spawn_file_actions_t files;
    posix_spawnattr_t attr;
    posix_spawn_file_actions_init(&files);
    posix_spawnattr_init(&attr);
    posix_spawn_file_actions_adddup2(&files, s[1], 0);
    // A group of its own, so a signal sent to ours does not take it first.
    posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETPGROUP);
    posix_spawnattr_setpgroup(&attr, 0);
    const char* argv[] = {"sh", "-c", kWatch, nullptr};
    pid_t pid{};
    const int err =
        posix_spawn(&pid, "/bin/sh", &files, &attr, const_cast<char**>(argv), environ);
    posix_spawn_file_actions_destroy(&files);
    posix_spawnattr_destroy(&attr);
    ::close(s[1]);
    if (err != 0) {
        ::close(s[0]);
        return -1;
    }
    return s[0];
}

void tell(char op, long long pid) {
    // Started with the first child and never closed by hand: closing with this
    // process is the whole mechanism.
    static const int watch = start_watch();
    if (watch == -1 || pid <= 0) return;
    const std::string line = std::string(1, op) + " " + std::to_string(pid) + "\n";
#ifdef MSG_NOSIGNAL
    const int flags = MSG_NOSIGNAL;
#else
    const int flags = 0;
#endif
    if (::send(watch, line.data(), line.size(), flags) == -1) return;   // no watch, no guard
}

}  // namespace

void guard_child(long long pid) { tell('+', pid); }
void release_child(long long pid) { tell('-', pid); }

}  // namespace spectra::host
