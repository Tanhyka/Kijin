import json
import os
import re
from datetime import datetime
from typing import Dict, Any, List, Optional, Tuple, Iterable

from engine.board import Board
from engine.game import Game, MoveNode, _position_hash
from engine.pieces import Piece, PieceType, Player, PIECE_CODE, NON_ROTATABLE, initial_facing
import engine.rules as rules
from engine.rules import Move
from engine.eval_annotations import (
    ENGINE_GLYPHS,
    cp_to_win_pct,
    format_eval_annotation,
    game_summary_stats,
    parse_eval_annotation,
)

ROWS = "abcdefghi"
COLS = "987654321"
DIR_MAP = {"^": 0, "˄": 0, ">": 1, "v": 2, "V": 2, "˅": 2, "<": 3}
DIR_SYMBOLS = {0: "^", 1: ">", 2: "v", 3: "<"}
FULLWIDTH_COLS = "  ９ ８ ７ ６ ５ ４ ３ ２ １"

HEADER_KEYS = {
    "Tên Phòng:": "room_name",
    "Ngày Giờ Chơi:": "date",
    "Ngày Giờ Lưu:": "save_date",
    "Kỳ Thủ Thắng:": "winner",
    "Kỳ Thủ Cầm Cam:": "player_cam",
    "Kỳ Thủ Cầm Xanh:": "player_xanh",
}

POSITION_PREFIX = "#position "
COMPAT_LEGACY_TURNABOUT = "legacy-turnabout=1"

_BRANCH_HEADER_PATTERN = re.compile(
    r"^\s*(?:nhánh|nhanh)\s*:\s*(?:nước|nuoc)\s*(?:thứ|thu)?\s*(\d+)",
    re.IGNORECASE,
)

# One normalized numbered move, used by both modern LPGF and legacy TXT.
# Supports 1.P*b7, 5.Sb8(a8), 9.Bd8.d9(c8), 17.Bc2<(c3), 19.[B]c6>(c6), 40.L=(c5)
_MOVE_PATTERN = re.compile(
    r"^\s*(\d+)(?:[\.\s]\s*|\s+)(?:(Resign|Xin\s*thua|Xin\s*hàng|Xin\s*hang)|"
    r"(?:(\[?)([VTSKXLBP])\]?(\*?)([a-i][1-9]|=)([>^<˅˄vV]?)(?:\.([a-i][1-9]))?(?:\(([a-i][1-9])\))?))\s*$",
    re.IGNORECASE,
)

_TXT_MOVE_BODY_PATTERN = re.compile(
    r"(?:(?:Resign|Xin\s*thua|Xin\s*hàng|Xin\s*hang)|#|"
    r"(?:\[[VTSKXLBP]\]|[VTSKXLBP])\*?(?:[a-i][1-9]|=)"
    r"[>^<˅˄vV]?(?:\.[a-i][1-9])?(?:\([a-i][1-9]\))?)",
    re.IGNORECASE,
)


class IllegalRecordMoveError(ValueError):
    """Raised when an illegal, ambiguous, or invalid move is encountered in a record."""
    def __init__(
        self,
        message: str,
        *,
        move_no: int = 0,
        move_text: str = "",
        game: Any = None,
        metadata: Optional[Dict[str, Any]] = None,
        applied_moves: int = 0,
    ):
        super().__init__(message)
        self.move_no = move_no
        self.move_text = move_text
        self.game = game
        self.metadata = metadata or {}
        self.applied_moves = applied_moves


def pos_to_sq(pos: Tuple[int, int]) -> str:
    """Converts a (row, col) matrix index to board notation (e.g., (0, 8) -> 'a1')."""
    return f"{ROWS[pos[0]]}{COLS[pos[1]]}"


def sq_to_pos(sq_str: str) -> Optional[Tuple[int, int]]:
    """Converts board notation (e.g., 'a1') to a (row, col) matrix index."""
    if len(sq_str) < 2 or sq_str[0].lower() not in ROWS or sq_str[1] not in COLS:
        return None
    return ROWS.index(sq_str[0].lower()), COLS.index(sq_str[1])


def strip_source_square(notation: str) -> str:
    """Strips parenthesized source square (e.g. 'Sb8(a8)' -> 'Sb8', '19.[B]c6>(c6)' -> '19.[B]c6>')."""
    return re.sub(r"\([a-i][1-9]\)$", "", notation.strip())


def _split_inline_annotation(raw_line: str) -> Tuple[str, str, Optional[Dict[str, Any]], str]:
    """Splits `<move_part> [glyph] [{annotation}]` into `(move_part, glyph, eval_data, comment)`."""
    s = (raw_line or "").strip()
    brace_raw = ""
    m_brace = re.search(r"\s*(\{[^{}]*\})\s*$", s)
    if m_brace:
        brace_raw = m_brace.group(1)
        s = s[:m_brace.start()].rstrip()

    glyph = ""
    m_glyph = re.search(r"\s+(!!|\?\?|!\?|\?!|!|\?)\s*$", s)
    if m_glyph:
        glyph = m_glyph.group(1)
        s = s[:m_glyph.start()].rstrip()

    eval_data, comment = parse_eval_annotation(brace_raw) if brace_raw else (None, "")
    return s, glyph, eval_data, comment


def _apply_node_annotation(
    node: Optional[MoveNode],
    glyph: str = "",
    eval_data: Optional[Dict[str, Any]] = None,
    comment: str = "",
) -> None:
    if node is None:
        return
    if glyph and glyph in ("!", "?", "!!", "??", "!?", "?!"):
        node.glyphs = [g for g in node.glyphs if g not in ("!", "?", "!!", "??", "!?", "?!")]
        node.glyphs.append(glyph)
    elif eval_data and eval_data.get("glyph") and not node.glyphs:
        g = str(eval_data["glyph"])
        if g in ("!", "?", "!!", "??", "!?", "?!"):
            node.glyphs.append(g)
    if eval_data:
        node.metadata["engine_eval"] = eval_data
    if comment:
        node.comment = comment


def detect_ascii_board(text: str) -> bool:
    """Detects whether text contains a 9x9 ASCII CLP board diagram."""
    return bool(re.search(r"\+[-]{27}\+", text) and re.search(r"\|\s*.*?\s*\|[a-i]", text, re.IGNORECASE))


def format_ascii_board(board: Board, turn: Player, base_ply: int = 0) -> str:
    """Formats a CLP Board, turn, and starting ply into standard 9x9 ASCII board diagram."""
    def format_piece(p: Piece) -> str:
        code = PIECE_CODE[p.ptype]
        prefix = "c" if p.owner == Player.CAM else ""
        default_f = 2 if p.owner == Player.CAM else 0
        can_rot = p.ptype not in NON_ROTATABLE
        facing_sym = ""
        if can_rot and (p.facing % 4) != default_f:
            facing_sym = DIR_SYMBOLS[p.facing % 4]
        return f"{prefix}{code}{facing_sym}"

    def format_cell(sq) -> str:
        if sq.is_empty:
            return "∗"
        if len(sq.stack) == 1:
            return format_piece(sq.top)
        inner = "".join(format_piece(p) for p in sq.stack)
        return f"[{inner}]"

    def format_hand(hand_pieces: list) -> str:
        if not hand_pieces:
            return "không"
        counts: Dict[PieceType, int] = {}
        for pt in hand_pieces:
            counts[pt] = counts.get(pt, 0) + 1
        order = [
            PieceType.BINH,
            PieceType.KI,
            PieceType.XA,
            PieceType.SI,
            PieceType.TUONG,
            PieceType.LONG,
            PieceType.PHUONG,
            PieceType.VUONG,
        ]
        parts = []
        for pt in sorted(counts.keys(), key=lambda x: order.index(x) if x in order else 99):
            c = counts[pt]
            code = PIECE_CODE[pt]
            parts.append(f"{code}{c}" if c > 1 else f"{code}")
        return " ".join(parts)

    lines = []
    cam_hand = board.prisoners[Player.CAM] + board.reserve[Player.CAM]
    lines.append(f"Cam: {format_hand(cam_hand)}")
    lines.append(FULLWIDTH_COLS)
    lines.append("+---------------------------+")
    for r in range(9):
        cells = [format_cell(board.sq(r, c)) for c in range(9)]
        row_str = " ".join(cells)
        lines.append(f"| {row_str}|{ROWS[r]}")
    lines.append("+---------------------------+")
    xanh_hand = board.prisoners[Player.XANH] + board.reserve[Player.XANH]
    lines.append(f"Xanh: {format_hand(xanh_hand)}")
    turn_str = "Cam" if turn == Player.CAM else "Xanh"
    lines.append(f"Lượt đi: {turn_str}")
    if base_ply > 0:
        lines.append(f"{base_ply} ...")
    return "\n".join(lines)


def parse_ascii_board(text: str) -> Optional[Tuple[Board, Player, int]]:
    """Parses a 9x9 ASCII CLP board diagram into (Board, Player, base_ply)."""
    if not detect_ascii_board(text):
        return None

    code_to_ptype = {
        "V": PieceType.VUONG,
        "T": PieceType.TUONG,
        "S": PieceType.SI,
        "K": PieceType.KI,
        "X": PieceType.XA,
        "L": PieceType.LONG,
        "P": PieceType.PHUONG,
        "B": PieceType.BINH,
    }

    board = Board()
    board.reserve = {Player.CAM: [], Player.XANH: []}
    board.prisoners = {Player.CAM: [], Player.XANH: []}
    turn = Player.CAM
    base_ply = 0

    lines = [l.strip() for l in text.strip().splitlines() if l.strip()]

    # 1. Cam hand
    # Anchor to line start so "Kỳ Thủ Cầm Cam: <name>" is not read as a hand.
    m_cam = re.search(r"^[ \t]*Cam\s*:[ \t]*(.*)$", text, re.IGNORECASE | re.MULTILINE)
    if m_cam:
        raw = m_cam.group(1).strip()
        if raw.lower() != "không":
            for token in raw.split():
                m_t = re.match(r"([VLPTSKXB])(\d*)", token, re.IGNORECASE)
                if m_t:
                    code, cnt_s = m_t.groups()
                    cnt = int(cnt_s) if cnt_s else 1
                    pt = code_to_ptype[code.upper()]
                    board.prisoners[Player.CAM].extend([pt] * cnt)

    # 2. Rows
    row_pattern = re.compile(r"^\|\s*(.*?)\s*\|([a-i])\s*$", re.IGNORECASE)
    piece_pattern = re.compile(r"(c?)([VLPTSKXB])([>^v<]?)", re.IGNORECASE)
    row_map = {ch: i for i, ch in enumerate(ROWS)}

    for line in lines:
        m_r = row_pattern.match(line)
        if m_r:
            content_str, r_ch = m_r.groups()
            r_idx = row_map[r_ch.lower()]
            tokens = content_str.split()
            if len(tokens) != 9:
                continue
            for c_idx, tok in enumerate(tokens):
                if tok in ("∗", "*", "."):
                    continue
                if tok.startswith("[") and tok.endswith("]"):
                    inner = tok[1:-1]
                    matches = piece_pattern.findall(inner)
                    for c_prefix, pcode, f_sym in matches:
                        owner = Player.CAM if c_prefix.lower() == "c" else Player.XANH
                        pt = code_to_ptype[pcode.upper()]
                        default_f = 2 if owner == Player.CAM else 0
                        facing = DIR_MAP[f_sym] if f_sym else default_f
                        board.sq(r_idx, c_idx).stack.append(Piece(pt, owner, facing))
                else:
                    m_p = re.match(r"^(c?)([VLPTSKXB])([>^v<]?)$", tok, re.IGNORECASE)
                    if m_p:
                        c_prefix, pcode, f_sym = m_p.groups()
                        owner = Player.CAM if c_prefix.lower() == "c" else Player.XANH
                        pt = code_to_ptype[pcode.upper()]
                        default_f = 2 if owner == Player.CAM else 0
                        facing = DIR_MAP[f_sym] if f_sym else default_f
                        board.sq(r_idx, c_idx).stack.append(Piece(pt, owner, facing))

    # 3. Xanh hand
    m_xanh = re.search(r"^[ \t]*Xanh\s*:[ \t]*(.*)$", text, re.IGNORECASE | re.MULTILINE)
    if m_xanh:
        raw = m_xanh.group(1).strip()
        if raw.lower() != "không":
            for token in raw.split():
                m_t = re.match(r"([VLPTSKXB])(\d*)", token, re.IGNORECASE)
                if m_t:
                    code, cnt_s = m_t.groups()
                    cnt = int(cnt_s) if cnt_s else 1
                    pt = code_to_ptype[code.upper()]
                    board.prisoners[Player.XANH].extend([pt] * cnt)

    # 4. Turn
    m_turn = re.search(r"Lượt\s*đi\s*:\s*(Cam|Xanh)", text, re.IGNORECASE)
    if m_turn:
        turn = Player.CAM if m_turn.group(1).lower() == "cam" else Player.XANH

    # 5. Ply
    m_ply = re.search(r"^[ \t]*([0-9]+)[ \t]*\.\.\.[ \t\r]*$", text, re.MULTILINE)
    if m_ply:
        base_ply = int(m_ply.group(1))

    return board, turn, base_ply


def _extract_branch_blocks(content: str) -> Tuple[str, List[Tuple[int, List[str]]]]:
    """Separates mainline text from branch blocks labeled 'nhánh: nước thứ N'."""
    lines = content.splitlines()
    mainline_lines: List[str] = []
    branches: List[Tuple[int, List[str]]] = []

    curr_branch_ply: Optional[int] = None
    curr_branch_lines: List[str] = []

    for line in lines:
        m_br = _BRANCH_HEADER_PATTERN.match(line)
        if m_br:
            if curr_branch_ply is not None:
                branches.append((curr_branch_ply, curr_branch_lines))
            curr_branch_ply = int(m_br.group(1))
            curr_branch_lines = []
            continue

        if curr_branch_ply is not None:
            curr_branch_lines.append(line)
        else:
            mainline_lines.append(line)

    if curr_branch_ply is not None:
        branches.append((curr_branch_ply, curr_branch_lines))

    return "\n".join(mainline_lines), branches


def _pseudo_legacy_compatible_moves(game: Game) -> List[Move]:
    """Return pseudo-legal moves plus compatibility-only 180° rotations for old records."""
    base_moves = [] if game.result is not None else list(rules.generate_moves(game.board, game.current))
    out = list(base_moves)
    seen = {(m.kind, m.src, m.dst, m.ptype, m.facing, m.rotate_after) for m in out}
    added_rotate_src = set()

    for lm in base_moves:
        if lm.ptype in NON_ROTATABLE:
            continue

        if lm.kind in ("single", "team") and lm.rotate_after == 0:
            extra = Move(
                kind=lm.kind,
                src=lm.src,
                dst=lm.dst,
                ptype=lm.ptype,
                facing=lm.facing,
                rotate_after=2,
            )
            key = (extra.kind, extra.src, extra.dst, extra.ptype, extra.facing, extra.rotate_after)
            if key not in seen:
                out.append(extra)
                seen.add(key)

        if lm.kind == "rotate" and lm.src not in added_rotate_src:
            extra = Move(kind="rotate", src=lm.src, ptype=lm.ptype, rotate_after=2)
            key = (extra.kind, extra.src, extra.dst, extra.ptype, extra.facing, extra.rotate_after)
            if key not in seen:
                out.append(extra)
                seen.add(key)
            added_rotate_src.add(lm.src)

    return out


def _legacy_compatible_moves(game: Game) -> List[Move]:
    return [m for m in _pseudo_legacy_compatible_moves(game) if _record_candidate_is_legal(game, m)]


def _record_candidate_is_legal(game: Game, move: Move) -> bool:
    try:
        b2 = game.board.clone()
        rules.apply_move(b2, game.current, move)
        return not rules.is_in_check(b2, game.current)
    except (ValueError, IndexError):
        return False


def _commit_loaded_move(game: Game, move: Move, notation_text: str, *, bypass_validate: bool = False) -> bool:
    return game.commit_prevalidated_move(
        move,
        notation_text=notation_text,
        check_terminal=False,
    )


def _base_position_payload(board: Board, current: Player) -> Dict[str, Any]:
    squares = []
    for r in range(9):
        for c in range(9):
            stack = board.sq(r, c).stack
            if not stack:
                continue
            squares.append([
                r,
                c,
                [[p.ptype.name, p.owner.name, int(p.facing) % 4] for p in stack],
            ])

    return {
        "current": current.name,
        "squares": squares,
        "reserve": {
            pl.name: [ptype.name for ptype in board.reserve[pl]]
            for pl in Player
        },
        "prisoners": {
            pl.name: [ptype.name for ptype in board.prisoners[pl]]
            for pl in Player
        },
    }


def _board_from_base_payload(payload: Dict[str, Any]) -> Tuple[Board, Player]:
    if not isinstance(payload, dict):
        raise ValueError("Invalid #position payload")

    try:
        current = Player[payload["current"]]
    except (KeyError, TypeError) as exc:
        raise ValueError("Invalid player in #position payload") from exc

    board = Board()
    board.reserve = {Player.CAM: [], Player.XANH: []}
    board.prisoners = {Player.CAM: [], Player.XANH: []}

    try:
        squares = payload.get("squares", [])
        for entry in squares:
            r, c, pieces = entry
            r, c = int(r), int(c)
            if not Board.in_bounds(r, c):
                raise ValueError(f"Invalid square in #position: {(r, c)}")
            stack = []
            for ptype_name, owner_name, facing in pieces:
                stack.append(Piece(PieceType[ptype_name], Player[owner_name], int(facing) % 4))
            board.sq(r, c).stack = stack

        for pl in Player:
            board.reserve[pl] = [PieceType[name] for name in payload.get("reserve", {}).get(pl.name, [])]
            board.prisoners[pl] = [PieceType[name] for name in payload.get("prisoners", {}).get(pl.name, [])]
    except (KeyError, TypeError, ValueError) as exc:
        if isinstance(exc, ValueError) and str(exc).startswith("Invalid square"):
            raise
        raise ValueError("Invalid piece data in #position payload") from exc

    return board, current


def _filter_record_move_candidates(
    game: Game,
    candidates: Iterable[Move],
    *,
    is_drop: bool,
    is_team: bool,
    pcode: str,
    dst_pos: Tuple[int, int],
    src_pos: Optional[Tuple[int, int]],
    has_dir_sym: bool,
    target_facing: int,
) -> List[Move]:
    """Filter candidate moves matching parsed notation fields and board legality."""
    pcode_upper = pcode.upper()
    out: List[Move] = []
    for lm in candidates:
        if is_drop and lm.kind != "drop":
            continue
        if not is_drop and (
            (is_team and lm.kind != "team")
            or (not is_team and lm.kind not in ("single", "rotate"))
        ):
            continue
        if (lm.kind != "rotate" and lm.dst != dst_pos) or (lm.kind == "rotate" and lm.src != dst_pos):
            continue
        if src_pos and lm.src != src_pos:
            continue

        if is_drop:
            if PIECE_CODE.get(lm.ptype) != pcode_upper:
                continue
        else:
            sq_src = game.board.sq(*lm.src)
            if sq_src.is_empty or PIECE_CODE.get(sq_src.top.ptype) != pcode_upper:
                continue

        if lm.ptype not in NON_ROTATABLE:
            if lm.kind == "drop":
                if lm.facing != target_facing:
                    continue
            elif not has_dir_sym:
                if lm.rotate_after % 4 != 0:
                    continue
            else:
                sq_src = game.board.sq(*lm.src)
                init_f = sq_src.top.facing if not sq_src.is_empty else 0
                if (init_f + lm.rotate_after) % 4 != target_facing:
                    continue

        if _record_candidate_is_legal(game, lm):
            out.append(lm)
    return out


def resolve_record_move_candidates(
    candidates: Iterable[Move],
    *,
    src_pos: Optional[Tuple[int, int]],
    dst_pos: Tuple[int, int],
) -> Optional[Move]:
    unique: List[Move] = []
    seen = set()
    for mv in candidates:
        key = (mv.kind, mv.src, mv.dst, mv.ptype, mv.facing, mv.rotate_after % 4)
        if key in seen:
            continue
        seen.add(key)
        unique.append(mv)

    if not unique:
        return None

    if src_pos is not None:
        exact = [mv for mv in unique if mv.src == src_pos]
        return exact[0] if len(exact) == 1 else None

    rotations = [
        mv for mv in unique
        if mv.kind == "rotate" and mv.src == dst_pos
    ]
    if len(rotations) == 1:
        return rotations[0]
    if rotations:
        return None

    if len(unique) == 1:
        return unique[0]

    return None


class LPGFNotation:
    """Handles serialization and parsing of .lpgf (v1.1 & v2.0) and historical .txt record files."""

    @staticmethod
    def export_lpgf(
        game: Game,
        player_cam: str = "",
        player_xanh: str = "",
        save_time: Optional[datetime] = None,
        metadata: Optional[Dict[str, Any]] = None,
        version: str = "2.0",
        evaluation_nodes: Optional[Dict[Any, Tuple[str, int]]] = None,
    ) -> str:
        """Serialize the game tree into LPGF 2.0 (default), LPGF 2.1 (with engine evals), or legacy LPGF 1.1."""
        save_time = save_time or datetime.now()
        meta = metadata or getattr(game, "metadata", {}) or {}
        name_cam = (player_cam or meta.get("player_cam") or "").strip()
        name_xanh = (player_xanh or meta.get("player_xanh") or "").strip()
        display_cam = name_cam or "Cam"
        display_xanh = name_xanh or "Xanh"
        room = meta.get("room_name") or meta.get("room") or "Phòng tập luyện"
        play_date = meta.get("play_time") or meta.get("date") or save_time.strftime("%d-%m-%Y %H:%M")

        # Collect active mainline
        path: List[MoveNode] = []
        curr = game.current_node
        while curr and curr.parent is not None:
            path.append(curr)
            curr = curr.parent
        path.reverse()
        curr = game.current_node
        while curr and curr.children:
            curr = curr.children[0]
            path.append(curr)

        winner_str = meta.get("winner") or "Chưa kết thúc"
        last_node = path[-1] if path else game.current_node
        res = getattr(last_node, "result", None) or game.result
        if res:
            res_lower = res.lower()
            winner_side = None
            if "cam thang" in res_lower:
                winner_side = Player.CAM
            elif "xanh thang" in res_lower:
                winner_side = Player.XANH
            elif res_lower.startswith("cam thua") or res_lower.startswith("cam xin thua"):
                winner_side = Player.XANH
            elif res_lower.startswith("xanh thua") or res_lower.startswith("xanh xin thua"):
                winner_side = Player.CAM

            if winner_side is Player.CAM:
                winner_str = f"{name_cam}(Cam) Thắng" if name_cam else "Cam Thắng"
            elif winner_side is Player.XANH:
                winner_str = f"{name_xanh}(Xanh) Thắng" if name_xanh else "Xanh Thắng"
            else:
                winner_str = res

        has_custom_root = game.has_custom_base_position()
        base_board, base_current = game.get_base_position()

        if str(version).startswith("1"):
            # Legacy LPGF 1.1 export
            lines = ["#lpgf version=1.1 encoding=UTF-8"]
            if has_custom_root:
                payload = _base_position_payload(base_board, base_current)
                lines.append(POSITION_PREFIX + json.dumps(payload, ensure_ascii=False, separators=(",", ":")))
            if meta.get("legacy_turnabout", False):
                lines.append(f"#compat {COMPAT_LEGACY_TURNABOUT}")
            if meta.get("source"):
                lines.append(f"#source {meta['source']}")

            lines.extend([
                f"Tên Phòng: {room}",
                f"Ngày Giờ Chơi: {play_date}",
                f"Ngày Giờ Lưu: {save_time.strftime('%d-%m-%Y %H:%M')}",
                f"Kỳ Thủ Thắng: {winner_str}",
                f"Kỳ Thủ Cầm Cam: {display_cam}",
                f"Kỳ Thủ Cầm Xanh: {display_xanh}",
                "",
            ])

            sim_board, sim_current = game.get_base_position()
            for idx, node in enumerate(path, 1):
                if not node.move:
                    continue
                notation_text = node.notation_text or node.move.notation(sim_board)
                lines.append(f"{idx}.{notation_text}")
                rules.apply_move(sim_board, sim_current, node.move)
                sim_current = rules.other(sim_current)

            if res:
                res_lower = res.lower()
                if "chieu het" in res_lower or "checkmate" in res_lower or "#" in res_lower:
                    lines.append(f"{len(path) + 1}.#")
                elif any(k in res_lower for k in ("xin thua", "xin hang", "resign")):
                    lines.append(f"{len(path) + 1}.Xin thua")
            return "\n".join(lines).rstrip() + "\n"

        is_v21 = str(version).startswith("2.1")
        eval_map = evaluation_nodes or {}

        def _node_eval_dict(nd: MoveNode) -> Optional[Dict[str, Any]]:
            ev = (getattr(nd, "metadata", None) or {}).get("engine_eval")
            if isinstance(ev, dict) and ev:
                return dict(ev)
            if nd in eval_map:
                _, cp_val = eval_map[nd]
                if cp_val is not None:
                    wp = cp_to_win_pct(int(cp_val))
                    return {"cp": int(cp_val), "score_kind": "cp", "win_pct": round(wp or 50.0, 1)}
            return None

        def _eval_suffix(nd: MoveNode) -> str:
            if not is_v21:
                return ""
            ev = _node_eval_dict(nd)
            glyph = ""
            if getattr(nd, "glyphs", None):
                glyph = str(nd.glyphs[0])
            elif isinstance(ev, dict) and ev.get("glyph"):
                glyph = str(ev["glyph"])
            brace = format_eval_annotation(ev, getattr(nd, "comment", ""))
            suffix = ""
            if glyph:
                suffix += f" {glyph}"
            if brace:
                suffix += f" {brace}"
            return suffix

        # Modern LPGF 2.0 / 2.1 export
        export_ver = "2.1" if is_v21 else "2.0"
        lines = [
            f"#lpgf version={export_ver} encoding=UTF-8",
            f"Tên Phòng: {room}",
            f"Ngày Giờ Chơi: {play_date}",
            f"Ngày Giờ Lưu: {save_time.strftime('%d-%m-%Y %H:%M')}",
            f"Kỳ Thủ Thắng: {winner_str}",
            f"Kỳ Thủ Cầm Cam: {display_cam}",
            f"Kỳ Thủ Cầm Xanh: {display_xanh}",
        ]
        if is_v21:
            analysis_cfg = meta.get("analysis") or (getattr(game, "metadata", {}) or {}).get("analysis")
            if isinstance(analysis_cfg, dict) and analysis_cfg:
                lines.append("#analysis " + json.dumps(analysis_cfg, ensure_ascii=False, separators=(",", ":")))
            summary = game_summary_stats(path)
            if summary.get("analyzed_moves", 0) > 0:
                lines.append("#summary " + json.dumps(summary, ensure_ascii=False, separators=(",", ":")))
        lines.append("")

        if has_custom_root:
            lines.append(format_ascii_board(base_board, base_current, getattr(game, "base_ply", 0)))
            lines.append("")

        if is_v21 and getattr(game, "root", None) is not None:
            root_ev = _node_eval_dict(game.root)
            root_brace = format_eval_annotation(root_ev, getattr(game.root, "comment", ""))
            if root_brace:
                lines.append(f"#root-eval {root_brace}")

        sim_board, sim_current = game.get_base_position()
        for idx, node in enumerate(path, 1):
            if not node.move:
                continue
            clean = strip_source_square(node.move.notation(sim_board) or node.notation_text)
            if node.move.kind != "drop" and node.move.rotate_after % 4 == 0 and node.move.kind != "rotate":
                clean = re.sub(r"([a-i][1-9]|=)[>^<˅˄vV](\.[a-i][1-9])?", r"\1\2", clean)
            clean = re.sub(r"\.[a-i][1-9]$", "", clean)

            if node.move.kind != "drop" and node.move.src:
                mv_str = f"{clean}({pos_to_sq(node.move.src)})"
            else:
                mv_str = clean
            lines.append(f"{idx}.{mv_str}{_eval_suffix(node)}")
            rules.apply_move(sim_board, sim_current, node.move)
            sim_current = rules.other(sim_current)

        if res:
            res_lower = res.lower()
            if "chieu het" in res_lower or "checkmate" in res_lower or "#" in res_lower:
                lines.append(f"{len(path) + 1}.#")
            elif any(k in res_lower for k in ("xin thua", "xin hang", "resign")):
                lines.append(f"{len(path) + 1}.Xin thua")

        # Variations (Biến nhánh)
        all_nodes = list(game.nodes())
        for node in all_nodes:
            if len(node.children) > 1:
                ancestors = []
                walk = node
                while walk.parent is not None:
                    ancestors.append(walk)
                    walk = walk.parent
                ancestors.reverse()
                v_base_board, v_base_current = game.get_base_position()
                for anc in ancestors:
                    if anc.move:
                        rules.apply_move(v_base_board, v_base_current, anc.move)
                        v_base_current = rules.other(v_base_current)
                branch_start_ply = len(ancestors) + 1
                for br_child in node.children[1:]:
                    lines.append("")
                    lines.append(f"nhánh: nước thứ {branch_start_ply}")
                    curr_br = br_child
                    br_board = v_base_board.clone()
                    br_current = v_base_current
                    step_ply = branch_start_ply
                    while curr_br:
                        if curr_br.move:
                            b_clean = strip_source_square(curr_br.move.notation(br_board) or curr_br.notation_text)
                            if curr_br.move.kind != "drop" and curr_br.move.rotate_after % 4 == 0 and curr_br.move.kind != "rotate":
                                b_clean = re.sub(r"([a-i][1-9]|=)[>^<˅˄vV](\.[a-i][1-9])?", r"\1\2", b_clean)
                            b_clean = re.sub(r"\.[a-i][1-9]$", "", b_clean)
                            if curr_br.move.kind != "drop" and curr_br.move.src:
                                b_str = f"{b_clean}({pos_to_sq(curr_br.move.src)})"
                            else:
                                b_str = b_clean
                            lines.append(f"{step_ply} {b_str}{_eval_suffix(curr_br)}")
                            rules.apply_move(br_board, br_current, curr_br.move)
                            br_current = rules.other(br_current)
                        step_ply += 1
                        curr_br = curr_br.children[0] if curr_br.children else None

        return "\n".join(lines).rstrip() + "\n"

    @staticmethod
    def export_txt(
        game: Game,
        player_cam: str = "",
        player_xanh: str = "",
        metadata: Optional[Dict[str, Any]] = None,
        save_time: Optional[datetime] = None,
    ) -> str:
        """Exports the active line to standard Vietnamese tournament 6-column TXT format (matching 238 sample games)."""
        meta = metadata or getattr(game, "metadata", {}) or {}
        name_cam = (player_cam or meta.get("player_cam") or "").strip()
        name_xanh = (player_xanh or meta.get("player_xanh") or "").strip()
        display_cam = name_cam or "Cam"
        display_xanh = name_xanh or "Xanh"
        room = meta.get("room_name") or meta.get("room") or "Phòng tập luyện"
        play_date = meta.get("play_time") or meta.get("date") or (save_time or datetime.now()).strftime("%d-%m-%Y %H:%M")
        winner = meta.get("winner") or (game.result if game.result else "Chưa kết thúc")

        lines = [
            "Kỳ Phổ Game Đấu",
            f"Tên Phòng: {room}",
            f"Ngày Giờ Chơi: {play_date}",
            f"Kỳ Thủ Thắng: {winner}",
            f"Kỳ Thủ Cầm Cam: {display_cam}",
            f"Kỳ Thủ Cầm Xanh: {display_xanh}",
            "",
        ]

        has_custom_root = game.has_custom_base_position()
        base_board, base_current = game.get_base_position()
        if has_custom_root:
            lines.append(format_ascii_board(base_board, base_current, getattr(game, "base_ply", 0)))
            lines.append("")

        path: List[MoveNode] = []
        curr = game.current_node
        while curr and curr.parent is not None:
            path.append(curr)
            curr = curr.parent
        path.reverse()
        curr = game.current_node
        while curr and curr.children:
            curr = curr.children[0]
            path.append(curr)

        def _format_txt_move(move: rules.Move, board: rules.Board, fallback_text: str = "") -> str:
            clean = strip_source_square(move.notation(board) or fallback_text)
            if move.kind != "drop" and move.rotate_after % 4 == 0 and move.kind != "rotate":
                clean = re.sub(r"([a-i][1-9]|=)[>^<˅˄vV](\.[a-i][1-9])?", r"\1\2", clean)
            return clean

        sim_board, sim_current = game.get_base_position()
        moves = []
        for idx, node in enumerate(path, 1):
            if not node.move:
                continue
            moves.append((idx, _format_txt_move(node.move, sim_board, node.notation_text)))
            rules.apply_move(sim_board, sim_current, node.move)
            sim_current = rules.other(sim_current)

        last_node = path[-1] if path else game.current_node
        res = getattr(last_node, "result", None) or game.result
        if res:
            res_lower = res.lower()
            if "chieu het" in res_lower or "checkmate" in res_lower or "#" in res_lower:
                moves.append((len(moves) + 1, "#"))
            elif any(k in res_lower for k in ("xin thua", "xin hang", "resign")):
                moves.append((len(moves) + 1, "Xin thua"))

        cols = 6
        for i in range(0, len(moves), cols):
            chunk = moves[i : i + cols]
            row_parts = []
            for move_num, mv in chunk:
                entry = f" {move_num}.{mv}" if move_num <= 9 else f"{move_num}.{mv}"
                row_parts.append(f"{entry:<18}")
            lines.append("".join(row_parts).rstrip())

        # Variations (Biến nhánh)
        all_nodes = list(game.nodes())
        for node in all_nodes:
            if len(node.children) > 1:
                ancestors = []
                walk = node
                while walk.parent is not None:
                    ancestors.append(walk)
                    walk = walk.parent
                ancestors.reverse()
                base_board, base_current = game.get_base_position()
                for anc in ancestors:
                    if anc.move:
                        rules.apply_move(base_board, base_current, anc.move)
                        base_current = rules.other(base_current)

                branch_start_ply = len(ancestors) + 1
                for br_child in node.children[1:]:
                    lines.append("")
                    lines.append(f"nhánh: nước thứ {branch_start_ply}")
                    br_moves = []
                    curr_br = br_child
                    br_board = base_board.clone()
                    br_current = base_current
                    step_ply = branch_start_ply
                    while curr_br:
                        if curr_br.move:
                            br_moves.append(
                                (step_ply, _format_txt_move(curr_br.move, br_board, curr_br.notation_text))
                            )
                            rules.apply_move(br_board, br_current, curr_br.move)
                            br_current = rules.other(br_current)
                        step_ply += 1
                        curr_br = curr_br.children[0] if curr_br.children else None

                    for bi in range(0, len(br_moves), cols):
                        b_chunk = br_moves[bi : bi + cols]
                        b_parts = []
                        for m_n, m_v in b_chunk:
                            b_ent = f" {m_n}.{m_v}" if m_n <= 9 else f"{m_n}.{m_v}"
                            b_parts.append(f"{b_ent:<18}")
                        lines.append("".join(b_parts).rstrip())

        lines.append("")
        return "\n".join(lines)

    @staticmethod
    def _metadata(content: str) -> Dict[str, Any]:
        metadata = {
            "version": "1.0",
            "room_name": "",
            "date": "",
            "save_date": "",
            "winner": "",
            "player_cam": "Cam",
            "player_xanh": "Xanh",
        }
        version_match = re.search(r"(?im)^#lpgf\s+version=([^\s]+)", content)
        if version_match:
            metadata["version"] = version_match.group(1)

        for line in content.splitlines():
            line_str = line.strip()
            if line_str.lower().startswith("#analysis "):
                try:
                    metadata["analysis"] = json.loads(line_str[len("#analysis "):].strip())
                except Exception:
                    pass
                continue
            if line_str.lower().startswith("#summary "):
                try:
                    metadata["summary"] = json.loads(line_str[len("#summary "):].strip())
                except Exception:
                    pass
                continue
            for prefix, key in HEADER_KEYS.items():
                if line_str.startswith(prefix):
                    val = line_str.split(":", 1)[1].strip()
                    metadata[key] = val
                    if prefix == "Ngày Giờ Lưu:" and not metadata.get("date"):
                        metadata["date"] = val
                    break
        return metadata

    @staticmethod
    def _seed_lppn(content: str):
        """Parse an optional ``#seed-lppn <lppn1 ...>`` header (None if absent)."""
        for raw_line in content.splitlines():
            line = raw_line.strip()
            if line.lower().startswith("#seed-lppn"):
                from .lppn import from_lppn, LPPNError
                try:
                    return from_lppn(line[len("#seed-lppn"):].strip())
                except LPPNError as exc:
                    raise ValueError(f"Invalid #seed-lppn header: {exc}") from exc
        return None

    @staticmethod
    def _base_ply(content: str) -> int:
        seed = LPGFNotation._seed_lppn(content)
        if seed is not None:
            return seed.ply
        res = parse_ascii_board(content) if detect_ascii_board(content) else None
        return res[2] if res else 0

    @staticmethod
    def _extract_base_position(content: str) -> Optional[Tuple[Board, Player]]:
        if detect_ascii_board(content):
            res = parse_ascii_board(content)
            if res:
                board, turn, base_ply = res
                return board, turn

        seed = LPGFNotation._seed_lppn(content)
        if seed is not None:
            return seed.board, seed.turn

        for raw_line in content.splitlines():
            line = raw_line.strip()
            if line.startswith(POSITION_PREFIX):
                raw_json = line[len(POSITION_PREFIX):].strip()
                try:
                    payload = json.loads(raw_json)
                except json.JSONDecodeError as exc:
                    raise ValueError("Invalid JSON in #position header") from exc
                return _board_from_base_payload(payload)
        return None

    @staticmethod
    def _has_legacy_compat_marker(content: str) -> bool:
        return any(
            line.strip().lower() == f"#compat {COMPAT_LEGACY_TURNABOUT}"
            for line in content.splitlines()
        )

    @staticmethod
    def _apply_numbered_moves(
        content: str,
        game: Game,
        numbered_moves: Iterable[str],
        *,
        allow_legacy_turnabout: bool = False,
        base_position: Optional[Tuple[Board, Player]] = None,
        legacy_txt_semantics: bool = False,
        allow_hash_mate: bool = False,
        branches: Optional[List[Tuple[int, List[str]]]] = None,
        truncate_on_illegal: bool = False,
    ) -> Dict[str, Any]:
        """Apply already separated numbered move strings and branch variations to ``game``."""
        metadata = LPGFNotation._metadata(content)
        if base_position is None:
            game.reset()
        else:
            board, player_to_move = base_position
            game.set_base_position(board, player_to_move)

        if isinstance(metadata.get("analysis"), dict):
            game.metadata["analysis"] = metadata["analysis"]
        if isinstance(metadata.get("summary"), dict):
            game.metadata["analysis_summary"] = metadata["summary"]

        for raw_line in content.splitlines():
            s_line = raw_line.strip()
            if s_line.lower().startswith("#root-eval "):
                ev_data, root_cmt = parse_eval_annotation(s_line[len("#root-eval "):].strip())
                _apply_node_annotation(game.root, "", ev_data, root_cmt)
                break

        last_dst_pos = None
        expected_no = 1

        for raw_move in numbered_moves:
            raw_line = raw_move.strip()
            if not raw_line:
                continue
            line, inline_glyph, inline_eval, inline_comment = _split_inline_annotation(raw_line)
            if not line:
                continue

            hash_match = re.match(r"^\s*(\d+)\.\s*#\s*$", line)
            if hash_match:
                move_no = int(hash_match.group(1))
                if not allow_hash_mate:
                    if truncate_on_illegal:
                        metadata["truncated_illegal_move"] = raw_move
                        metadata["illegal_move_no"] = move_no
                        break
                    raise IllegalRecordMoveError(
                        f"Ký hiệu chiếu hết không hợp lệ tại nước {move_no}: {raw_move}",
                        move_no=move_no,
                        move_text=raw_move,
                        game=game,
                        metadata=metadata,
                        applied_moves=len(list(game.nodes())) - 1,
                    )
                expected_no = move_no + 1
                if game.result is None:
                    winner = rules.other(game.current)
                    game.result = f"{winner.name} thang (Chieu het)"
                    game.current_node.result = game.result
                    game.refresh_current_snapshot()
                break

            match = _MOVE_PATTERN.match(line)
            if not match:
                if truncate_on_illegal:
                    metadata["truncated_illegal_move"] = raw_move
                    metadata["illegal_move_no"] = expected_no
                    break
                raise IllegalRecordMoveError(
                    f"Cú pháp nước đi không hợp lệ tại nước {expected_no}: {raw_move}",
                    move_no=expected_no,
                    move_text=raw_move,
                    game=game,
                    metadata=metadata,
                    applied_moves=len(list(game.nodes())) - 1,
                )

            (
                move_no_text,
                resign_tag,
                is_team_open,
                pcode,
                is_drop,
                dst_sq,
                dir_sym,
                dot_src,
                paren_src,
            ) = match.groups()
            move_no = int(move_no_text)

            if move_no != expected_no:
                # If move number skips slightly in loose txt, accommodate if sequential
                expected_no = move_no + 1
            else:
                expected_no += 1

            if resign_tag:
                game.resign()
                break

            dst_pos = last_dst_pos if dst_sq == "=" else sq_to_pos(dst_sq)
            if dst_pos is None:
                if truncate_on_illegal:
                    metadata["truncated_illegal_move"] = line
                    metadata["illegal_move_no"] = move_no
                    break
                raise IllegalRecordMoveError(
                    f"Ô đích không hợp lệ tại nước {move_no}: {dst_sq}",
                    move_no=move_no,
                    move_text=line,
                    game=game,
                    metadata=metadata,
                    applied_moves=len(list(game.nodes())) - 1,
                )
            last_dst_pos = dst_pos
            is_team = bool(is_team_open)
            src_pos = sq_to_pos(paren_src) if paren_src else (sq_to_pos(dot_src) if dot_src else None)

            current_player = game.current
            target_facing = DIR_MAP.get(dir_sym) if dir_sym else initial_facing(current_player)

            pseudo_moves = list(rules.generate_moves(game.board, game.current))
            matching_moves = _filter_record_move_candidates(
                game,
                pseudo_moves,
                is_drop=is_drop,
                is_team=is_team,
                pcode=pcode,
                dst_pos=dst_pos,
                src_pos=src_pos,
                has_dir_sym=bool(dir_sym),
                target_facing=target_facing,
            )
            if not matching_moves and legacy_txt_semantics and not is_drop:
                # Historical web TXT sometimes wrote `[B]c3>` for an in-place rotation on a stack,
                # or omitted brackets on a team move. Fall back to the opposite `is_team` interpretation.
                matching_moves = _filter_record_move_candidates(
                    game,
                    pseudo_moves,
                    is_drop=is_drop,
                    is_team=(not is_team),
                    pcode=pcode,
                    dst_pos=dst_pos,
                    src_pos=src_pos,
                    has_dir_sym=bool(dir_sym),
                    target_facing=target_facing,
                )
            if not matching_moves and allow_legacy_turnabout:
                legacy_moves = _pseudo_legacy_compatible_moves(game)
                matching_moves = _filter_record_move_candidates(
                    game,
                    legacy_moves,
                    is_drop=is_drop,
                    is_team=is_team,
                    pcode=pcode,
                    dst_pos=dst_pos,
                    src_pos=src_pos,
                    has_dir_sym=bool(dir_sym),
                    target_facing=target_facing,
                )
                if not matching_moves and legacy_txt_semantics and not is_drop:
                    matching_moves = _filter_record_move_candidates(
                        game,
                        legacy_moves,
                        is_drop=is_drop,
                        is_team=(not is_team),
                        pcode=pcode,
                        dst_pos=dst_pos,
                        src_pos=src_pos,
                        has_dir_sym=bool(dir_sym),
                        target_facing=target_facing,
                    )

            matched_move = resolve_record_move_candidates(
                matching_moves,
                src_pos=src_pos,
                dst_pos=dst_pos,
            )
            if matched_move is None:
                if matching_moves:
                    err_msg = (
                        f"Nước đi không rõ ràng tại nước {move_no}: {line}; "
                        "cần thêm ô nguồn để phân biệt"
                    )
                else:
                    err_msg = f"Nước đi không hợp lệ (illegal move) tại nước {move_no}: {line}"

                if truncate_on_illegal:
                    metadata["truncated_illegal_move"] = line
                    metadata["illegal_move_no"] = move_no
                    break
                raise IllegalRecordMoveError(
                    err_msg,
                    move_no=move_no,
                    move_text=line,
                    game=game,
                    metadata=metadata,
                    applied_moves=len(list(game.nodes())) - 1,
                )

            raw_notation = line.split(".", 1)[1].strip() if "." in line else line
            clean_notation = strip_source_square(raw_notation)
            bypass = (
                allow_legacy_turnabout
                and matched_move.kind != "drop"
                and matched_move.rotate_after % 4 == 2
            )
            if not _commit_loaded_move(game, matched_move, clean_notation, bypass_validate=bypass):
                if truncate_on_illegal:
                    metadata["truncated_illegal_move"] = line
                    metadata["illegal_move_no"] = move_no
                    break
                raise IllegalRecordMoveError(
                    f"Không thể thực hiện nước đi tại nước {move_no}: {line}",
                    move_no=move_no,
                    move_text=line,
                    game=game,
                    metadata=metadata,
                    applied_moves=len(list(game.nodes())) - 1,
                )
            _apply_node_annotation(game.current_node, inline_glyph, inline_eval, inline_comment)

        # Checkmate or terminal detection at end of mainline
        if game.result is None:
            status = rules.game_status(game.board, game.current)
            if status == "checkmate":
                game.result = f"{rules.other(game.current).name} thang (Chieu het)"
            elif status == "stalemate":
                game.result = f"{rules.other(game.current).name} thang (Doi thu bi PAT)"
            if game.result is not None:
                game.current_node.result = game.result
                game.refresh_current_snapshot()

        mainline_end = game.current_node

        # Apply variations if any
        if branches:
            def _n_ply(n):
                p = 0
                c = n
                while c.parent is not None:
                    p += 1
                    c = c.parent
                return p

            all_main_nodes = list(game.nodes())
            for br_ply, br_lines in branches:
                parent_candidates = [n for n in all_main_nodes if _n_ply(n) == br_ply - 1]
                if not parent_candidates:
                    continue
                branch_parent = parent_candidates[0]
                game.go_to_node(branch_parent)

                # Parse and apply branch moves (preserving per-line LPGF 2.1 glyphs & {eval})
                br_items: List[Tuple[str, str, Optional[Dict[str, Any]], str]] = []
                single_line_br_pat = re.compile(
                    r"^\s*\d+(?:[\.\s]\s*|\s+)(?:Resign|Xin\s*thua|Xin\s*hàng|Xin\s*hang|#|"
                    r"(?:\[[VTSKXLBP]\]|[VTSKXLBP])\*?(?:[a-i][1-9]|=)[>^<˅˄vV]?(?:\.[a-i][1-9])?(?:\([a-i][1-9]\))?)"
                    r"(?:\s+(?:!!|\?\?|!\?|\?!|!|\?))?\s*(?:\{[^{}]*\})?\s*$",
                    re.IGNORECASE,
                )
                for raw_br_line in br_lines:
                    stripped_br = raw_br_line.strip()
                    if not stripped_br:
                        continue
                    if single_line_br_pat.match(stripped_br):
                        br_items.append(_split_inline_annotation(stripped_br))
                    else:
                        toks = re.findall(
                            r"\d+(?:[\.\s]\s*|\s+)(?:Resign|Xin\s*thua|Xin\s*hàng|Xin\s*hang|#|"
                            r"(?:\[[VTSKXLBP]\]|[VTSKXLBP])\*?(?:[a-i][1-9]|=)[>^<˅˄vV]?(?:\.[a-i][1-9])?(?:\([a-i][1-9]\))?)",
                            stripped_br,
                            re.IGNORECASE,
                        )
                        for t in toks:
                            br_items.append((t.strip(), "", None, ""))

                for b_str, b_glyph, b_eval, b_cmt in br_items:
                    if not b_str:
                        continue
                    m_b = _MOVE_PATTERN.match(b_str)
                    if not m_b:
                        continue
                    (
                        m_no_str,
                        r_tag,
                        t_open,
                        p_c,
                        drp,
                        d_sq,
                        d_sym,
                        dt_s,
                        prn_s,
                    ) = m_b.groups()
                    if r_tag:
                        game.resign()
                        break
                    d_pos = sq_to_pos(d_sq) if d_sq != "=" else last_dst_pos
                    if not d_pos:
                        continue
                    s_pos = sq_to_pos(prn_s) if prn_s else (sq_to_pos(dt_s) if dt_s else None)
                    t_facing = DIR_MAP.get(d_sym) if d_sym else initial_facing(game.current)

                    m_moves = _filter_record_move_candidates(
                        game,
                        rules.generate_moves(game.board, game.current),
                        is_drop=bool(drp),
                        is_team=bool(t_open),
                        pcode=p_c,
                        dst_pos=d_pos,
                        src_pos=s_pos,
                        has_dir_sym=bool(d_sym),
                        target_facing=t_facing,
                    )
                    ch = resolve_record_move_candidates(m_moves, src_pos=s_pos, dst_pos=d_pos)
                    if ch:
                        b_raw = re.sub(r"^\d+(?:[\.\s]\s*|\s+)", "", b_str).strip()
                        b_clean = strip_source_square(b_raw)
                        if _commit_loaded_move(game, ch, b_clean):
                            _apply_node_annotation(game.current_node, b_glyph, b_eval, b_cmt)

            # Return view to mainline end
            game.go_to_node(mainline_end)

        return metadata

    @staticmethod
    def load_lpgf(content: str, game: Game, *, truncate_on_illegal: bool = False) -> Dict[str, Any]:
        """Parse LPGF (v1.1 or v2.0), including optional custom-root ASCII diagram and variations."""
        mainline_text, branches = _extract_branch_blocks(content)
        numbered_moves: List[str] = []
        for raw_line in mainline_text.splitlines():
            line = raw_line.strip()
            # ASCII digits only: the board diagram header uses full-width digits
            # (９ ８ ７ ...) and the ply line "8 ..." must not be read as moves.
            if re.match(r"^[0-9]+\s*\.\.\.\s*$", line):
                continue
            if re.match(r"^[0-9]+[\.\s]", line):
                numbered_moves.append(line)

        try:
            meta = LPGFNotation._apply_numbered_moves(
                content,
                game,
                numbered_moves,
                allow_legacy_turnabout=LPGFNotation._has_legacy_compat_marker(content),
                base_position=LPGFNotation._extract_base_position(content),
                allow_hash_mate=True,
                branches=branches,
                truncate_on_illegal=truncate_on_illegal,
            )
        except IllegalRecordMoveError as exc:
            if exc.game is not None:
                exc.game.base_ply = LPGFNotation._base_ply(content)
            raise
        game.base_ply = LPGFNotation._base_ply(content)
        return meta

    @staticmethod
    def _legacy_txt_moves(content: str) -> List[str]:
        first = re.search(r"(?<!\S)1\.", content)
        if not first:
            first = re.search(r"(?<!\d)1\.", content)
        if not first:
            raise ValueError("TXT record does not contain move 1.")

        pos = first.start()
        move_no = 1
        moves: List[str] = []
        n = len(content)

        while pos < n:
            while pos < n and content[pos].isspace():
                pos += 1
            if pos >= n:
                break

            marker = f"{move_no}."
            if not content.startswith(marker, pos):
                next_pos = content.find(marker, pos)
                if next_pos < 0:
                    break
                if content[pos:next_pos].strip():
                    raise ValueError(
                        f"Unexpected text before move {move_no}: {content[pos:next_pos]!r}"
                    )
                pos = next_pos

            pos += len(marker)
            while pos < n and content[pos].isspace():
                pos += 1

            body_match = _TXT_MOVE_BODY_PATTERN.match(content, pos)
            if not body_match:
                preview = content[pos:pos + 40].replace("\n", " ").strip()
                first_word = preview.split()[0] if preview else "unknown"
                moves.append(f"{move_no}.{first_word}")
                break

            body = body_match.group(0)
            moves.append(f"{move_no}.{body}")
            pos = body_match.end()
            move_no += 1

        return moves

    @staticmethod
    def load_txt(content: str, game: Game, *, truncate_on_illegal: bool = False) -> Dict[str, Any]:
        """Parse historical compact TXT records and modern TXT with ASCII diagram and variations."""
        mainline_text, branches = _extract_branch_blocks(content)
        moves = LPGFNotation._legacy_txt_moves(mainline_text)
        return LPGFNotation._apply_numbered_moves(
            content,
            game,
            moves,
            allow_legacy_turnabout=True,
            base_position=LPGFNotation._extract_base_position(content),
            legacy_txt_semantics=True,
            allow_hash_mate=True,
            branches=branches,
            truncate_on_illegal=truncate_on_illegal,
        )

    @staticmethod
    def detect_format(content: str, filename: str = "") -> str:
        normalized = content.lstrip("\ufeff \t\r\n")
        if normalized.lower().startswith("#lpgf"):
            return "lpgf"
        if any(line.strip().startswith(POSITION_PREFIX) for line in content.splitlines()):
            return "lpgf"

        if re.search(r"(?im)^\s*Kỳ\s+Phổ\s+Game\s+Đấu\s*$", content):
            return "txt"
        if any(len(re.findall(r"(?<!\d)\d+\.", line)) > 1 for line in content.splitlines()):
            return "txt"

        ext = os.path.splitext(filename)[1].lower()
        if ext in (".lpgf", ".lpf2"):
            return "lpgf"
        if ext == ".txt":
            return "txt"

        if any(re.match(r"^\s*\d+[\.\s]", line) for line in content.splitlines()):
            return "lpgf"
        raise ValueError("Unable to detect record format from file content")

    @staticmethod
    def load_record(content: str, game: Game, filename: str = "", *, truncate_on_illegal: bool = False) -> Dict[str, Any]:
        fmt = LPGFNotation.detect_format(content, filename)
        if fmt == "txt":
            return LPGFNotation.load_txt(content, game, truncate_on_illegal=truncate_on_illegal)
        return LPGFNotation.load_lpgf(content, game, truncate_on_illegal=truncate_on_illegal)
