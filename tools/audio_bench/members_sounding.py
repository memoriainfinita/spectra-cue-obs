"""Which members of a take delivered nothing.

A mix of four members where three sound has no visible defect: the level is
right, the seams are clean, and the analysis runs to completion on a take that
answers a different question than the one asked. s108 and s109 lost three takes
to silence read as a result.

What the census counts is NON-ZERO samples, not frames asked for. A member
reading an empty file is asked for exactly as many frames as one reading its
material, so a count of requests would rise identically for the member this
exists to name.
"""


def check_members(path, expected_members):
    """Returns the ids that delivered zero samples, empty when the take is valid.
    A member that never registered writes no line, and counts as silent."""
    last = {}
    with open(path) as f:
        for line in f:
            parts = line.split()
            # A half-written last line is normal: the census is flushed once a
            # second, and the process can end between two flushes.
            if len(parts) < 2:
                continue
            try:
                last[int(parts[0])] = int(parts[1])
            except ValueError:
                continue
    return [i for i in range(expected_members) if last.get(i, 0) == 0]
