"""Synthesize the Endstone Manager v1.9.0 48 kHz 16-bit PCM sound-effect library.

Original procedural audio design:
- Cohesive modern, soft, tactile identity (warm marimba/glass fundamentals,
  gentle velocity-shaped transients, and subtle wooden air clicks).
- 48 kHz mono 16-bit PCM WAV, DC-removed, smoothly enveloped, peak-normalized
  to -4.5 to -3.5 dBFS so cues stay clear and pleasant at 55% master volume.
- Zero external or copyrighted audio assets.
"""

from math import exp, pi, sin, sqrt
from pathlib import Path
import json
import random
import struct
import wave


ROOT = Path(__file__).resolve().parents[1] / "resources" / "audio"
RATE = 48000

# (notes_hz, duration_s, timbre, target_dbfs)
# timbres: "tap" (soft tactile click), "glass" (warm bell/marimba),
#          "chime" (lush resonant chord tone), "wood" (gentle muted knock),
#          "alert" (clear non-harsh dual-partial cue), "voxel" (crisp soft step)
SOUNDS = {
    "ui": {
        "click":        ([540, 810],            0.052, "tap",   -5.5),
        "click_soft":   ([420],                 0.044, "tap",   -7.0),
        "press":        ([340],                 0.036, "wood",  -8.5),
        "navigation":   ([392.0, 523.25],       0.125, "glass", -5.5),
        "expand":       ([329.63, 493.88],      0.118, "glass", -6.0),
        "collapse":     ([493.88, 329.63],      0.115, "glass", -6.0),
        "tab":          ([587.33],              0.072, "tap",   -6.5),
        "toggle_on":    ([392.0, 587.33],       0.112, "glass", -5.5),
        "toggle_off":   ([523.25, 349.23],      0.115, "wood",  -6.0),
        "dialog_open":  ([293.66, 440.0, 587.33], 0.195, "chime", -5.5),
        "dialog_close": ([523.25, 392.0],       0.145, "glass", -6.0),
        "accept":       ([440.0, 659.25],       0.155, "chime", -4.8),
        "cancel":       ([440.0, 311.13],       0.150, "wood",  -5.8),
        "copy":         ([659.25, 880.0],       0.102, "tap",   -5.8),
        "invalid":      ([246.94, 207.65],      0.190, "alert", -4.8),
    },
    "server": {
        "start":        ([261.63, 329.63, 392.0, 523.25], 0.440, "chime", -4.2),
        "progress":     ([329.63, 440.0],       0.240, "glass", -5.5),
        "online":       ([329.63, 440.0, 554.37, 659.25], 0.720, "chime", -3.8),
        "shutdown":     ([440.0, 349.23, 261.63], 0.420, "glass", -4.6),
        "offline":      ([392.0, 293.66, 220.0], 0.520, "wood",  -4.6),
        "restart":      ([349.23, 261.63, 392.0, 523.25], 0.480, "glass", -4.4),
        "crash":        ([233.08, 196.0, 146.83], 0.540, "alert", -3.6),
        "failure":      ([277.18, 220.0, 185.0], 0.460, "alert", -3.9),
        "recovery":     ([293.66, 392.0, 493.88, 659.25], 0.620, "chime", -4.0),
        "connected":    ([392.0, 587.33],       0.275, "chime", -4.6),
        "disconnected": ([493.88, 329.63],      0.295, "wood",  -4.8),
    },
    "players": {
        "join":         ([440.0, 659.25],       0.210, "glass", -5.5),
        "leave":        ([587.33, 415.30],      0.215, "glass", -5.8),
        "moderation":   ([349.23, 466.16],      0.255, "alert", -5.0),
    },
    "content": {
        "install":      ([293.66, 392.0, 523.25, 659.25], 0.430, "chime", -4.2),
        "remove":       ([466.16, 311.13],      0.235, "wood",  -5.2),
        "scan":         ([329.63, 493.88, 659.25], 0.340, "glass", -5.0),
        "warning":      ([311.13, 369.99, 277.18], 0.365, "alert", -4.2),
        "saved":        ([440.0, 587.33],       0.220, "chime", -4.6),
    },
    "files": {
        "change":       ([392.0, 523.25],       0.160, "glass", -5.8),
        "saved":        ([440.0, 659.25],       0.215, "chime", -4.8),
        "archive":      ([261.63, 349.23, 523.25], 0.380, "glass", -4.8),
        "world_switch": ([246.94, 329.63, 493.88], 0.490, "chime", -4.5),
        "world_transfer": ([293.66, 392.0, 523.25, 659.25], 0.540, "chime", -4.4),
    },
    "backups": {
        "start":        ([261.63, 392.0],       0.295, "glass", -5.0),
        "completed":    ([293.66, 392.0, 493.88, 587.33], 0.580, "chime", -4.0),
        "verified":     ([392.0, 523.25, 783.99], 0.430, "chime", -4.2),
        "failed":       ([246.94, 293.66, 185.0], 0.460, "alert", -3.9),
        "restore":      ([261.63, 329.63, 440.0, 587.33], 0.640, "chime", -4.0),
        "task":         ([349.23, 466.16],      0.265, "glass", -5.0),
    },
    "notifications": {
        "notice":       ([440.0, 554.37],       0.255, "chime", -4.6),
        "success":      ([349.23, 440.0, 587.33], 0.390, "chime", -4.2),
        "warning":      ([329.63, 392.0, 293.66], 0.360, "alert", -4.0),
        "error":        ([261.63, 207.65, 174.61], 0.460, "alert", -3.8),
        "critical":     ([220.0, 311.13, 220.0, 174.61], 0.580, "alert", -3.5),
        "recovery":     ([349.23, 493.88, 659.25], 0.410, "chime", -4.2),
        "performance":  ([311.13, 392.0, 329.63], 0.380, "alert", -4.2),
    },
    "worldprep": {
        "start":        ([293.66, 369.99, 440.0], 0.340, "glass", -4.5),
        "pause":        ([440.0, 329.63],       0.240, "wood",  -5.0),
        "completed":    ([329.63, 440.0, 523.25, 659.25], 0.640, "chime", -3.8),
    },
    "updates": {
        "available":    ([392.0, 493.88, 659.25], 0.390, "chime", -4.5),
    },
    "variants": {
        "minimal":      ([493.88],              0.068, "tap",   -7.0),
        "voxel":        ([329.63, 493.88],      0.105, "voxel", -5.8),
    },
}


def one_pole_lowpass(samples, cutoff_hz):
    if not samples:
        return samples
    dt = 1.0 / RATE
    rc = 1.0 / (2.0 * pi * cutoff_hz)
    alpha = dt / (rc + dt)
    out = [0.0] * len(samples)
    y = 0.0
    for i, x in enumerate(samples):
        y += alpha * (x - y)
        out[i] = y
    return out


def synth_note(age, freq, gate, timbre, rng):
    if age < 0.0 or age >= gate:
        return 0.0
    if timbre == "tap":
        attack = min(age / 0.0018, 1.0)
        decay = exp(-age / max(gate * 0.24, 0.010))
        body = sin(2 * pi * freq * age) * 0.85 + sin(2 * pi * freq * 1.98 * age) * 0.22
        transient = exp(-age / 0.004) * rng.uniform(-0.18, 0.18)
        tail = min((gate - age) / 0.008, 1.0)
        return attack * decay * tail * (body + transient)
    if timbre == "wood":
        attack = min(age / 0.003, 1.0)
        decay = exp(-age / max(gate * 0.30, 0.022))
        pitch_env = 1.0 + 0.03 * exp(-age / 0.014)
        body = sin(2 * pi * freq * pitch_env * age) * 0.90 + sin(2 * pi * freq * 2.02 * age) * 0.14
        tail = min((gate - age) / 0.016, 1.0)
        return attack * decay * tail * body
    if timbre == "glass":
        attack = min(age / 0.0045, 1.0)
        decay = exp(-age / max(gate * 0.36, 0.035))
        body = (
            sin(2 * pi * freq * age) * 0.82
            + sin(2 * pi * freq * 2.002 * age) * 0.22 * exp(-age / 0.085)
            + sin(2 * pi * freq * 3.006 * age) * 0.07 * exp(-age / 0.045)
        )
        tail = min((gate - age) / 0.022, 1.0)
        return attack * decay * tail * body
    if timbre == "chime":
        attack = min(age / 0.007, 1.0)
        decay = exp(-age / max(gate * 0.44, 0.060))
        shimmer = 1.0 + 0.0025 * sin(2 * pi * 5.2 * age)
        body = (
            sin(2 * pi * freq * shimmer * age) * 0.78
            + sin(2 * pi * freq * 2.003 * age) * 0.24 * exp(-age / 0.14)
            + sin(2 * pi * freq * 3.0 * age) * 0.09 * exp(-age / 0.08)
            + sin(2 * pi * freq * 0.5 * age) * 0.10 * exp(-age / 0.22)
        )
        tail = min((gate - age) / 0.040, 1.0)
        return attack * decay * tail * body
    if timbre == "alert":
        attack = min(age / 0.006, 1.0)
        decay = exp(-age / max(gate * 0.38, 0.040))
        body = (
            sin(2 * pi * freq * age) * 0.72
            + sin(2 * pi * freq * 1.503 * age) * 0.20 * exp(-age / 0.10)
            + sin(2 * pi * freq * 2.0 * age) * 0.16 * exp(-age / 0.07)
        )
        tail = min((gate - age) / 0.025, 1.0)
        return attack * decay * tail * body
    # voxel: crisp soft square-ish blend through lowpass
    attack = min(age / 0.0025, 1.0)
    decay = exp(-age / max(gate * 0.28, 0.018))
    body = sin(2 * pi * freq * age) * 0.75 + sin(2 * pi * freq * 3.0 * age) * 0.22 + rng.uniform(-0.08, 0.08) * exp(-age / 0.006)
    tail = min((gate - age) / 0.012, 1.0)
    return attack * decay * tail * body


def generate(path, notes, duration, seed, timbre, target_dbfs):
    rng = random.Random(seed)
    n_samples = round(RATE * duration)
    step = (duration * 0.66 / len(notes)) if len(notes) > 1 else 0.0
    gate = max(duration - step * max(len(notes) - 1, 0), 0.036)
    buf = [0.0] * n_samples
    for i in range(n_samples):
        t = i / RATE
        v = 0.0
        for idx, freq in enumerate(notes):
            v += synth_note(t - idx * step, freq, gate, timbre, rng)
        buf[i] = v

    # Gentle tonal low-pass to remove digital harshness
    cutoff = {"tap": 5200, "wood": 2800, "glass": 4800, "chime": 5600, "alert": 3800, "voxel": 3400}[timbre]
    buf = one_pole_lowpass(buf, cutoff)

    # Remove DC offset
    mean = sum(buf) / max(len(buf), 1)
    buf = [x - mean for x in buf]

    # Smooth global head/tail fade
    head = min(int(RATE * 0.002), len(buf) // 4)
    tail = min(int(RATE * 0.010), len(buf) // 3)
    for i in range(head):
        buf[i] *= i / max(head, 1)
    for i in range(tail):
        buf[-1 - i] *= i / max(tail, 1)

    # Normalize to target dBFS peak with soft safety ceiling
    peak = max((abs(x) for x in buf), default=1e-9)
    target_amp = 10.0 ** (target_dbfs / 20.0)
    gain = target_amp / max(peak, 1e-9)
    pcm = bytearray()
    for x in buf:
        y = max(-0.98, min(0.98, x * gain))
        pcm.extend(struct.pack("<h", int(round(y * 32767.0))))

    path.parent.mkdir(parents=True, exist_ok=True)
    with wave.open(str(path), "wb") as wav:
        wav.setparams((1, 2, RATE, 0, "NONE", "not compressed"))
        wav.writeframes(pcm)


def main():
    manifest = {}
    for category, sounds in SOUNDS.items():
        for name, (notes, duration, timbre, target_dbfs) in sounds.items():
            rel = f"{category}/{name}.wav"
            generate(ROOT / rel, notes, duration, sum(rel.encode()) * 131 + 17, timbre, target_dbfs)
            manifest[rel] = round(duration * 1000)
    (ROOT / "manifest.json").write_text(
        json.dumps({"sampleRate": RATE, "profile": "endstone-v1.9-soft-tactile", "durationMs": manifest}, indent=2) + "\n",
        encoding="utf-8",
    )
    print(f"Generated {len(manifest)} 48 kHz PCM sound assets in {ROOT}")


if __name__ == "__main__":
    main()
