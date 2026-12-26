# SPDX-License-Identifier: GPL-3.0
# Minimal OSC 1.0 UDP receiver for testing the osc output cue without hardware.
# Binds 127.0.0.1:<port> (default 9000), decodes each datagram and prints it.
#   python tools/debug/osc_listen.py [port]
# Point an OSC destination at 127.0.0.1:<port> and trigger the cue.
import socket, struct, sys, time


def read_string(buf, i):
    end = buf.index(b"\x00", i)
    s = buf[i:end].decode("ascii", "replace")
    i = end + 1
    while i % 4 != 0:
        i += 1
    return s, i


def decode(buf):
    addr, i = read_string(buf, 0)
    if i >= len(buf) or buf[i:i+1] != b",":
        return addr, None
    tags, i = read_string(buf, i)
    tags = tags[1:]  # drop leading comma
    args = []
    for t in tags:
        if t == "i":
            args.append(("i", struct.unpack_from(">i", buf, i)[0])); i += 4
        elif t == "f":
            args.append(("f", struct.unpack_from(">f", buf, i)[0])); i += 4
        elif t == "s":
            s, i = read_string(buf, i); args.append(("s", s))
        elif t == "T":
            args.append(("T", True))
        elif t == "F":
            args.append(("F", False))
        elif t == "b":
            n = struct.unpack_from(">i", buf, i)[0]; i += 4
            args.append(("b", buf[i:i+n])); i += n
            while i % 4 != 0:
                i += 1
        else:
            args.append(("?", t))
    return addr, args


def main():
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 9000
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    # Spectra's own OSC input holds port 9000 on every address, and off Windows
    # that keeps 127.0.0.1:9000 from being bound as well unless this is asked.
    if sys.platform != "win32":
        s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind(("127.0.0.1", port))
    print(f"OSC listening on 127.0.0.1:{port}  (Ctrl-C to stop)")
    while True:
        data, src = s.recvfrom(65535)
        ts = time.strftime("%H:%M:%S")
        addr, args = decode(data)
        argstr = "  ".join(f"{t}:{v}" for t, v in (args or []))
        print(f"[{ts}] {src[0]}:{src[1]}  {addr}   {argstr}   ({len(data)} bytes)")


if __name__ == "__main__":
    main()
