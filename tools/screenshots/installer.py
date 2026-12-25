# SPDX-License-Identifier: GPL-3.0
"""Take the installer screenshots: walk its pages, then cancel. Nothing is installed.

    python tools/screenshots/installer.py <setup.exe> <portable OBS folder> [es]

Setup runs elevated and Windows does not let an ordinary program press its buttons,
so this must run elevated too. Writes documentation/images/install-*.png, or
images/es/install-*.png with es.
"""
import ctypes as C
import ctypes.wintypes as W
import struct
import subprocess
import sys
import time
from pathlib import Path

from PIL import Image

LANG = (sys.argv[3:] or ["en"])[0]
OUT = Path(__file__).resolve().parents[2] / "documentation" / "images" / ("" if LANG == "en" else LANG)
NEXT, CANCEL, EXIT = {"en": ("Next", "Cancel", "Exit Setup"),
                      "es": ("Siguiente", "Cancelar", "Salir de la Instalación")}[LANG]
u, g = C.windll.user32, C.windll.gdi32
u.SetProcessDpiAwarenessContext(C.c_void_p(-4))
for fn in (u.GetWindowDC, g.CreateCompatibleDC, g.CreateCompatibleBitmap, g.SelectObject):
    fn.restype = C.c_void_p
ENUM = C.WINFUNCTYPE(C.c_bool, C.c_void_p, C.c_void_p)
BM_CLICK, WM_SETTEXT, WM_KEYDOWN, WM_KEYUP, WM_CLOSE = 0xF5, 0x0C, 0x100, 0x101, 0x10


def text(h):
    b = C.create_unicode_buffer(300)
    u.GetWindowTextW(C.c_void_p(h), b, 300)
    return b.value


def cls(h):
    b = C.create_unicode_buffer(100)
    u.GetClassNameW(C.c_void_p(h), b, 100)
    return b.value


def windows(parent=None):
    found = []
    each = ENUM(lambda h, _: bool(found.append(h)) or True)
    u.EnumChildWindows(C.c_void_p(parent), each, None) if parent else u.EnumWindows(each, None)
    return [h for h in found if u.IsWindowVisible(C.c_void_p(h))]


def wait(find, what, seconds=30):
    for _ in range(seconds * 5):
        for h in windows():
            if find(h):
                return h
        time.sleep(.2)
    raise SystemExit("did not appear: " + what)


def child(parent, kind, label=None):
    for h in windows(parent):
        if cls(h) == kind and (label is None or text(h).replace("&", "").startswith(label)):
            return h
    raise SystemExit(f"no {kind} {label}: " + str([(cls(h), text(h)) for h in windows(parent)]))


def press(parent, label, kind="TNewButton"):
    u.PostMessageW(C.c_void_p(child(parent, kind, label)), BM_CLICK, 0, 0)
    time.sleep(1)


def shot(h, path):
    h, r, f = C.c_void_p(h), W.RECT(), W.RECT()
    u.GetWindowRect(h, C.byref(r))
    w, hh = r.right - r.left, r.bottom - r.top
    dc = C.c_void_p(u.GetWindowDC(h))
    mem = C.c_void_p(g.CreateCompatibleDC(dc))
    bmp = C.c_void_p(g.CreateCompatibleBitmap(dc, w, hh))
    g.SelectObject(mem, bmp)
    u.PrintWindow(h, mem, 2)
    buf = C.create_string_buffer(w * hh * 4)
    g.GetDIBits(mem, bmp, 0, hh, buf, struct.pack("<IiiHHIIiiII", 40, w, -hh, 1, 32, 0, 0, 0, 0, 0, 0), 0)
    g.DeleteObject(bmp), g.DeleteDC(mem), u.ReleaseDC(h, dc)
    C.windll.dwmapi.DwmGetWindowAttribute(h, 9, C.byref(f), C.sizeof(f))
    Image.frombuffer("RGB", (w, hh), buf, "raw", "BGRX", 0, 1).crop(
        (f.left - r.left, f.top - r.top, f.right - r.left, f.bottom - r.top)).save(path, optimize=True)
    print("took", Path(path).name)


def main():
    if not C.windll.shell32.IsUserAnAdmin():
        sys.exit("run this elevated")
    setup = subprocess.Popen([sys.argv[1], "/LANG=" + LANG])
    wizard = wait(lambda h: cls(h) == "TWizardForm", "the wizard")
    try:
        time.sleep(1)
        press(wizard, NEXT)
        shot(wizard, OUT / "install-which-obs.png")
        options = C.c_void_p(child(wizard, "TNewCheckListBox"))
        for key in (0x28, 0x20):   # down, space: the portable option
            u.PostMessageW(options, WM_KEYDOWN, key, 0)
            u.PostMessageW(options, WM_KEYUP, key, 0)
            time.sleep(.3)
        press(wizard, NEXT)
        edit = child(wizard, "TNewPathEdit")
        u.SendMessageW(C.c_void_p(edit), WM_SETTEXT, 0, C.c_wchar_p(sys.argv[2]))
        time.sleep(.5)
        shot(wizard, OUT / "install-portable.png")
    finally:
        press(wizard, CANCEL)
        ask = wait(lambda h: cls(h) == "#32770" and text(h) == EXIT, "the cancel question", 10)
        u.PostMessageW(C.c_void_p(ask), 0x111, 6, 0)   # IDYES
        print("setup exit", setup.wait(20))


if __name__ == "__main__":
    main()
