"""Engine evaluation helpers, chess-style move classifications, and LPGF 2.1 codecs."""

from __future__ import annotations

import math
import re
from typing import Any, Dict, Iterable, List, Optional, Tuple

from .pieces import Player

# Classification metadata (key -> standard glyph, human label, graph color hex)
MOVE_CLASS_META: Dict[str, Dict[str, str]] = {
    "best": {"glyph": "!", "label": "Best", "vi": "Nước tốt nhất", "color": "#16a34a"},
    "good": {"glyph": "", "label": "Good", "vi": "Tốt", "color": "#65a30d"},
    "inaccuracy": {"glyph": "?!", "label": "Inaccuracy", "vi": "Thiếu chính xác", "color": "#eab308"},
    "bad": {"glyph": "?", "label": "Bad", "vi": "Sai lầm (Bad)", "color": "#f97316"},
    "miss": {"glyph": "?!", "label": "Miss", "vi": "Bỏ lỡ cơ hội (Miss)", "color": "#c026d3"},
    "blunder": {"glyph": "??", "label": "Blunder", "vi": "Nước thảm họa (Blunder)", "color": "#dc2626"},
}

ENGINE_GLYPHS = ("!!", "??", "!?", "?!", "!", "?")
MATE_SCORE_BASE = 30000


def cp_to_win_pct(cam_cp: Optional[int]) -> Optional[float]:
    """Converts CAM-perspective centipawns to CAM win percentage [0.0, 100.0]."""
    if cam_cp is None:
        return None
    if abs(cam_cp) >= 20000:
        return 100.0 if cam_cp > 0 else 0.0
    return 100.0 / (1.0 + math.pow(10.0, -float(cam_cp) / 600.0))


def info_to_cam_eval(info: Any) -> Optional[Dict[str, Any]]:
    """Extracts a normalized CAM-perspective evaluation record from an EngineInfo."""
    score = getattr(info, "score", None)
    if score is None:
        return None
    score_kind = getattr(info, "score_kind", "cp") or "cp"
    root_side = getattr(info, "root_side", None)
    score_persp = getattr(info, "score_perspective", "unknown")
    is_cam_pov = (root_side == "CAM") or (score_persp == "CAM")

    mate_val: Optional[int] = None
    if score_kind == "mate":
        if int(score) == 0:
            # Terminal checkmate at root: side to move lost.
            cam_cp = -MATE_SCORE_BASE if root_side == "CAM" else MATE_SCORE_BASE
            mate_val = 0
        else:
            signed_mate = int(score) if is_cam_pov else -int(score)
            mate_val = signed_mate
            cam_cp = (MATE_SCORE_BASE - min(999, abs(signed_mate))) * (1 if signed_mate > 0 else -1)
    else:
        cam_cp = int(score) if is_cam_pov else -int(score)

    pv_list = list(getattr(info, "pv", None) or [])
    best_move = pv_list[0] if pv_list else ""
    out: Dict[str, Any] = {
        "cp": int(cam_cp),
        "score_kind": score_kind,
        "win_pct": round(cp_to_win_pct(int(cam_cp)) or 50.0, 1),
    }
    if mate_val is not None:
        out["mate"] = mate_val
    if getattr(info, "depth", None) is not None:
        out["depth"] = int(info.depth)
    if getattr(info, "nodes", None) is not None:
        out["nodes"] = int(info.nodes)
    if getattr(info, "nps", None) is not None:
        out["nps"] = int(info.nps)
    if getattr(info, "time_ms", None) is not None:
        out["time_ms"] = int(info.time_ms)
    if best_move:
        out["best"] = str(best_move)
    if pv_list:
        out["pv"] = [str(m) for m in pv_list[:8]]
    return out


def _normalize_move_core(text: str) -> str:
    """Strips parenthesized source square and optional rotate_after=0 arrow suffix for move equality."""
    s = re.sub(r"\([a-i][1-9]\)$", "", (text or "").strip())
    return s


def _moves_match(played_text: str, best_text: str) -> bool:
    if not played_text or not best_text:
        return False
    p = _normalize_move_core(played_text)
    b = _normalize_move_core(best_text)
    if p == b:
        return True
    # Compare with dot-source stripped when unique core already matches
    p_nodot = re.sub(r"\.[a-i][1-9]$", "", p)
    b_nodot = re.sub(r"\.[a-i][1-9]$", "", b)
    if p_nodot == b_nodot and (p.count(".") == 0 or b.count(".") == 0):
        return True
    return False


def classify_move_eval(
    mover: Player,
    played_notation: str,
    before_eval: Dict[str, Any],
    after_eval: Dict[str, Any],
) -> Dict[str, Any]:
    """Computes Chess-style classification (best/good/inaccuracy/bad/miss/blunder) for one move."""
    before_cp = int(before_eval["cp"])
    after_cp = int(after_eval["cp"])
    pov_before = before_cp if mover is Player.CAM else -before_cp
    pov_after = after_cp if mover is Player.CAM else -after_cp

    before_win = cp_to_win_pct(pov_before) or 50.0
    after_win = cp_to_win_pct(pov_after) or 50.0

    # Preserving a forced mate is never penalized for depth distance shifts.
    if pov_before >= 15000 and pov_after >= 15000:
        cp_loss = 0
        win_loss = 0.0
    else:
        cp_loss = max(0, pov_before - pov_after)
        win_loss = max(0.0, before_win - after_win)

    best_move = str(before_eval.get("best") or "")
    played_is_best = _moves_match(played_notation, best_move)

    before_mate = before_eval.get("score_kind") == "mate" and pov_before > 0
    after_kept_mate = after_eval.get("score_kind") == "mate" and pov_after > 0

    if played_is_best or (cp_loss <= 10 and win_loss < 1.0):
        cls = "best"
    elif (
        (before_mate and not after_kept_mate and pov_after >= 100)
        or (pov_before >= 250 and before_win >= 70.0 and win_loss >= 10.0 and pov_after >= -50)
    ):
        # Player missed a forced mate or clear winning punish while still staying OK/ahead.
        cls = "miss"
    elif win_loss >= 20.0 or cp_loss >= 300:
        cls = "blunder"
    elif win_loss >= 10.0 or cp_loss >= 150:
        cls = "bad"
    elif win_loss >= 5.0 or cp_loss >= 75:
        cls = "inaccuracy"
    else:
        cls = "good"

    meta = MOVE_CLASS_META[cls]
    result = dict(after_eval)
    cam_win = cp_to_win_pct(after_cp)
    if cam_win is not None:
        result["win_pct"] = round(cam_win, 1)
    result["class"] = cls
    result["glyph"] = meta["glyph"]
    result["cp_loss"] = int(cp_loss)
    result["win_loss"] = round(float(win_loss), 1)
    if best_move:
        result["best"] = best_move
    if before_eval.get("pv"):
        result["best_pv"] = list(before_eval["pv"])[:8]
    return result


def move_accuracy(win_loss: float) -> float:
    """Standard win-percent-loss -> single-move accuracy [0, 100]."""
    wl = max(0.0, float(win_loss))
    acc = 103.1668 * math.exp(-0.04354 * wl) - 3.1669
    return max(0.0, min(100.0, acc))


def game_summary_stats(nodes: Iterable[Any]) -> Dict[str, Any]:
    """Aggregates classification counts and average accuracy for CAM and XANH."""
    counts = {
        Player.CAM: {k: 0 for k in MOVE_CLASS_META},
        Player.XANH: {k: 0 for k in MOVE_CLASS_META},
    }
    accs = {Player.CAM: [], Player.XANH: []}
    analyzed_moves = 0

    for node in nodes:
        if getattr(node, "parent", None) is None:
            continue
        ev = (getattr(node, "metadata", None) or {}).get("engine_eval")
        if not isinstance(ev, dict):
            continue
        cls = ev.get("class")
        if cls not in MOVE_CLASS_META:
            continue
        mover = getattr(node.parent, "_snapshot_current", None)
        if mover not in (Player.CAM, Player.XANH):
            ply = 0
            w = node.parent
            while getattr(w, "parent", None) is not None:
                ply += 1
                w = w.parent
            mover = Player.CAM if ply % 2 == 0 else Player.XANH
        counts[mover][cls] += 1
        if "win_loss" in ev:
            accs[mover].append(move_accuracy(float(ev["win_loss"])))
        analyzed_moves += 1

    def _avg(lst: List[float]) -> Optional[float]:
        return round(sum(lst) / len(lst), 1) if lst else None

    return {
        "analyzed_moves": analyzed_moves,
        "cam": dict(counts[Player.CAM]),
        "xanh": dict(counts[Player.XANH]),
        "cam_accuracy": _avg(accs[Player.CAM]),
        "xanh_accuracy": _avg(accs[Player.XANH]),
    }


def _escape_braces(text: str) -> str:
    return (text or "").replace("{", "(").replace("}", ")").replace("\n", " ").strip()


def format_eval_annotation(eval_data: Optional[Dict[str, Any]], comment: str = "") -> str:
    """Formats a readable, lossless LPGF 2.1 `{...}` brace block for a move or root node."""
    parts: List[str] = []
    if isinstance(eval_data, dict) and eval_data:
        cls = eval_data.get("class")
        if cls:
            parts.append(str(cls))
        if eval_data.get("score_kind") == "mate" and "mate" in eval_data:
            mv = int(eval_data["mate"])
            parts.append(f"eval:Mate {mv:+d}" if mv != 0 else "eval:Mate 0")
        elif "cp" in eval_data:
            cp = int(eval_data["cp"])
            parts.append(f"eval:{cp:+d} cp")
        if "win_pct" in eval_data:
            parts.append(f"win:{float(eval_data['win_pct']):.1f}%")
        if "cp_loss" in eval_data or "win_loss" in eval_data:
            cpl = int(eval_data.get("cp_loss", 0))
            wll = float(eval_data.get("win_loss", 0.0))
            if cpl > 0 or wll > 0.0:
                parts.append(f"loss:-{cpl} cp (-{wll:.1f}%)")
        if eval_data.get("depth") is not None:
            parts.append(f"depth:{int(eval_data['depth'])}")
        if eval_data.get("best"):
            parts.append(f"best:{_escape_braces(str(eval_data['best']))}")
        pv_list = eval_data.get("best_pv") or eval_data.get("pv")
        if isinstance(pv_list, list) and pv_list:
            parts.append("pv:" + " ".join(_escape_braces(str(x)) for x in pv_list[:8]))
    clean_comment = _escape_braces(comment)
    if clean_comment:
        parts.append(f"note:{clean_comment}" if parts else clean_comment)
    if not parts:
        return ""
    return "{" + " | ".join(parts) + "}"


def parse_eval_annotation(brace_text: str) -> Tuple[Optional[Dict[str, Any]], str]:
    """Parses a `{...}` LPGF 2.1 annotation into `(engine_eval_dict, human_comment)`."""
    inner = (brace_text or "").strip()
    if inner.startswith("{") and inner.endswith("}"):
        inner = inner[1:-1].strip()
    if not inner:
        return None, ""

    eval_data: Dict[str, Any] = {}
    notes: List[str] = []
    segments = [seg.strip() for seg in inner.split("|")]
    recognized_any = False

    for seg in segments:
        if not seg:
            continue
        low = seg.lower()
        if low in MOVE_CLASS_META:
            eval_data["class"] = low
            eval_data["glyph"] = MOVE_CLASS_META[low]["glyph"]
            recognized_any = True
            continue
        if low.startswith("eval:"):
            val = seg.split(":", 1)[1].strip()
            m_mate = re.match(r"^Mate\s*([+-]?\d+)$", val, re.IGNORECASE)
            if m_mate:
                mv = int(m_mate.group(1))
                eval_data["score_kind"] = "mate"
                eval_data["mate"] = mv
                eval_data["cp"] = 0 if mv == 0 else (MATE_SCORE_BASE - min(999, abs(mv))) * (1 if mv > 0 else -1)
                recognized_any = True
                continue
            m_cp = re.match(r"^([+-]?\d+)\s*cp$", val, re.IGNORECASE)
            if m_cp:
                eval_data["score_kind"] = "cp"
                eval_data["cp"] = int(m_cp.group(1))
                recognized_any = True
                continue
        if low.startswith("win:"):
            m_w = re.match(r"^win:\s*([0-9]+(?:\.[0-9]+)?)%$", seg, re.IGNORECASE)
            if m_w:
                eval_data["win_pct"] = float(m_w.group(1))
                recognized_any = True
                continue
        if low.startswith("loss:"):
            m_l = re.match(r"^loss:\s*-?(\d+)\s*cp(?:\s*\(-?([0-9]+(?:\.[0-9]+)?)%\))?$", seg, re.IGNORECASE)
            if m_l:
                eval_data["cp_loss"] = int(m_l.group(1))
                if m_l.group(2) is not None:
                    eval_data["win_loss"] = float(m_l.group(2))
                recognized_any = True
                continue
        if low.startswith("depth:"):
            m_d = re.match(r"^depth:\s*(\d+)$", seg, re.IGNORECASE)
            if m_d:
                eval_data["depth"] = int(m_d.group(1))
                recognized_any = True
                continue
        if low.startswith("best:"):
            eval_data["best"] = seg.split(":", 1)[1].strip()
            recognized_any = True
            continue
        if low.startswith("pv:"):
            pv_str = seg.split(":", 1)[1].strip()
            eval_data["best_pv"] = pv_str.split() if pv_str else []
            recognized_any = True
            continue
        if low.startswith("note:"):
            notes.append(seg.split(":", 1)[1].strip())
            recognized_any = True
            continue
        notes.append(seg)

    if not recognized_any:
        return None, inner
    if "cp" in eval_data and "win_pct" not in eval_data:
        wp = cp_to_win_pct(int(eval_data["cp"]))
        if wp is not None:
            eval_data["win_pct"] = round(wp, 1)
    return (eval_data or None), " | ".join(notes)
