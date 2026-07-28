# SPDX-License-Identifier: GPL-3.0
# Send one OSC message (address only) to spectra's OSC input, for the input smoke.
#   python tools/debug/osc_send.py /spectra/go [port]
import socket, sys


def osc_string(text):
    b = text.encode() + b"\0"            # ASCII + null terminator
    b += b"\0" * ((4 - len(b) % 4) % 4)  # pad to a multiple of 4 bytes
    return b


def osc_message(addr):
    return osc_string(addr) + osc_string(",")   # address + empty type-tag


addr = sys.argv[1] if len(sys.argv) > 1 else "/spectra/go"
port = int(sys.argv[2]) if len(sys.argv) > 2 else 9000
socket.socket(socket.AF_INET, socket.SOCK_DGRAM).sendto(osc_message(addr), ("127.0.0.1", port))
print("sent", addr, "to", port)
