"""Rebuild the original Endstone Manager PCM sound library using Python 3."""

from math import exp, pi, sin
from pathlib import Path
import json
import random
import struct
import wave


ROOT = Path(__file__).resolve().parents[1] / "resources" / "audio"
RATE = 24000
# Each motif defines its notes, the duration, and the overtone and texture mix.
SOUNDS = {
    "ui": {
        "click": ([500], .055), "click_soft": ([390], .045), "press": ([325], .039),
        "navigation": ([366, 544], .115), "expand": ([267, 463], .108),
        "collapse": ([444, 272], .105), "tab": ([689], .074),
        "toggle_on": ([361, 631], .103), "toggle_off": ([522, 297], .114),
        "dialog_open": ([275, 390, 572], .168), "dialog_close": ([531, 351], .127),
        "accept": ([430, 629], .133), "cancel": ([450, 291], .149),
        "copy": ([580, 756], .099), "invalid": ([229, 196], .177),
    },
    "server": {
        "start": ([195, 294, 390], .380), "progress": ([283, 359], .245),
        "online": ([292, 436, 553, 668], .780), "shutdown": ([384, 290, 222], .383),
        "offline": ([519, 384, 257], .580), "restart": ([340, 245, 364], .440),
        "crash": ([227, 191, 146], .510), "failure": ([264, 209, 185], .438),
        "recovery": ([228, 347, 461, 612], .672), "connected": ([342, 532], .278),
        "disconnected": ([486, 307], .293),
    },
    "players": {
        "join": ([429, 587], .198), "leave": ([549, 408], .203),
        "moderation": ([385, 463], .248),
    },
    "content": {
        "install": ([284, 396, 515], .410), "remove": ([470, 304], .230),
        "scan": ([310, 441, 620], .335), "warning": ([270, 314, 254], .368),
        "saved": ([457, 607], .213),
    },
    "files": {
        "change": ([342, 503], .163), "saved": ([424, 583], .219),
        "archive": ([249, 327, 474], .385), "world_switch": ([214, 321, 483], .530),
        "world_transfer": ([267, 359, 525, 620], .563),
    },
    "backups": {
        "start": ([188, 276], .307), "completed": ([260, 390, 521, 643], .633),
        "verified": ([381, 523, 669], .436), "failed": ([213, 277, 173], .473),
        "restore": ([209, 316, 453, 635], .710), "task": ([304, 399], .273),
    },
    "notifications": {
        "notice": ([400, 535], .215), "success": ([315, 438, 614], .372),
        "warning": ([311, 365, 298], .341), "error": ([242, 199, 169], .488),
        "critical": ([220, 309, 208, 161], .567), "recovery": ([361, 486, 644], .363),
        "performance": ([286, 367, 301], .385),
    },
    "variants": {
        "minimal": ([438], .070), "voxel": ([280, 429], .104),
    },
}


def generate(path, notes, duration, seed, texture):
    noise = random.Random(seed)
    step = duration * .80 / len(notes)
    gate = max(step * 1.65, .042)
    samples = bytearray()
    for sample in range(round(RATE * duration)):
        time = sample / RATE
        value = 0.0
        for index, frequency in enumerate(notes):
            age = time - index * step
            if not 0 <= age < gate:
                continue
            envelope = min(age / .005, 1.0) * exp(-4 * age / gate)
            envelope *= min((gate - age) / .012, 1.0)
            phase = 2 * pi * age * frequency
            tone = sin(phase) + .23 * sin(2.001 * phase) + .09 * sin(3.005 * phase)
            value += envelope * (tone + texture * noise.uniform(-1, 1))
        fade = min(1.0, (duration - time) / .008)
        samples.extend(struct.pack("<h", round(value * fade * 6800)))
    path.parent.mkdir(parents=True, exist_ok=True)
    with wave.open(str(path), "wb") as wav:
        wav.setparams((1, 2, RATE, 0, "NONE", "not compressed"))
        wav.writeframes(samples)


def main():
    manifest = {}
    for category, sounds in SOUNDS.items():
        for name, (notes, duration) in sounds.items():
            path = f"{category}/{name}.wav"
            generate(ROOT / path, notes, duration, sum(path.encode()), .20 if name == "voxel" else .025)
            manifest[path] = round(duration * 1000)
    (ROOT / "manifest.json").write_text(
        json.dumps({"sampleRate": RATE, "durationMs": manifest}, indent=2) + "\n", encoding="utf-8"
    )


if __name__ == "__main__":
    main()
