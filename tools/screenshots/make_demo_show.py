# SPDX-License-Identifier: GPL-3.0
"""Write the show the documentation screenshots are taken with.

    python tools/screenshots/make_demo_show.py <empty folder> [es]

An invented one-act play, "The Lighthouse". Every sound, clip and picture is
synthesised here, so nothing in a screenshot belongs to anyone else, and none of
it is committed. Needs numpy, Pillow and ffmpeg on PATH.
"""
import json
import math
import subprocess
import sys
import wave
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

# Every text of the show that ends up in a picture.
SPANISH = {
    "The Lighthouse": "El faro", "A play in one act": "Obra en un acto", "Northern approach": "Acceso norte",
    "Act One": "Acto único", "House music": "Música de sala", "Title card": "Cartela del título",
    "House music out": "Fuera música de sala", "Storm at sea": "Tormenta en el mar",
    "Night sea, back wall": "Mar de noche, pared del fondo", "Wind": "Viento", "Thunder, far": "Trueno lejano",
    "Foghorn": "Sirena de niebla", "Stage camera to program": "Cámara de escena a programa",
    "Stage camera": "Cámara de escena", "Lamp room lights up": "Se ilumina la linterna",
    "Radio broadcast, holds on the tune": "Emisión de radio, espera en la melodía",
    "Keeper turns the dial": "El farero gira el dial", "Radio: let the tune end": "Radio: dejar acabar la melodía",
    "Sea chart on the table": "Carta náutica en la mesa", "Haze machine on": "Enciende la máquina de niebla",
    "Foyer sign: interval": "Cartel del vestíbulo: descanso", "Interval music": "Música del descanso",
    "Harbour ambience": "Ambiente de puerto", "Spot effects": "Efectos sueltos", "Thunder": "Trueno",
    "Ship bell": "Campana de barco", "Door knock": "Golpes en la puerta", "Wind gust": "Ráfaga de viento",
    "Fade the wind": "Fundir el viento", "Main": "Principal", "Effects": "Efectos",
    "Stage monitor": "Monitor de escena", "Lighting desk": "Mesa de luces", "Haze machine": "Máquina de niebla",
    "Foyer sign": "Cartel del vestíbulo", '{"text": "Interval, 15 minutes"}': '{"text": "Descanso, 15 minutos"}',
    "the-lighthouse.spectra": "el-faro.spectra", "Titles": "Títulos", "Backdrop": "Fondo", "Black": "Negro",
}


def translate(v, lang):
    if isinstance(v, dict):
        return {k: translate(x, lang) for k, x in v.items()}
    if isinstance(v, list):
        return [translate(x, lang) for x in v]
    return SPANISH.get(v, v) if lang == "es" and isinstance(v, str) else v


SR = 48000
W, H = 1280, 720
rng = np.random.default_rng(7)


# --- sound -------------------------------------------------------------------

def t(sec):
    return np.arange(int(sec * SR)) / SR


def lowpass(x, hz):
    n = len(x)
    f = np.fft.rfftfreq(n, 1 / SR)
    return np.fft.irfft(np.fft.rfft(x) / (1 + (f / hz) ** 2), n)


def noise(sec, hz):
    x = lowpass(rng.standard_normal(int(sec * SR)), hz)
    return x / np.abs(x).max()


def write(path, left, right=None):
    st = np.stack([left, left if right is None else right], 1)
    st = st / max(1e-9, np.abs(st).max()) * 0.7
    with wave.open(str(path), "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes((st * 32767).astype("<i2").tobytes())


def notes(seq, step, decay):
    out = np.zeros(int((len(seq) * step + decay * 2) * SR))
    for i, chord in enumerate(seq):
        x = t(decay * 2)
        for f in chord:
            tone = (np.sin(2 * np.pi * f * x) + 0.3 * np.sin(4 * np.pi * f * x)) * np.exp(-x / decay * 2)
            a = int(i * step * SR)
            out[a:a + len(tone)] += tone
    return out


def make_sounds(d):
    am = [(220, 261.6, 329.6), (174.6, 220, 261.6), (196, 246.9, 293.7), (164.8, 207.7, 246.9)]
    arp = [(c[k % 3] * (2 if k % 6 > 2 else 1),) for c in am * 2 for k in range(12)]
    write(d / "house-music.wav", notes(arp, 0.25, 1.1), np.roll(notes(arp, 0.25, 1.1), 700))
    x = t(20)
    swell = 0.55 + 0.45 * np.sin(2 * np.pi * x / 6.5)
    write(d / "wind.wav", noise(20, 500) * swell, noise(20, 480) * np.roll(swell, SR))
    x = t(6)
    write(d / "thunder.wav", noise(6, 120) * np.exp(-x / 1.6) * (1 - np.exp(-x / 0.02)))
    x = t(4)
    horn = sum(np.sin(2 * np.pi * 92 * k * x) / k for k in (1, 2, 3, 5))
    write(d / "foghorn.wav", horn * np.clip(x / 0.3, 0, 1) * np.clip((4 - x) / 0.8, 0, 1))
    x = t(3)
    write(d / "ship-bell.wav", sum(np.sin(2 * np.pi * f * x) * np.exp(-x * k)
                                   for f, k in ((880, 1.5), (1760, 2.4), (2637, 4))))
    knock = np.zeros(int(1.6 * SR))
    for at in (0.0, 0.35, 0.7):
        x = t(0.2)
        a = int(at * SR)
        knock[a:a + len(x)] += np.sin(2 * np.pi * 110 * x) * np.exp(-x * 40)
    write(d / "door-knock.wav", knock)
    # A tuning sweep, a tune that can loop, and a sign-off.
    x = t(3)
    tune = notes([(440,), (523.3,), (587.3,), (659.3,)] * 5, 0.5, 0.5)
    hiss = 0.12 * noise(3, 4000)
    radio = np.concatenate([np.sin(2 * np.pi * (300 + 500 * x) * x) * 0.25 + hiss, tune,
                            np.sin(2 * np.pi * 1000 * t(2)) * 0.35])
    write(d / "radio-broadcast.wav", radio + 0.05 * noise(len(radio) / SR, 4000)[:len(radio)])


# --- picture -----------------------------------------------------------------

def sky():
    y = np.linspace(0, 1, H)[:, None, None]
    top, low = np.array([10, 16, 38.0]), np.array([58, 74, 110.0])
    return np.broadcast_to(top + (low - top) * y ** 1.4, (H, W, 3)).copy()


STARS = [(int(a), int(b)) for a, b in zip(rng.integers(0, W, 130), rng.integers(0, 380, 130))]


def scene(sec, beam=True):
    img = Image.fromarray(sky().astype("uint8")).convert("RGBA")
    d = ImageDraw.Draw(img)
    for i, (x, y) in enumerate(STARS):
        v = int(150 + 90 * math.sin(sec * 2 + i))
        d.point((x, y), (v, v, v, 255))
    lamp = (930, 236)
    if beam:
        layer = Image.new("RGBA", (W, H))
        ld = ImageDraw.Draw(layer)
        a = math.pi + 0.55 * math.sin(sec * 2 * math.pi / 12 + 0.6)
        for spread, alpha in ((0.13, 60), (0.07, 90)):
            ld.polygon([lamp] + [(lamp[0] + 1500 * math.cos(a + s), lamp[1] + 1500 * math.sin(a + s))
                                 for s in (-spread, spread)], fill=(255, 236, 170, alpha))
        img.alpha_composite(layer.filter(ImageFilter.GaussianBlur(7)))
        d = ImageDraw.Draw(img)
    d.polygon([(760, 560), (860, 470), (1010, 462), (1130, 520), (1280, 545), (1280, 720), (740, 720)],
              fill=(14, 18, 28, 255))
    d.polygon([(902, 470), (912, 262), (948, 262), (958, 470)], fill=(206, 210, 218, 255))
    for k in (0, 2):
        y = 300 + k * 38
        d.polygon([(911 - (y - 262) * .05, y), (949 + (y - 262) * .05, y),
                   (951 + (y - 262) * .05, y + 36), (909 - (y - 262) * .05, y + 36)], fill=(176, 58, 50, 255))
    d.rectangle((908, 218, 952, 260), fill=(255, 238, 180, 255))
    d.polygon([(902, 218), (930, 192), (958, 218)], fill=(120, 40, 36, 255))
    d.rectangle((900, 258, 960, 265), fill=(40, 44, 56, 255))
    for k in range(5):
        base = 545 + k * 34
        pts = [(x, base + (7 + 2 * k) * math.sin(x / (95 + 22 * k) + sec * (1.0 + .18 * k) + k * 1.7))
               for x in range(0, W + 9, 8)]
        c = 24 + k * 5
        d.polygon(pts + [(W, H), (0, H)], fill=(c - 8, c + 14, c + 38, 255))
    return img.convert("RGB")


def font(size, bold=False):
    names = ("Georgia Bold.ttf", "Georgia.ttf") if sys.platform == "darwin" else ("georgiab.ttf", "georgia.ttf")
    return ImageFont.truetype(names[0 if bold else 1], size)


def make_pictures(d, lang):
    clip = subprocess.Popen(
        ["ffmpeg", "-y", "-loglevel", "error", "-f", "rawvideo", "-pix_fmt", "rgb24",
         "-s", f"{W}x{H}", "-r", "25", "-i", "-", "-i", str(d / "wind.wav"), "-t", "12",
         "-c:v", "libx264", "-pix_fmt", "yuv420p", "-crf", "20", "-c:a", "aac", str(d / "night-sea.mp4")],
        stdin=subprocess.PIPE)
    for f in range(300):
        clip.stdin.write(scene(f / 25).tobytes())
    clip.stdin.close()
    if clip.wait():
        sys.exit("ffmpeg failed")
    scene(3).save(d / "stage.png")
    title = scene(0, beam=False).filter(ImageFilter.GaussianBlur(5))
    dr = ImageDraw.Draw(title)
    dr.text((90, 250), translate("The Lighthouse", lang), font=font(92, True), fill=(244, 236, 214))
    dr.text((96, 366), translate("A play in one act", lang), font=font(38), fill=(200, 206, 220))
    title.save(d / "title-card.png")
    chart = Image.new("RGB", (1280, 720), (226, 212, 176))
    cd = ImageDraw.Draw(chart)
    for x in range(0, 1280, 80):
        cd.line((x, 0, x, 720), fill=(190, 172, 132))
    for y in range(0, 720, 80):
        cd.line((0, y, 1280, y), fill=(190, 172, 132))
    for r in range(40, 420, 38):
        cd.ellipse((820 - r * 1.3, 380 - r, 820 + r * 1.3, 380 + r), outline=(92, 112, 126), width=2)
    cd.line((120, 620, 420, 470, 700, 400), fill=(170, 50, 40), width=5)
    cd.text((60, 50), translate("Northern approach", lang), font=font(52, True), fill=(70, 58, 40))
    chart.save(d / "sea-chart.png")


# --- show --------------------------------------------------------------------

# The panel's own palette (host/data/ui/cue_color.mjs).
BLUE, GREEN, VIOLET, ORANGE = 0x4A8FD1, 0x4AA96C, 0x8A6AD1, 0xE07A3F


def cue(i, number, name, kind, target="", **kw):
    c = {"id": i, "number": number, "name": name, "type": kind, "target": target, "params": {},
         "armed": True, "children": [], "color": 0, "group_mode": "none", "next_action": "do_nothing",
         "notes": "", "post_wait_ms": 0, "pre_wait_ms": 0, "retrigger": "restart"}
    c.update(kw)
    return c


def sound(i, number, name, file, sends=(("main", 1.0),), params=None, **kw):
    p = {"volume": 1.0, "loop": False, "play_count": 1, "rate": 1.0,
         "sends": [{"bus": b, "level": v} for b, v in sends]}
    p.update(params or {})
    return cue(i, number, name, "audio", "media/" + file, params=p, **kw)


def fade(ms, shape="s_curve"):
    return {"duration_ms": ms, "curve": {"points": [], "shape": shape}}


def control(i, number, name, target, action, params=None, **kw):
    return cue(i, number, name, "control", target,
               params={"target_cue": target, "action": action, **(params or {})}, **kw)


def build():
    fade_out = {"to": 0.0, "param": "volume", "curve": "ease_out", "stop_target": True}
    storm = cue("storm", "4", "Storm at sea", "group", group_mode="timeline", color=BLUE, children=[
        cue("sea", "4.1", "Night sea, back wall", "video", "media/night-sea.mp4", color=BLUE,
            params={"volume": 0.8, "loop": False, "play_count": 1, "rate": 1.0, "x": 0, "y": 0,
                    "scale": 1.0, "rotation": 0.0, "opacity": 1.0, "anchor": "top_left", "fill": "fit",
                    "sends": [{"bus": "main", "level": 1.0}]}, fade_in=fade(1500)),
        sound("wind", "4.2", "Wind", "wind.wav", (("fx", 0.8),), color=BLUE, fade_in=fade(2000)),
        sound("thunder1", "4.3", "Thunder, far", "thunder.wav", (("fx", 0.5),), color=BLUE, pre_wait_ms=3000),
        sound("horn1", "4.4", "Foghorn", "foghorn.wav", (("fx", 1.0),), color=BLUE, pre_wait_ms=8000),
    ])
    radio = sound("radio", "7", "Radio broadcast, holds on the tune", "radio-broadcast.wav",
                  (("main", 0.7), ("monitor", 1.0)),
                  {"loop": True, "loop_count": 0, "loop_start_ms": 3000, "loop_end_ms": 11000,
                   "automation": [
                       {"target": "volume", "points": [[0, 0.25], [2500, 0.9], [11000, 0.9], [14500, 0.2]]},
                       {"target": "pan", "points": [[0, -0.8], [5000, 0.0], [14500, 0.5]]}]},
                  color=GREEN, fade_in=fade(800), fade_out=fade(1500), notes="Keeper turns the dial")
    act = {"id": "act", "name": "Act One", "cues": [
        sound("house", "1", "House music", "house-music.wav",
              params={"loop": True, "loop_count": 0}, fade_in=fade(3000), fade_out=fade(4000)),
        cue("title", "2", "Title card", "image", "media/title-card.png", duration_ms=20000,
            params={"x": 0, "y": 0, "scale": 1.0, "opacity": 1.0, "anchor": "top_left", "fill": "fit"},
            fade_in=fade(1000), fade_out=fade(1000)),
        control("houseout", "3", "House music out", "house", "fade", fade_out, duration_ms=4000,
                next_action="trigger_after_postwait", post_wait_ms=2000),
        storm,
        cue("cam", "5", "Stage camera to program", "obs", params={"action": "set_scene", "scene": "Stage camera"}),
        cue("lamp", "6", "Lamp room lights up", "osc", color=ORANGE, params={
            "destination": "desk", "address": "/cue/12/go", "args": [{"type": "f", "value": 0.8}]}),
        radio,
        control("radioout", "8", "Radio: let the tune end", "radio", "devamp", color=GREEN),
        cue("chart", "9", "Sea chart on the table", "image", "media/sea-chart.png", color=VIOLET, duration_ms=30000,
            params={"x": 0, "y": 0, "scale": 1.0, "opacity": 1.0, "anchor": "top_left", "fill": "fit",
                    "corners": [[0.16, 0.12], [0.86, 0.05], [0.97, 0.9], [0.05, 0.82]]},
            fade_in=fade(800)),
        cue("snow", "10", "Haze machine on", "midi", color=ORANGE, params={
            "destination": "fogger", "messages": [{"type": "cc", "channel": 1, "number": 20, "value": 96}]}),
        cue("sign", "11", "Foyer sign: interval", "http", params={
            "destination": "foyer", "method": "POST", "path": "/sign", "headers": [],
            "body": "{\"text\": \"Interval, 15 minutes\"}"}),
        cue("calm", "12", "Interval music", "group", group_mode="playlist", playlist_repeat=True,
            playlist_shuffle=False, children=[
                sound("calm1", "12.1", "House music", "house-music.wav"),
                sound("calm2", "12.2", "Harbour ambience", "wind.wav", (("main", 0.4),))]),
    ]}
    spots = [("Thunder", "thunder.wav", "t", BLUE), ("Foghorn", "foghorn.wav", "f", BLUE),
             ("Ship bell", "ship-bell.wav", "b", GREEN), ("Door knock", "door-knock.wav", "k", VIOLET),
             ("Wind gust", "wind.wav", "w", BLUE)]
    effects = {"id": "spots", "name": "Spot effects", "cues": [
        sound(f"spot{n}", str(101 + n), name, file, (("fx", 1.0),), color=col)
        for n, (name, file, _, col) in enumerate(spots)]}
    layout = [{"page": 0, "row": n // 3, "col": n % 3, "key": k, "cue_ref": f"spot{n}"}
              for n, (_, _, k, _) in enumerate(spots)]
    layout.append({"page": 0, "row": 1, "col": 2, "key": "s",
                   "cue": control("stopwind", "106", "Fade the wind", "wind", "fade", fade_out, duration_ms=3000)})
    bus = lambda i, name, **kw: {"id": i, "name": name, "balance": 0.0, "mute": False, "routing": {}, "volume": 1.0, **kw}
    return {
        "format_version": 3, "name": "The Lighthouse", "active_list_id": "act", "active_set_id": "effects",
        "buses": [bus("main", "Main"), bus("fx", "Effects", volume=0.8),
                  bus("monitor", "Stage monitor", balance=-0.3, routing={"monitoring": "monitor_only", "tracks": 2})],
        "lists": [act, effects],
        "button_sets": [{"id": "effects", "name": "Spot effects", "rows": 3, "cols": 3, "pages": 1, "layout": layout}],
        "osc_destinations": [{"id": "desk", "name": "Lighting desk", "host": "192.0.2.20", "port": 8000}],
        "midi_destinations": [{"id": "fogger", "name": "Haze machine", "port_name": "loopMIDI Port"}],
        "http_destinations": [{"id": "foyer", "name": "Foyer sign", "base_url": "http://192.0.2.30",
                               "headers": [{"name": "Content-Type", "value": "application/json"}]}],
        "triggers": [
            {"id": "tr1", "enabled": True, "source": {"kind": "midi_note", "channel": 1, "number": 36, "address": ""},
             "action": {"kind": "transport", "params": {"op": "go"}}},
            {"id": "tr2", "enabled": True, "source": {"kind": "midi_note", "channel": 1, "number": 38, "address": ""},
             "action": {"kind": "cue", "params": {"cue_id": "spot0", "mode": "go"}}},
            {"id": "tr3", "enabled": True, "source": {"kind": "osc", "channel": 1, "number": 0, "address": "/spectra/panic"},
             "action": {"kind": "transport", "params": {"op": "panic"}}}],
        "feedback": [
            {"id": "fb1", "enabled": True, "state": {"kind": "cue", "params": {"cue_id": "radio"}},
             "output": {"destination": "fogger", "type": "note_on", "channel": 1, "number": 40, "on_value": 127, "off_value": 0}}],
    }


def main():
    out = Path(sys.argv[1])
    media = out / "media"
    media.mkdir(parents=True)
    make_sounds(media)
    lang = (sys.argv[2:] or ["en"])[0]
    make_pictures(media, lang)
    (out / translate("the-lighthouse.spectra", lang)).write_text(json.dumps(translate(build(), lang), indent=1), encoding="utf-8")


if __name__ == "__main__":
    main()
