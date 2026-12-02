"""Sound synthesizer, player, and Shogi-style main/byoyomi countdown tracker."""

from __future__ import annotations

import math
import os
import struct
import sys
import wave
from pathlib import Path
from typing import Optional

from engine.app_settings import get_app_settings

_SOUNDS_DIR = Path(__file__).resolve().parent.parent / "assets" / "sounds"


def _write_wav(path: Path, samples: list[float], sample_rate: int = 22050) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    with wave.open(str(path), "wb") as wf:
        wf.setnchannels(1)
        wf.setsampwidth(2)
        wf.setframerate(sample_rate)
        frames = bytearray()
        for s in samples:
            val = max(-1.0, min(1.0, s))
            frames += struct.pack("<h", int(val * 32767))
        wf.writeframes(bytes(frames))


def ensure_default_sounds() -> dict[str, Path]:
    """Synthesize clean wooden piece-snap & countdown WAVs if missing."""
    _SOUNDS_DIR.mkdir(parents=True, exist_ok=True)
    sr = 22050
    paths = {
        "piece": _SOUNDS_DIR / "piece_snap.wav",
        "tick": _SOUNDS_DIR / "countdown_tick.wav",
        "urgent": _SOUNDS_DIR / "countdown_urgent.wav",
        "result": _SOUNDS_DIR / "game_result.wav",
    }

    if not paths["piece"].exists():
        # Crisp wooden Shogi 'pachi!' snap (~80ms)
        dur = 0.08
        n = int(sr * dur)
        samples = []
        import random
        rng = random.Random(42)
        for i in range(n):
            t = i / sr
            env = math.exp(-t * 68.0)
            click = (rng.uniform(-1.0, 1.0) * 0.45) * math.exp(-t * 160.0)
            wood = 0.65 * math.sin(2 * math.pi * 780.0 * t) + 0.35 * math.sin(2 * math.pi * 1420.0 * t)
            samples.append(0.85 * env * (wood * 0.65 + click))
        _write_wav(paths["piece"], samples, sr)

    if not paths["tick"].exists():
        # Clean chime tick (~140ms) for 1h/30m/10m/1m/30s/20s/10s milestones
        dur = 0.14
        n = int(sr * dur)
        samples = []
        for i in range(n):
            t = i / sr
            env = min(1.0, t / 0.008) * math.exp(-t * 24.0)
            s = 0.75 * math.sin(2 * math.pi * 880.0 * t) + 0.25 * math.sin(2 * math.pi * 1760.0 * t)
            samples.append(0.65 * env * s)
        _write_wav(paths["tick"], samples, sr)

    if not paths["urgent"].exists():
        # Elongated continuous tone (~850ms) for final 5..1s countdown
        dur = 0.85
        n = int(sr * dur)
        samples = []
        for i in range(n):
            t = i / sr
            env = min(1.0, t / 0.015) * (1.0 - max(0.0, (t - 0.70) / 0.15))
            s = 0.7 * math.sin(2 * math.pi * 987.77 * t) + 0.25 * math.sin(2 * math.pi * 1975.53 * t)
            samples.append(0.55 * env * s)
        _write_wav(paths["urgent"], samples, sr)

    if not paths["result"].exists():
        # Two-note resolution chime (~420ms)
        dur = 0.42
        n = int(sr * dur)
        samples = []
        for i in range(n):
            t = i / sr
            freq = 659.25 if t < 0.16 else 880.0
            lt = t if t < 0.16 else (t - 0.16)
            env = min(1.0, lt / 0.01) * math.exp(-lt * 10.0)
            samples.append(0.55 * env * math.sin(2 * math.pi * freq * t))
        _write_wav(paths["result"], samples, sr)

    return paths


def play_wav_async(path: str | Path) -> bool:
    """Play a WAV file asynchronously without blocking the UI thread."""
    p = str(path)
    if not p or not os.path.isfile(p):
        return False
    if sys.platform.startswith("win"):
        try:
            import winsound
            winsound.PlaySound(p, winsound.SND_FILENAME | winsound.SND_ASYNC | winsound.SND_NODEFAULT)
            return True
        except Exception:
            return False
    return False


class SoundManager:
    def __init__(self) -> None:
        self._paths = ensure_default_sounds()

    def play_piece(self) -> None:
        d = get_app_settings().data
        if not d.sound_enabled:
            return
        if d.custom_piece_sound_enabled and d.custom_piece_sound_path and os.path.isfile(d.custom_piece_sound_path):
            play_wav_async(d.custom_piece_sound_path)
        else:
            play_wav_async(self._paths["piece"])

    def play_countdown_tick(self) -> None:
        if get_app_settings().data.countdown_sound_enabled:
            play_wav_async(self._paths["tick"])

    def play_countdown_urgent(self) -> None:
        if get_app_settings().data.countdown_sound_enabled:
            play_wav_async(self._paths["urgent"])

    def play_result(self) -> None:
        if get_app_settings().data.result_sound_enabled:
            play_wav_async(self._paths["result"])

    def test_custom_or_default(self, custom_path: str = "") -> bool:
        if custom_path and os.path.isfile(custom_path):
            return play_wav_async(custom_path)
        return play_wav_async(self._paths["piece"])


class CountdownTracker:
    """Tracks per-player time milestones for Shogi-style countdown audio."""

    MAIN_MILESTONES = (1800, 600, 60, 30, 20, 10)
    BYOYOMI_MILESTONES = (30, 20, 10)

    def __init__(self, sound_mgr: SoundManager) -> None:
        self._sound = sound_mgr
        self._state: dict[object, dict[str, object]] = {}

    def reset(self) -> None:
        self._state.clear()

    def on_turn_start(self, player) -> None:
        st = self._state.get(player)
        if st is not None:
            st["byo_milestones"] = set()
            st["byo_urgent_sec"] = None

    def check(self, player, main_ms: int, period_ms: int, period_remaining_ms: int, untimed: bool = False) -> None:
        if untimed:
            return
        st = self._state.setdefault(
            player,
            {
                "in_byoyomi": False,
                "last_hour": None,
                "main_milestones": set(),
                "main_urgent_sec": None,
                "byo_milestones": set(),
                "byo_urgent_sec": None,
            },
        )
        if main_ms > 0:
            sec = (main_ms + 999) // 1000
            # Every 1 hour when > 1 hour (triggers right at 2h, 1h, ...)
            if sec >= 3600:
                hr_band = (sec - 1) // 3600
                if st["last_hour"] is not None and hr_band < int(st["last_hour"]):
                    self._sound.play_countdown_tick()
                st["last_hour"] = hr_band

            # 30m, 10m, 1m, 30s, 20s, 10s
            done_m = st["main_milestones"]
            for m in self.MAIN_MILESTONES:
                if sec <= m and m not in done_m:
                    # Only trigger if we actually crossed into this milestone band
                    done_m.add(m)
                    if sec >= m - 2:
                        self._sound.play_countdown_tick()
                    break

            # Final 5 seconds: continuous/repeated per-second urgent sound
            if 1 <= sec <= 5:
                if st["main_urgent_sec"] != sec:
                    st["main_urgent_sec"] = sec
                    self._sound.play_countdown_urgent()
        elif period_ms > 0:
            if not st["in_byoyomi"]:
                st["in_byoyomi"] = True
                st["byo_milestones"] = set()
                st["byo_urgent_sec"] = None
            sec = (period_remaining_ms + 999) // 1000
            done_b = st["byo_milestones"]
            for m in self.BYOYOMI_MILESTONES:
                if sec <= m and m not in done_b:
                    done_b.add(m)
                    if sec >= m - 2:
                        self._sound.play_countdown_tick()
                    break
            if 1 <= sec <= 5:
                if st["byo_urgent_sec"] != sec:
                    st["byo_urgent_sec"] = sec
                    self._sound.play_countdown_urgent()


_SOUND_SINGLETON: Optional[SoundManager] = None


def get_sound_manager() -> SoundManager:
    global _SOUND_SINGLETON
    if _SOUND_SINGLETON is None:
        _SOUND_SINGLETON = SoundManager()
    return _SOUND_SINGLETON
