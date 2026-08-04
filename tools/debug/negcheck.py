# SPDX-License-Identifier: GPL-3.0
# Negative check: run a probe against OLD code and report that it fails.
#
#   python tools/debug/negcheck.py <sha> <probe.py> [path ...]
#
# Paths default to host/data/ui. Why this exists rather than three commands in a
# plan: the retreat is `git checkout <sha> -- <path>` and the restore is
# `git checkout HEAD -- <path>`, so anything uncommitted under that path is
# destroyed by the restore. It happened in s85 with a fix that was still in the
# working tree. A written rule did not prevent it; refusing to start does.
#
# It also refuses `git stash`, the other trap (s81): a plain stash takes the new
# probe along with the fix, so the probe runs without its own new checks and
# passes over nothing.
import subprocess
import sys
import os

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def git(*args):
    r = subprocess.run(["git", "-C", REPO, *args], capture_output=True, text=True)
    if r.returncode != 0:
        raise SystemExit("git " + " ".join(args) + " failed:\n" + r.stderr)
    return r.stdout


def main():
    if len(sys.argv) < 3:
        raise SystemExit(__doc__ or "usage: negcheck.py <sha> <probe.py> [path ...]")
    sha, probe = sys.argv[1], sys.argv[2]
    paths = sys.argv[3:] or ["host/data/ui"]

    dirty = [l for l in git("status", "--porcelain", "--", *paths).splitlines() if l.strip()]
    if dirty:
        print("REFUSING: uncommitted changes under " + ", ".join(paths) + ":")
        for l in dirty:
            print("   " + l)
        print("Commit them first. Restoring after the retreat would throw them away.")
        raise SystemExit(2)

    print(f"retreating {', '.join(paths)} to {sha}", flush=True)
    git("checkout", sha, "--", *paths)
    try:
        r = subprocess.run([sys.executable, "-u", probe], cwd=REPO)
    finally:
        git("checkout", "HEAD", "--", *paths)
        print("restored", flush=True)

    # A probe that passes against the old code is measuring something that was
    # already there, which is the whole failure mode this guards against.
    if r.returncode == 0:
        print("\nNEGATIVE CHECK FAILED: the probe PASSED against " + sha)
        raise SystemExit(1)
    print("\nNEGATIVE CHECK OK: the probe failed against " + sha)


main()
