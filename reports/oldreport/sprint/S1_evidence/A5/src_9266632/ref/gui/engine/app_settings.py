"""Unified QSettings store for ColongphuongGUI (revives all Options, Mate, Book & 2-Engine settings)."""

from __future__ import annotations

from dataclasses import dataclass, asdict
from typing import Any, Dict

from PyQt6.QtCore import QSettings


@dataclass
class AppSettingsData:
    # Language
    language: str = "vi"            # "vi" | "en" | "en_vi"
    # Appearance & Design (ShogiGUI compatible)
    theme: str = "preset"           # "preset" | "light" | "dark" | "wood"
    show_coords: bool = True
    show_move_hints: bool = True
    border_color: str = "#414141"
    coord_color: str = "#334155"
    coord_font_family: str = "Segoe UI"
    coord_font_size: int = 9
    last_move_bg_enabled: bool = True
    last_move_bg_color: str = "#ff6b6b"
    board_transparency: int = 255
    piece_image_enabled: bool = False
    piece_image_path: str = ""
    board_image_enabled: bool = False
    board_image_path: str = ""
    stand_image_enabled: bool = False
    stand_image_path: str = ""
    bg_image_enabled: bool = False
    bg_image_path: str = ""
    bg_image_placement: str = "Tile"  # "Tile" | "Center" | "Stretch" | "Zoom"
    draw_graph_linear: bool = True
    # Controls & General
    auto_confirm_rotate: bool = False
    confirm_exit_unsaved: bool = True
    confirm_resign: bool = True
    arrow_keys_vertical: bool = False
    # Sound (ShogiGUI compatible)
    sound_enabled: bool = True
    countdown_sound_enabled: bool = True
    custom_piece_sound_enabled: bool = False
    custom_piece_sound_path: str = ""
    result_sound_enabled: bool = False
    sound_volume: int = 80
    # Avatar aspect ratios
    avatar_aspect_cam: str = "1:1"    # "1:1" | "3:4" | "9:16"
    avatar_aspect_xanh: str = "1:1"   # "1:1" | "3:4" | "9:16"
    # Evaluation & Arrows
    eval_perspective: str = "cam"   # "cam" | "stm"
    multipv_arrows: int = 3
    show_arrow_scores: bool = True
    arrow_color_1: str = "#16a34a"
    arrow_color_2: str = "#2563eb"
    arrow_color_3: str = "#f59e0b"
    arrow_alpha: int = 205
    arrow_style: str = "solid"      # "solid" | "dashed" | "outline" | "tapered"
    arrow_thickness: int = 6        # 2..14 px
    arrow_head_size: int = 16       # 8..30 px
    sigmoid_scale: int = 600
    # Record & Protocol
    nodes_format: str = "compact"   # "compact" | "comma" | "plain"
    save_keep_comments: bool = True
    autosave_enabled: bool = True
    # Mate Search
    mate_engine_id: str = ""
    mate_timeout_s: int = 10
    mate_max_nodes: int = 5000000
    mate_max_ply: int = 31
    # Dual Engine (2-Engine Analysis)
    secondary_engine_id: str = ""
    secondary_engine_enabled: bool = False
    # Opening Book
    book_path: str = ""
    book_auto_mirror: bool = True


class AppSettingsStore:
    def __init__(self) -> None:
        self._qs = QSettings("ColongphuongGUI", "ColongphuongGUI")
        self.data = self.load()

    def load(self) -> AppSettingsData:
        d = AppSettingsData()
        for key, default_val in asdict(d).items():
            raw = self._qs.value(f"app/{key}", default_val)
            if isinstance(default_val, bool):
                if isinstance(raw, str):
                    val = raw.strip().lower() in ("1", "true", "yes", "on")
                else:
                    val = bool(raw)
            elif isinstance(default_val, int):
                try:
                    val = int(raw)
                except (TypeError, ValueError):
                    val = default_val
            else:
                val = str(raw) if raw is not None else default_val
            setattr(d, key, val)
        self.data = d
        return d

    def save(self, data: AppSettingsData | None = None) -> None:
        if data is not None:
            self.data = data
        for key, val in asdict(self.data).items():
            self._qs.setValue(f"app/{key}", val)
        self._qs.sync()

    def update(self, **kwargs: Any) -> AppSettingsData:
        for k, v in kwargs.items():
            if hasattr(self.data, k):
                setattr(self.data, k, v)
        self.save()
        return self.data

    def format_nodes(self, nodes: int) -> str:
        n = max(0, int(nodes))
        fmt = self.data.nodes_format
        if fmt == "plain":
            return str(n)
        if fmt == "comma":
            return f"{n:,}"
        if n >= 1_000_000:
            return f"{n / 1_000_000:.2f}M"
        if n >= 1_000:
            return f"{n / 1_000:.1f}K"
        return str(n)


_store: AppSettingsStore | None = None


def get_app_settings() -> AppSettingsStore:
    global _store
    if _store is None:
        _store = AppSettingsStore()
    return _store
