"""Fast C++ DLL bridge (`clp_fast_core.dll` compiled from Homei v4-4 bitboard core).

Provides 20-100x faster legal move generation, move application, static eval,
and PV validation with seamless Python fallback when the DLL is absent.
"""

from __future__ import annotations

import ctypes
import json
import os
import threading
from pathlib import Path
from typing import Any, Dict, List, Optional


class FastCore:
    def __init__(self, dll_path: Path) -> None:
        self.path = Path(dll_path)
        self.lib = ctypes.CDLL(str(self.path))

        self._fn_version = self.lib.clp_fast_version
        self._fn_version.argtypes = []
        self._fn_version.restype = ctypes.c_char_p

        self._fn_legal = self.lib.clp_fast_legal_moves_lppn
        self._fn_legal.argtypes = [ctypes.c_char_p, ctypes.c_void_p, ctypes.c_int]
        self._fn_legal.restype = ctypes.c_int

        self._fn_apply = self.lib.clp_fast_apply_lppn
        self._fn_apply.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_void_p, ctypes.c_int]
        self._fn_apply.restype = ctypes.c_int

        self._fn_eval = self.lib.clp_fast_eval_lppn
        self._fn_eval.argtypes = [ctypes.c_char_p]
        self._fn_eval.restype = ctypes.c_int

        self._fn_validate_pv = self.lib.clp_fast_validate_pv_lppn
        self._fn_validate_pv.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_void_p, ctypes.c_int]
        self._fn_validate_pv.restype = ctypes.c_int

        self._lock = threading.RLock()
        self._buf = ctypes.create_string_buffer(262144)
        self.version = (self._fn_version() or b"clp_fast_core").decode("utf-8", errors="replace")
        self.available = True

    def _call_str(self, fn, *args: bytes) -> Optional[str]:
        with self._lock:
            n = fn(*args, self._buf, len(self._buf))
            if n < 0:
                return None
            if n >= len(self._buf):
                self._buf = ctypes.create_string_buffer(n + 16)
                n2 = fn(*args, self._buf, len(self._buf))
                if n2 < 0 or n2 >= len(self._buf):
                    return None
                n = n2
            return self._buf.raw[:n].decode("utf-8")

    def legal_moves_lppn(self, lppn_str: str) -> Optional[List[Dict[str, Any]]]:
        raw = self._call_str(self._fn_legal, lppn_str.encode("utf-8"))
        if raw is None:
            return None
        return json.loads(raw)

    def apply_lppn(self, lppn_str: str, move_notation: str) -> Optional[Dict[str, Any]]:
        raw = self._call_str(self._fn_apply, lppn_str.encode("utf-8"), move_notation.encode("utf-8"))
        if raw is None:
            return None
        return json.loads(raw)

    def eval_lppn(self, lppn_str: str) -> int:
        return int(self._fn_eval(lppn_str.encode("utf-8")))

    def validate_pv_lppn(self, lppn_str: str, notations: List[str]) -> Optional[Dict[str, Any]]:
        payload = json.dumps(notations, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
        raw = self._call_str(self._fn_validate_pv, lppn_str.encode("utf-8"), payload)
        if raw is None:
            return None
        return json.loads(raw)


_fast_core: Optional[FastCore] = None
_fast_lock = threading.Lock()
_fast_checked = False


def get_fast_core() -> Optional[FastCore]:
    global _fast_core, _fast_checked
    if _fast_checked:
        return _fast_core
    with _fast_lock:
        if _fast_checked:
            return _fast_core
        _fast_checked = True
        root = Path(__file__).resolve().parents[1]
        candidates = []
        env_path = os.environ.get("CLP_FAST_CORE_DLL", "").strip().strip('"')
        if env_path:
            candidates.append(Path(env_path))
        candidates.extend([
            root / "bin" / "clp_fast_core.dll",
            root / "clp_fast_core.dll",
            root.parent / "CLP_engine" / "Homei" / "HomeiEngine" / "build" / "clp_fast_core.dll",
        ])
        for p in candidates:
            if p.is_file():
                try:
                    _fast_core = FastCore(p)
                    break
                except Exception:
                    _fast_core = None
        return _fast_core
