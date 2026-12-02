# YaneuraOu: search và những gì nuôi search (nghiên cứu cho Kijin)

Nguồn đọc (chỉ đọc): `Docs/all reference sources/Shogi engine/YaneuraOu-master/source/`.
Viết tắt đường dẫn trong báo cáo:

| Viết tắt | File |
|---|---|
| **YS** | `engine/yaneuraou-engine/yaneuraou-search.cpp` (6273 dòng, đã đọc hết) |
| **YH** | `engine/yaneuraou-engine/yaneuraou-search.h` |
| **MP** | `movepick.cpp` / `movepick.h` |
| **HI** | `history.h` |
| **TT** | `tt.cpp` / `tt.h` |
| **TM** | `timeman.cpp` / `timeman.h` |
| **TH** | `thread.cpp` |
| **SH** | `search.h` (Stack, RootMove) |
| **PO** | `position.cpp` / `position.h` |
| **MG** | `movegen.cpp` |
| **M1** | `mate/mate1ply_without_effect.cpp` |

Bản YaneuraOu này gần như là Stockfish 17/18 port sang shogi (code `#if STOCKFISH` được giữ song song). Vì vậy hầu hết hằng số là của SF, đã được SPSA lại cho shogi ở một số chỗ. Đơn vị điểm: `PawnValue = 90` (`evaluate.h:108`), Lance 315, Knight 405, Silver 495, Gold 540, Bishop 855, Rook 990. Nếu thang điểm Kijin khác (ví dụ B = 100) thì nhân mọi margin với `PawnKijin / 90`.

Các con số Elo dưới đây là **ước lượng** của tôi, dựa trên lịch sử commit SF/YaneuraOu và độ "đặc thù" của CLP. Chưa con số nào được đo trên Kijin. Ưu tiên: **A** = làm ngay, lợi lớn hoặc rẻ; **B** = nên làm sau A; **C** = nhỏ hoặc rủi ro, để sau.

---

## 0. Bức tranh tổng thể: thứ tự các bước trong `search()` (YS:2499–4637)

1. `depth <= 0` → qsearch; `depth = min(depth, MAX_PLY-1)`.
2. Step 1: khởi tạo node: `inCheck`, `priorCapture`, `followPV`, `check_time()` (chỉ main thread).
3. Step 2: phát hiện lặp / dừng / quá số nước tối đa (không làm ở root).
4. Step 3: mate distance pruning.
5. Khởi tạo stack: `priorReduction`, `(ss+2)->cutoffCnt=0`, `(ss+1)->priorNMPFailHigh=0`, `correctionValue`.
6. Step 4: TT probe (root: ttMove = `rootMoves[pvIdx].pv[0]`).
7. Thắng bằng tuyên bố (nyugyoku) → **mate1ply** (chỉ khi không ttHit).
8. Step 5: static eval + correction history (+ ghi TT với BOUND_NONE).
9. `improving`, `opponentWorsening`, **hindsight depth adjustment**.
10. Step 6: TT cutoff (kèm kiểm tra GHI ở depth ≥ 7, và penalize entry).
11. Nếu đang bị chiếu → nhảy thẳng vào vòng lặp nước đi.
12. Cập nhật history từ evalDiff của nước trước.
13. Step 8 razoring → Step 9 RFP → Step 10 NMP (có verification) → Step 11 IIR → Step 12 ProbCut → Step 13 small ProbCut.
14. Step 14 vòng lặp nước đi: reduction gốc → Step 15 pruning nông (LMP, futility, SEE, history) → Step 16 singular/double/triple/negative extension + multi-cut → Step 17 do_move → Step 18 LMR (+ doDeeper/doShallower) → Step 19 full-depth với null window → Step 20 PV search.
15. Step 22 cập nhật best: mẹo `inc`, giảm depth sau khi alpha được nâng, `cutoffCnt`.
16. Step 23: chiếu bí/hết nước (= thua trong shogi), update_all_stats, bonus cho nước trước gây fail low, lan truyền ttPv.
17. Step 24: ghi TT, cập nhật correction history.

---

## 1. Bảng LMR và hàm `reduction()`

**Ở đâu:** YS:396–401 (bảng), YS:5394–5397 (hàm), YS:700–703 (`lmr_divisor`).

**Làm gì:**
- `reductions[i] = int(2872/128.0 * ln(i))` (≈ 22.44·ln i). Bảng có `MAX_MOVES` phần tử, dùng chung cho mọi Worker và được dựng lại khi resize thread (để SPSA có tác dụng).
- `reduction(improving, d, mn)`: đặt `R = reductions[d] * reductions[mn]`, trả về `R + (!improving) * R * 197/512 + 948`. Kết quả tính theo đơn vị **1/1024 ply**.
- `lmr_divisor(depth) = 3000 + 7*(min(depth,16) - 8)^2`: số chia khi cộng history vào `lmrDepth` trong pruning. Số chia nhỏ nhất (3000) ở depth 8, lớn hơn ở hai đầu.

**Vì sao:** reduction kiểu log-log với độ phân giải 1/1024 cho phép cộng hàng chục điều chỉnh nhỏ mà không bị làm tròn mất.

**Áp dụng CLP:** Kijin đã có log-LMR. Cần chuyển sang **đơn vị 1/1024** để nhận được toàn bộ các điều chỉnh ở §17. Bảng phải đủ lớn cho số nước tối đa của CLP (≥ 2048, có thể 4096). Với 1000–2000 nước: `reductions[1500] ≈ 164`, `reductions[10] ≈ 52`, tích ≈ 8.5k, tức khoảng 8 ply. Hợp lý, nhưng hãy xem §17 về hạng tử `moveCount*65`.

**Elo/chi phí:** chuyển sang đơn vị 1024 thì gần như không tốn gì; đây là điều kiện để làm §17. **A**.

---

## 2. Stack, sentinel, những thứ reset mỗi lần "go"

**Ở đâu:** YS:1551–1567, SH:119–168, YS:1633–1639, YS:2406–2443.

- `Stack stack[MAX_PLY+10]; ss = stack+7`. Các phần tử `ss-1..ss-7` có `continuationHistory = &contHist[0][0][NO_PIECE][0]` (sentinel), `continuationCorrectionHistory = &contCorr[NO_PIECE][0]`, `staticEval = VALUE_NONE`. `ply` được điền sẵn cho mọi phần tử.
- Trường của Stack: `pv, continuationHistory, continuationCorrectionHistory, ply, currentMove, excludedMove, staticEval, statScore, moveCount, inCheck, ttPv, ttHit, followPV, cutoffCnt, reduction, priorNMPFailHigh`.
- Mỗi lần "go": `lowPlyHistory.fill(102)` (comment: reset mỗi go mạnh hơn reset mỗi ván); `mainHistory[c][i] = mainHistory*729/1024` (giảm còn 71%, không xóa).
- `clear()` mỗi ván: `mainHistory=-5`, `captureHistory=-742`, `correctionHistory=-5`, `pawnHistory=-1338`, `continuationHistory=-586`, `contCorrHist=5`, `ttMoveHistory=0`. Lý do khởi tạo âm: phần lớn entry rồi cũng âm, nên lệch sẵn về hướng đúng.

**CLP:** Kijin có butterfly history, chưa có các bảng còn lại. Cần sentinel ss-7 để update cont history 6 nước không phải kiểm tra null. **A** (là hạ tầng cho §10–§12).

---

## 3. Lặp, hòa, chiếu liên tục: shogi làm thế nào, CLP cần gì

### 3.1 Tính repetition ngay trong `do_move` (PO:2148–2249)
- Đi lùi `i = 4, 6, …` tới `end = min(max_repetition_ply=16, pliesFromNull, số state đang giữ)`. Bước đầu so `board_key` (chỉ bàn cờ), rồi so `hand`.
- Board giống và hand giống: `repetition_times = prev.repetition_times + 1`; `st->repetition = (times >= 3) ? -i : i`. Loại lặp: `REPETITION_LOSE` nếu `i <= continuousCheck[stm]` (bên đang đi đã chiếu liên tục), `REPETITION_WIN` nếu đối phương chiếu liên tục, còn lại `DRAW`. Nếu lần lặp trước có loại khác lần này thì quy về DRAW (đúng luật: chuỗi phải chiếu liên tục từ lần 1 tới lần 4).
- Board giống, hand khác: **thế ưu/thế kém** (`hand_is_equal_or_superior`) → `REPETITION_SUPERIOR` / `INFERIOR`, với giá trị `±VALUE_SUPERIOR` (= `VALUE_TB_WIN_IN_MAX_PLY - 1`, lớn hơn mọi eval nhưng nhỏ hơn mate) (types.cpp:123–131).
- `continuousCheck[Us] += 2` khi nước đi chiếu, `= 0` khi không chiếu (PO:1924–1933, 2103–2111).
- Comment PO:2164: đi lùi tới tận nước đầu ván làm **yếu khoảng R40**, nên giới hạn 16 ply.

### 3.2 Dùng trong search (PO:2868–2889, YS:2735–2756, YS:4805–4845)
- `is_repetition(ply)` trả về loại lặp nếu `st->repetition && st->repetition < ply`. Nghĩa là lần xuất hiện trước nằm **sau root**, hoặc đây là lần thứ 4 (giá trị âm nên điều kiện luôn đúng). Lặp với vị trí trước root thì không bị coi là hòa ngay. Đây là bản shogi của luật SF "2-fold sau root hoặc 3-fold".
- DRAW trả về `draw_value + value_draw(nodes)`, với `value_draw = VALUE_DRAW - 1 + (nodes & 2)`, tức jitter ±1 để tránh "3-fold blindness". Các loại khác trả về `value_from_tt(draw_value, ply)` (quy về mate tính từ root).
- `DrawValueBlack/White = -2` (tính theo PawnValue/100); bảng đối xứng: `me = +dv`, `~me = -dv` (YS:1059–1067).
- Không có `upcoming_repetition` (cuckoo) trong shogi: comment YS:2532 nói "thiên nhật thủ ít xảy ra, không mạnh lên".
- Vượt `MaxMovesToDraw`: `is_mated() ? mated_in(ply) : draw`. Nước cuối cùng được phép vẫn có thể chiếu bí (YS:2754–2756).
- Thế ưu/kém **không** xét vượt qua root (comment YS:2722–2725).

### 3.3 Áp dụng cho CLP (luật khác hẳn)
- CLP: **người tạo ra lần xuất hiện thứ 3 sẽ thua**. Chỉ hòa khi *mọi* nước hợp lệ đều tạo lặp. Không có luật chiếu liên tục nên bỏ `continuousCheck`.
- Đề xuất:
  1. Trong `do_move`, đếm số lần xuất hiện (giống `repetition_times`) trên toàn bộ lịch sử ván + cây, giới hạn theo `pliesFromNull` và một cửa sổ (YaneuraOu dùng 16; CLP có thể cần 24–32 vì các vòng xoay hướng tại chỗ có thể dài hơn; đo bằng bench).
  2. Ở đầu node con: nếu count == 3 thì bên **vừa đi** thua, nên trả về `mate_in(ss->ply)` cho bên đang đi (không cần đi tiếp). Coi như "nước đi bất hợp lệ thành thua", giống luật chiếu liên tục.
  3. Trường hợp "mọi nước đều lặp": trong vòng lặp nước đi, đếm số nước trả về "thua do lặp". Sau vòng lặp, nếu `moveCount > 0` và mọi nước đều là lặp-thua thì `bestValue = 0` (hòa). Lưu ý: nếu LMP/futility đã bỏ qua một số nước thì không kết luận được. Chỉ áp dụng khi không skip nước nào, hoặc chấp nhận sai số hiếm.
  4. Lặp 2 lần (lần thứ 2) trong cây: không có hòa, nhưng đây là "áp lực vòng". Khởi đầu đơn giản: trả về `0 + jitter` (như YaneuraOu) khi lần trước nằm sau root, rồi SPRT so với "không cắt". Lý do: vòng tiếp theo sẽ có một bên phải phá vòng hoặc thua. Search sâu hơn sẽ tìm ra ai phải phá; trả về 0 giúp cây không nổ.
  5. **Thế ưu/kém áp dụng hoàn toàn cho CLP**: cùng bàn cờ (kể cả chồng quân và hướng), cùng bên đi, tay bên mình ⊇ tay cũ. Vật chất được bảo toàn (quân bị bắt vào tay), và thả quân không giới hạn nên có thêm quân trong tay luôn ≥ tốt (tập nước đi rộng hơn). Trả về `±VALUE_SUPERIOR`. Rẻ và cắt các vòng "đổi quân rồi quay lại". **B**.
  6. Repetition và TT gây vấn đề graph-history-interaction; xem §8.3 (kiểm tra TT cutoff ở depth ≥ 7). Với luật lặp-thua, GHI còn nặng hơn hòa, nên càng nên làm.
- **Elo:** luật lặp đúng là tính đúng đắn, nếu sai có thể mất hàng trăm Elo trong các ván có vòng lặp. **A**. Thế ưu/kém: +5–15. **B**.

---

## 4. Mate distance pruning, giá trị mate trong TT

- YS:2781–2784: `alpha = max(mated_in(ply), alpha); beta = min(mate_in(ply+1), beta); if alpha>=beta return alpha`. Không làm ở root.
- `value_to_tt`: win → `v + ply`, loss → `v - ply` (YS:5454). `value_from_tt` làm ngược lại, trả về VALUE_NONE nếu không hợp lệ (YS:5473–5523). Shogi bỏ phần hạ cấp theo rule50.
- Các entry mate lưu với `depth = min(MAX_PLY-1, depth+6)`. Comment YS:3051–3064: không dùng MAX_PLY vì entry đó sẽ không bao giờ bị thay; +6 là mức tốt nhất đo được. Áp dụng cho mate1ply, thắng tuyên bố, và node không có nước nào (`moveCount==0` → depth+6, YS:4613).

**CLP:** chuẩn. Nếu Kijin lưu mate với depth lớn thì đổi sang depth+6. **A** (rẻ).

---

## 5. Mate 1 nước trong search và qsearch

**Ở đâu:** YS:3017–3070 (search), YS:5005–5042 (qsearch), M1:724–… (cài đặt).

- Search: điều kiện `!rootNode && !ttHit && !excludedMove && !inCheck` → `Mate::mate_1ply(pos)`. Tìm thấy thì `bestValue = mate_in(ply+1)`, ghi TT `BOUND_EXACT`, depth+6, rồi return. **Chỉ chạy khi TT miss**: TT hit nghĩa là node đã được kiểm tra rồi (mọi node đều ghi TT ở Step 5, comment YS:3144–3145 "ghi TT là bằng chứng đã chạy mate1ply").
- Không chạy ở root (MultiPV, đổi rootMoves).
- Qsearch: cũng khi `!inCheck && !ttHit`, trước `evaluate()`. Đo được: b1000 55.38% (**R+37**), b6000 55.07% (**R+35**) (YS:5017–5019). Có ghi TT (SPSA 2025 cho thấy ghi tốt hơn).
- Ghi chú từ đo đạc (YS:3041–3048): coi mate1ply như ttMove beta-cut (cập nhật history) thì hơi mạnh hơn ở TC ngắn, không thấy ở TC dài, nên bỏ.
- Cài đặt M1: thử theo thứ tự thả quân trước (R ngắn, L, B, G, S với các bộ lọc tránh trùng, ví dụ đã thử R thì G bỏ ô trước mặt, đã có G và B thì bỏ hẳn S, rồi N). Sau đó thử nước đi theo loại quân. Mỗi ứng viên qua 3 bước: (1) ô thả có quân mình yểm không ("toに自駒が利いてないと意味ない"), (2) `can_king_escape` với bitboard tấn công mới, (3) `can_piece_capture` có tính pin.

**Áp dụng CLP:**
- Luật CLP: không có nifu, không có cấm chiếu bí bằng thả tốt, thả được ở mọi ô trống **hoặc ô có quân mình** (lên chồng), 4 hướng. Lượng thả rất lớn, nhưng các ô chiếu bí bằng thả chỉ là vài ô quanh vua × loại quân × hướng. Mate1ply rất có giá trị vì search đầy những nước thả chiếu.
- Cách làm thực dụng (không cần viết tay 2000 dòng như M1): sinh các nước chiếu vào ô kề vua (thả có quân yểm + nước đi của quân có thể chiếu), với mỗi nước làm `do_move` rồi gọi `has_any_legal_evasion()` sớm dừng. Thứ tự lọc: (a) ô kề vua có quân mình tấn công không (một nước thả không được yểm thì vua ăn được, trừ khi chồng quân làm thay đổi điều này); (b) vua có ô thoát không; (c) có quân nào bắt hoặc chặn được không.
- Thận trọng với K (nhảy qua quân) và X (một tia theo hướng): ở CLP chặn được tia của X, không chặn được K.
- CLP còn "hết nước = thua". Có thể mở rộng: nước đi làm đối phương hết nước dù không chiếu (hiếm; bỏ qua lúc đầu).
- **Elo:** shogi đo được +35. CLP với nhiều thả hơn: +20–50. Chi phí phụ thuộc cài đặt; phải rẻ (chỉ chạy khi TT miss). **A**.

---

## 6. Static eval, correction history, improving/opponentWorsening

### 6.1 Static eval (YS:3080–3146)
- Bị chiếu: `ss->staticEval = eval = (ss-2)->staticEval`. **Không** đặt VALUE_NONE (SF cũ làm vậy). Nhờ đó `improving` ở các nút con vẫn có ý nghĩa.
- excludedMove (đang trong singular search): dùng lại `ss->staticEval`, không ghi TT.
- TT hit: `unadjusted = tt.eval` (evaluate lại nếu không hợp lệ), `eval = corrected`. Sau đó nếu `ttValue` có bound đúng hướng (`ttValue > eval ? LOWER : UPPER`) thì `eval = ttValue`. `ss->staticEval` vẫn giữ eval đã correct; chỉ `eval` dùng cho pruning lấy ttValue.
- TT miss: evaluate, correct, rồi **ghi TT ngay** `(VALUE_NONE, BOUND_NONE, DEPTH_UNSEARCHED, Move::none, unadjustedEval)`. Thứ được lưu là eval **chưa correct**.

### 6.2 Correction history (YS:765–814, HI:240–297)
- Các bảng (dùng chung giữa các thread, atomic relaxed, mỗi thread 2×65536 entry): pawn (theo `pawn_key`), minor (theo `minor_piece_key`), nonPawn[WHITE], nonPawn[BLACK] (theo `non_pawn_key(c)`), cộng `continuationCorrectionHistory[piece][to][piece][to]` (riêng thread). Giới hạn `D = 1024`.
- `correction_value = 13806*pcv + 9512*micv + 11615*(wnpcv + bnpcv) + cntcv`, với `cntcv = 7885*(cc[ss-2] + cc[ss-4]) + 6307*cc[ss-6]` nếu nước trước hợp lệ, ngược lại hằng số 80695.
- `corrected = clamp(v + cv/131072, ±(TB_WIN_IN_MAX_PLY-1))`.
- Update `update_correction_history(bonus)`: pawn `+bonus`, minor `bonus*150/128`, mỗi nonPawn `bonus*186/128`, cont `ss-2: 130/128, ss-4: 70/128, ss-6: 35/128` (index theo `[piece_on(to)][to]` của nước trước).
- Khi nào update:
  - Cuối node (YS:4622–4630): `!inCheck && !(bestMove && capture(bestMove)) && (bestValue > staticEval) == bool(bestMove)`. Bonus = `clamp((bestValue - staticEval) * depth * (bestMove ? 12 : 18) / 128, ±256)`, nhân `1061/1024`. Điều kiện `== bool(bestMove)` nghĩa là chỉ update khi hướng sai số khớp với bound (fail-high thì bestValue > eval; fail-low không có bestMove thì bestValue < eval).
  - Multi-cut (YS:4007–4013): `!inCheck && value > staticEval` → bonus `clamp((value - staticEval)*664/1024, ±256)`.
- Correction còn được dùng ở chỗ khác: RFP margin `+|cv|/198435`; LMR `r -= |cv|/26310`; singular margins `-|cv|/198368`. |cv| lớn nghĩa là eval không đáng tin, nên ít prune/reduce hơn.
- Các key bộ phận được duy trì incremental trong `do_move` (PO:145–177). Minor key do `is_minor_piece`; với shogi là L, N, S, G và quân phong, không gồm vua.

### 6.3 improving / opponentWorsening (YS:3176, 3186, 3544)
- `improving = staticEval > (ss-2)->staticEval`; `opponentWorsening = staticEval > -(ss-1)->staticEval`.
- Sau NMP: `improving |= staticEval >= beta`.

### 6.4 Hindsight depth adjustment (YS:3193–3196)
- `if (priorReduction >= 3 && !opponentWorsening) depth++;` (nước trước bị reduce mạnh nhưng thế cờ không xấu đi với đối phương, nên bù 1 ply).
- `if (priorReduction >= 2 && depth >= 2 && staticEval + (ss-1)->staticEval > 166) depth--;` (tổng eval hai bên dương nghĩa là thế cờ yên, nên giảm thêm).
- `priorReduction = (ss-1)->reduction` (đơn vị ply, đặt trong LMR `ss->reduction = newDepth - d`).

**Áp dụng CLP:**
- Eval của Kijin là hand-crafted: sai số hệ thống lớn, nên **correction history có lẽ đáng giá nhất** trong danh sách này.
- Key gợi ý cho CLP:
  1. **B-key**: vị trí + hướng của tất cả B (tốt) cả hai bên. Có thể gồm cả chồng có B ở top.
  2. **minor key**: T, S, K, X (các quân xoay được, quân nhỏ) kèm hướng.
  3. **nonPawn[c]**: mọi quân không phải B của bên c, kể cả V/L/P và chồng.
  4. Thêm gợi ý: **hand key** (tay hai bên). Ở CLP tay quan trọng hơn shogi vì thả 4 hướng, ô nào cũng được. YaneuraOu không có vì "hand là cộng dồn" (PO:148–151), nhưng CLP có thể dùng Zobrist hand riêng.
  5. **king-zone key**: các quân trong 5×5 quanh mỗi vua. Tùy chọn, thử sau.
- Với chồng quân: Zobrist theo `(piece, facing, square, heightIndex)` đã có trong key chính; key bộ phận chỉ cần quân top + chiều cao bucket để đỡ tốn.
- **Elo:** SF ghi +20–40 cho pawn corrhist và tổng hơn 50 khi đủ bộ. Với eval tay của Kijin có thể còn lớn hơn: ước tính **+30–80**. Chi phí: 4–6 lần truy cập bảng mỗi node (prefetch trong do_move như PO:2131–2141). Priority **A**. improving/opponentWorsening/hindsight: **A**, rẻ, +5–15.

---

## 7. Cập nhật history từ evalDiff của nước trước (YS:3376–3394)

- Điều kiện: nước trước hợp lệ (không null), nước trước không bị chiếu, không bắt quân (`!priorCapture`).
- `evalDiff = clamp(-((ss-1)->staticEval + ss->staticEval), -189, 194) + 60`. `mainHistory[~us][prevMove] << evalDiff*11`.
- Nếu `!ttHit` và quân trước không phải tốt, không phong: `pawnHistory[piece][prevSq] << evalDiff*13`.
- Ý nghĩa: nước quiet của đối phương làm eval của họ tăng (tổng âm, evalDiff dương) là nước tốt cho họ, nên tăng history của nó. Đây là học **không cần search**, chỉ từ eval.

**CLP:** áp dụng y nguyên, kể cả cho nước thả và nước xoay. Rẻ. +5–10. **A**.

---

## 8. Transposition table

### 8.1 Cấu trúc (TT:37–168, 178–237)
- Entry 8 byte: `depth8 | genBound8 (gen 5 bit, bound 2 bit, pv 1 bit) | move16 | value16 | eval16`.
- Cluster 32 byte = khóa 64 bit chứa 3 key 21 bit + 3 entry. Index cluster: `mul_hi64(key, clusterCount)`, sau đó **bit0 của index = bit0 của key = bên đi** (TT:571–574). Nhờ vậy một entry của bên A không bao giờ trả cho bên B, nên ít phải kiểm tra pseudo-legal hơn.
- Tìm entry bằng bit trick (TT:463–476): `matches = (keyXors - KeyLsb) & ~keyXors & KeyMsb`.
- move16 → Move 32 bit qua `pos.to_move()` để kiểm tra quân ở from có phải của bên đi không (PO:1662–1702). Nếu không, entry bị bỏ qua và thử entry trùng key tiếp theo (TT:484–517).
- Thay thế khi probe miss: chọn entry có `depth8 - 8 * relative_age` nhỏ nhất (TT:524–534).
- Điều kiện ghi đè (TT:205–206): `b == EXACT || keyDiff || d - DEPTH_NONE + 2*pv > depth8 - 4 || relative_age != 0`.
- Giữ ttMove cũ nếu nước mới là none và key trùng (TT:195–199).
- **Secondary aging** (TT:227–235): nếu không ghi đè, entry cũ có depth ≥ 5, không EXACT, và giá trị là decisive (mate) thì `depth8 -= 1`. Comment: "quan trọng cho tìm mate cơ bản".
- `penalize(n)`: `depth8 -= n` (dùng ở §8.3 case B).
- `new_search()`: `generation8 = (gen+1) & 31`, gọi **trước khi** khởi động helper thread (YS:1031–1035).
- `hashfull(maxAge)`: đếm 1000 cluster đầu.
- `DEPTH_UNSEARCHED = -2`, `DEPTH_NONE = -3`, `DEPTH_QS = 0`. depth8 lưu có offset `-DEPTH_NONE` nên `depth8 == 0` nghĩa là trống.

### 8.2 Prefetch (PO:1901–1907, 2029–2035)
- Prefetch cluster TT **ngay khi key mới xác định trong do_move**: nước thả xác định key sớm nhất (trước put_piece); nước đi xác định sau khi xử lý bắt quân. Cũng prefetch các entry pawn/corr history (PO:2131–2141) và contCorrHist (YS:2336–2344).

### 8.3 TT cutoff trong search (YS:3203–3296)
- Điều kiện vào: `!PvNode && !excludedMove && valid(ttValue) && ttDepth > depth - (ttValue <= beta)`. Fail-low thì cho phép depth bằng.
- Case A (cắt được): bound đúng hướng và `(cutNode == (ttValue >= beta) || depth > 4)`. Ở depth ≤ 4, chỉ cắt khi loại node khớp với hướng.
  - Nếu ttMove tồn tại, `ttValue >= beta`: quiet thì `update_quiet_histories(ttMove, 131*depth)`. Nếu nước trước là quiet và sớm (`(ss-1)->moveCount < 5`, `!priorCapture`) thì `cont(ss-1) << -2210`.
  - **Kiểm tra GHI** (bật trong YaneuraOu, SF chỉ khi rule50 < 96): `depth >= 7 && ttMove pseudo-legal && legal && !decisive(ttValue)`. Làm `do_move(ttMove)`, probe con, `undo`. Nếu giá trị con không hợp lệ hoặc `(ttValue >= beta) == (-childValue >= beta)` thì return ttValue. Nếu không thì **không cắt** và search bình thường. Comment: trước đây yếu khoảng R10; bây giờ bật với ngưỡng depth đã SPSA.
- Case B (`depth > 5`, bound sai hướng): `ttWriter.penalize(1)`. Entry vô dụng nên giảm ưu tiên.
- TT cutoff thử **cả khi bị chiếu** (goto moves_loop đặt sau đó).

### 8.4 TT trong qsearch
- Cắt: `!PvNode && ttDepth >= DEPTH_QS && valid && bound đúng hướng` (YS:4889–4898).
- Ghi: `BOUND_LOWER/UPPER` (không bao giờ EXACT), `DEPTH_QS`. Stand-pat ghi `LOWER, DEPTH_UNSEARCHED` khi không ttHit (YS:5072–5074).

**Áp dụng CLP:**
- Kijin đã có TT. Đáng chép: (1) cluster 3×8 byte với key 21 bit (hoặc 16 bit ×4 nếu muốn); (2) **bit bên đi trong index**; (3) công thức thay thế `depth - 8*age`; (4) điều kiện ghi `+2*pv > depth-4`; (5) giữ ttMove cũ; (6) secondary aging cho entry mate; (7) penalize; (8) prefetch trong do_move; (9) ghi eval ngay ở Step 5; (10) cutoff theo `cutNode == (ttValue>=beta) || depth>4`.
- Move16 của CLP: from (81 ô + 8 loại quân thả), to (81), facing (4), cờ "di chuyển cả chồng", và có thể "xoay sau khi đi". 16 bit có thể không đủ: 89×81×4×2×3 ≈ 173k > 65536. Hoặc dùng move 32 bit trong entry (entry 10–12 byte, cluster 3×10 + 2 = 32 byte vẫn được). Phải có `pseudo_legal()` đầy đủ cho TT move (kiểm tra quân top, hướng, tay có quân, chiều cao chồng ≤ 38…).
- Kiểm tra GHI: CLP có luật lặp-thua nên GHI nặng hơn shogi, nên bật. Chi phí: 1 do/undo + 1 probe ở node depth ≥ 7 (rất ít node).
- **Elo:** tổng các cải tiến TT +10–30. **A** cho (2)(3)(4)(8)(10); **B** cho GHI check, secondary aging, penalize.

---

## 9. Pruning trước vòng lặp nước đi

### 9.1 Razoring (YS:3405–3406)
- `if (allNode && eval < alpha - 342*depth && !seekMate) return qsearch<NonPV>(alpha, beta)`. Không giới hạn depth, chỉ ở **all-node** (không PV, không cut).

### 9.2 Reverse futility / child futility (YS:3427–3448)
- Điều kiện: `!ss->ttPv && depth < (seekMate ? 6 : 19) && eval >= beta && (!ttMove || ttCapture) && !is_loss(beta) && !is_win(eval)`. Comment: "điều kiện depth quan trọng cho tìm mate, KHÔNG tune".
- `futilityMult = min(45 + 4*depth, 85) - 20*!ttHit`.
- `margin = futilityMult*depth - (2789*improving + 335*opponentWorsening)*futilityMult/1024 + |cv|/198435`.
- Return `(661*beta + 363*eval)/1024`: trộn về beta, **không** trả về eval thô.
- `(!ttMove || ttCapture)`: nếu có ttMove quiet thì không RFP.

### 9.3 Null move (YS:3456–3540)
- Điều kiện: `cutNode && staticEval + 50*priorNMPFailHigh >= beta - 13*depth - 47*improving + 365 && !excludedMove && ply >= nmpMinPly && beta >= -2000`. Không có điều kiện "non_pawn_material" vì shogi không có zugzwang kiểu chess.
  - Lưu ý hạng tử `+365`: ở depth nông cần `staticEval ≥ beta + 365 - 13d`. NMP thực tế chỉ hay chạy ở depth lớn.
  - `priorNMPFailHigh`: đếm số lần NMP fail-high giữa các node anh em (reset ở `(ss+1)` khi vào node cha). Mỗi lần thành công `++`, các anh em sau dễ thử NMP hơn (+50 mỗi lần).
- `R = 7 + depth/3 + clamp((staticEval - beta)/256, 0, ply/2) - (threadIdx & 1)`. Thread lẻ reduce ít hơn 1 để đa dạng hóa Lazy SMP. `seekMate` thì `R -= R/2`.
- `nullValue >= beta && !is_win(nullValue)`: nếu `nmpMinPly || depth < 16` thì return nullValue.
- Ngược lại là verification: `nmpMinPly = ply + 3*(depth-R)/4`, `v = search<NonPV>(ss, beta-1, beta, depth-R, false)`, `nmpMinPly = 0`, `v >= beta` thì return nullValue.
- Null move dùng sentinel `contHist[0][0][NO_PIECE][0]`.

### 9.4 IIR (YS:3557–3558)
- `if (!ss->followPV && !allNode && depth >= 6 && !ttMove) depth--;`. Chỉ ở PV/cut-node, và **không** trên PV của lần lặp trước (followPV).

### 9.5 ProbCut (YS:3573–3636)
- `probCutBeta = beta + 241 - 64*improving`.
- Điều kiện: `depth >= 3 && !decisive(beta) && !(valid(ttValue) && ttValue < probCutBeta)`.
- MovePicker ProbCut: chỉ capture với `see_ge(move, probCutBeta - staticEval)`. TT move phải là capture hợp lệ (SEE không áp dụng cho TT move).
- `probCutDepth = depth - (improving ? 5 : 3)`.
- Mỗi nước: qsearch null-window trước; nếu `>= probCutBeta && probCutDepth > 0` thì search<NonPV>(probCutDepth, !cutNode).
- Thành công: ghi TT `BOUND_LOWER, depth probCutDepth+1, move`, return `value - (probCutBeta - beta)` (nếu không decisive).
- Comment vẫn nhắc giới hạn 2/4 lần thử, nhưng code hiện **không** giới hạn số nước.

### 9.6 Small ProbCut (YS:3646–3649)
- Sau label moves_loop (nên chạy cả khi bị chiếu): `probCutBeta = beta + 428`. Nếu `ttBound có LOWER && ttDepth >= depth-4 && ttValue >= probCutBeta && !decisive(beta) && valid && !decisive(ttValue) && !seekMate` thì return probCutBeta.

**Áp dụng CLP:**
- Kijin đã có null move và futility. Cần đối chiếu từng điều kiện:
  - Chỉ cutNode (cần theo dõi cutNode đúng, xem §17).
  - `beta - 13d + 365` (scale theo pawn).
  - `priorNMPFailHigh`.
  - `R` phụ thuộc `(eval-beta)/256` với chặn `ply/2`.
  - Verification ở depth ≥ 16.
- **Zugzwang ở CLP**: "hết nước = thua" và lặp-thua tạo zugzwang thật (bị buộc phá vòng). Nhưng có thả quân và xoay tại chỗ nên hiếm khi hết nước tốt; verification ở depth ≥ 16 là đủ.
- ProbCut: CLP bắt quân lấy **cả chồng**, nên capture rất giá trị. ProbCut hiệu quả, nhưng cần SEE đúng cho chồng (§15).
- Razoring chỉ all-node; RFP trộn beta.
- **Elo:** NMP tinh chỉnh +10–20; ProbCut +10–25; small ProbCut +3–8; IIR +5–10; razoring/RFP tinh chỉnh +5–15. **A** cho NMP và RFP (đang có, chỉ cần chỉnh); **B** cho ProbCut và small ProbCut; **A** cho IIR (1 dòng).

---

## 10. History: các bảng (HI) và công thức "gravity"

- `StatsEntry<T, D>::operator<<(bonus)`: `b = clamp(bonus, -D, D); v += b - v*|b|/D`. Giá trị luôn nằm trong [-D, D] (HI:73–92).

| Bảng | Index | D | Ghi chú |
|---|---|---|---|
| ButterflyHistory (main) | `[color][move.raw() 16 bit]` | 7183 | from gồm "SQUARE_NB + loại quân" cho nước thả |
| LowPlyHistory | `[ply < 5][move.raw()]` | 7183 | |
| CapturePieceToHistory | `[movedPieceAfter][to][capturedType]` | 10692 | |
| PieceToHistory | `[piece][to]` | 30000 | atomic relaxed, dùng chung |
| ContinuationHistory | `[inCheck][capture][piece][to]` → PieceToHistory | — | **dùng chung giữa các thread trong một NUMA node** (HI:299–303, YS:426) |
| PawnHistory | 8192 bucket mỗi thread, index `pawn_key>>1`, rồi `[piece][to]` | 8192 | dùng chung |
| CorrectionHistory | xem §6 | 1024 | |
| TTMoveHistory | một giá trị duy nhất | 8192 | |

- YaneuraOu dùng **quân sau khi phong** (`moved_piece_after`) cho mọi `[piece][to]`; comment PO:686–690 nói "mạnh hơn".
- `do_move` đặt `ss->continuationHistory = &contHist[ss->inCheck][capture][movedPiece][to]` (YS:2374–2378).

**Áp dụng CLP:**
- "piece" trong `[piece][to]` nên gồm **hướng** (quân xoay được: T, S, K, X, B × 4 hướng; V, L, P × 1), mỗi màu. Khoảng 2×(5×4 + 3) = 46 "piece". Với chồng: dùng quân top, có thể thêm cờ "di chuyển cả đội".
- Butterfly của CLP: `[color][from 0..88][to 0..80][facing 0..3]`, khoảng 2×89×81×4 = 57k entry i16 (115 KB). Nếu tính cả nước xoay tại chỗ (from == to, khác hướng), có thể mã hóa thành from = to.
- Continuation history bộ nhớ: (46×81)² × 2 × 2 × 2 byte ≈ 55 MB. Lớn nhưng chấp nhận được; dùng chung giữa các thread như YaneuraOu (SF 17 cũng vậy). Nếu muốn nhỏ hơn: bỏ chiều `[inCheck]` hoặc `[capture]`, hoặc gộp hướng ở chiều "nước trước".
- PawnHistory của CLP: theo B-key (§6.2). Ở CLP B là quân xoay được nên cấu trúc B kém ổn định hơn shogi. Vẫn nên thử, **B**.

---

## 11. Cập nhật history (YS:5539–5684)

### 11.1 `update_all_stats` (khi có bestMove)
- `bonus = min(133*depth - 81, 1487) + 364*(bestMove == ttMove) + (ss-1)->statScore/28`.
- `malus = min(968*depth - 235, 2244)`.
- `bonus += bonus * (nQuietsSearched + nCapturesSearched)/256`: càng nhiều nước bị bác bỏ thì bonus càng lớn.
- bestMove quiet: `update_quiet_histories(best, bonus*899/1024)`. Mỗi quiet đã search: `actualMalus` khởi đầu `malus*1159/1024`, **mỗi bước nhân 921/1024**. Nước sớm bị phạt nặng hơn nước muộn (giảm dần theo thứ tự).
- bestMove capture: `captHist[piece][to][captured] << bonus*1427/1024`.
- Phạt nước trước (bị bác bỏ sớm): `prevSq hợp lệ && (ss-1)->moveCount == 1 + (ss-1)->ttHit && !captured` → `cont(ss-1, prev piece, prevSq) << -malus*713/1024`.
- Mỗi capture đã search không phải best: `<< -malus*1489/1024`.
- Danh sách nước đã search giới hạn **32** (SEARCHEDLIST_CAPACITY; thử 64 thì kém hơn chút, YS:840–844), và chỉ ghi khi `moveCount <= 32`.
- `!PvNode`: `ttMoveHistory << (bestMove == ttMove ? 918 : -747)` (YS:4517–4518).

### 11.2 `update_quiet_histories`
- `main[us][move] << bonus`; `lowPly[ply][move] << bonus*712/1024` (nếu ply < 5); `cont << bonus*750/1024`; `pawn[piece][to] << bonus*(bonus > -4 ? 1104 : 459)/1024` (bất đối xứng: thưởng mạnh, phạt nhẹ).

### 11.3 `update_continuation_histories` (YS:5635–5660)
- Các offset và trọng số: `{1:520, 2:390, 3:145, 4:251, 6:209}` (không có ply 5).
- `positiveCount` tăng khi entry đang dương; multiplier `{94, 103, 110, 106, 119, 126}[positiveCount]`.
- `entry << bonus*weight*mult/65536 + 73*(i < 2)`: thêm +73 cố định cho ply 1 và 2.
- Bị chiếu thì chỉ update i ≤ 2.

### 11.4 Bonus cho nước trước gây fail-low (YS:4530–4564)
- Khi không có bestMove (fail low), nước trước quiet:
  - `bonusScale = -241 - (ss-1)->statScore/98 + min(59*depth, 420) + 186*((ss-1)->moveCount > 9) + 142*(!inCheck && bestValue <= staticEval - 106) + 159*(!(ss-1)->inCheck && bestValue <= -(ss-1)->staticEval - 68)`, rồi `max(0, ·)`.
  - `scaledBonus = min(150*depth - 85, 1337) * bonusScale`.
  - `cont(ss-1) << scaledBonus*263/16384`; `main[~us][prevMove] << scaledBonus*215/32768`; pawn history (nếu không phải tốt, không phong) `<< scaledBonus*324/8192`.
- Nước trước là capture: `captHist[prevPiece][prevSq][capturedType] << 892`.

### 11.5 LMR re-search thành công (YS:4198)
- `update_continuation_histories(ss, movedPiece, to, 1334)` khi LMR fail-high (value > alpha) sau re-search.

**Áp dụng CLP:**
- Phải làm **đầy đủ**: Kijin mới có killers + butterfly. Lưu ý YaneuraOu **không còn killer và counter move**; cont history thay thế cả hai (YS:3218–3220).
- Với branching 1000–2000, malus giảm dần theo thứ tự (921/1024) và giới hạn 32 nước là quan trọng; nếu không, một node phạt hàng trăm nước rác.
- Nhân bonus theo số nước đã search (`/256`): với CLP, 32 nước thì ×1.125, ổn.
- **Elo:** cont history (1, 2, 4, 6 ply) **+40–80** so với chỉ butterfly + killer (SF lịch sử: CMH +30, FMH +15, …). Capture history +10–20. Low-ply history +5–10. Fail-low prior bonus +5–10. **A** cho cont + capture + update_all_stats; **B** cho lowPly, pawn hist, ttMoveHistory.

---

## 12. Move picker (MP)

### 12.1 Các giai đoạn (MP:16–50, 508–621)
- Search thường: `TT → INIT (sinh + chấm capture, sort hết) → GOOD_CAPTURE → (sinh quiet, partial sort) GOOD_QUIET → BAD_MOVES (bad capture rồi bad quiet)`.
- Qsearch: `TT → captures`. Bị chiếu: `TT → evasions`. ProbCut: `TT(phải là capture) → capture có SEE ≥ threshold`.
- **Bad capture đặt SAU quiet**. Comment MP:47–49: thử đặt bad capture trước quiet (giả thuyết cũ của shogi) thì **thua R-25 / R-31**.
- TT move: hợp lệ khi `pseudo_legal && legal`. Qsearch **không** đòi TT move phải là capture (khác SF cũ).
- **Kiểm tra legal ở `select()`**, chỉ khi nước sắp được trả về (MP:494). Sinh pseudo-legal rẻ hơn sinh legal trong shogi.

### 12.2 Chấm điểm (MP:277–471)
- Capture: `captHist[pc][to][capType] + 7*PieceValue[captured]`. Good capture nếu `see_ge(move, -value/18)`; ngược lại vào danh sách bad.
- Quiet: `2*main + 2*pawnHist + ch[0] + ch[1] + ch[2] + ch[3] + ch[5]`, tức cont history của ss-1, ss-2, ss-3, ss-4, ss-6 (bỏ ss-5).
  - `+16384` nếu nước **đi vào ô chiếu** (`check_squares(pt) & to`, chỉ chiếu trực tiếp) **và** `see_ge(-75)`.
  - `+8*lowPly/(1+ply)` nếu ply < 5.
  - SF có threat-by-lesser (phạt đi vào ô bị quân rẻ hơn tấn công, thưởng chạy khỏi), YaneuraOu thử bản "chỉ tốt" và **không mạnh lên** (MP:309–321).
- Partial insertion sort với limit `-3560*depth`; GOOD_QUIET nhận `value > -14000`, còn lại vào bad quiet.
- Evasion: capture `PieceValue[captured] + (1<<28)`, quiet `main + ch[0]`.
- Tối ưu: chỉ có 2 nước thì đổi chỗ trực tiếp (MP:131–140); sort AVX-512 cho 16 phần tử.
- `skip_quiet_moves()` (LMP) bỏ cả các quiet đang chờ **và** bad quiet đã lưu (MP:623–628).

### 12.3 Thả quân trong movegen (MG:623–626)
- Thả quân được sinh **cùng QUIETS**, ở cuối danh sách, và được chấm bằng history như mọi quiet. Comment: "muốn tách drop để cải thiện ordering nhưng không dễ". Không có giai đoạn riêng cho drop.

**Áp dụng CLP (quan trọng nhất cho Kijin):**
- Kijin hiện: board move và drop có khả năng chiếu trước, quiet drop cuối. YaneuraOu cho thấy: **gộp mọi quiet (đi + xoay + thả) rồi sort theo history** + bonus chiếu 16384 có SEE.
- Với CLP, sinh và chấm toàn bộ khoảng 1500 quiet mỗi node rất đắt (~0.6 Mnps). Đề xuất kiến trúc lai:
  1. TT → good captures → (tùy chọn) **"quiet checks"**: nước đi + thả vào ô chiếu, chấm bằng history + SEE ≥ -75.
  2. Board quiet + xoay: chấm history đầy đủ, partial sort `-3560*depth`.
  3. **Drop quiet**: sinh lười. Chỉ khi tới lượt; chấm bằng history `[color][handPiece][to][facing]` + cont; partial sort với ngưỡng gắt hơn (hoặc chỉ top-K).
  4. Bad captures → bad quiets.
- Tối thiểu: chép **công thức chấm quiet** và **ngưỡng good quiet -14000**. Nhờ LMP `skip_quiet_moves` bỏ cả bad quiet, đa số drop rác sẽ không bao giờ được search.
- Kiểm tra legal lười ở `select()`.
- **Elo:** ordering bằng cont history đã tính ở §11. Partial sort + check bonus + bad captures cuối +10–20. Sinh lười drop là tốc độ (có thể +10–30% nps). **A**.

---

## 13. Vòng lặp nước đi: điều kiện pruning nông (YS:3744–3888)

Đầu vòng lặp: `r = reduction(improving, depth, moveCount)`; `PvNode: r -= 512`; `ss->ttPv: r += 929` (trước pruning, nên ttPv làm lmrDepth nhỏ hơn và prune mạnh hơn).

Điều kiện chung: `!rootNode && !is_loss(bestValue)`. Shogi bỏ điều kiện non_pawn_material.

1. **LMP**: `moveCount >= (3 + depth*depth) / (2 - improving)` → `mp.skip_quiet_moves()`. Ví dụ d=1: 2/4; d=2: 3/7; d=4: 9/19; d=8: 33/67; d=12: 73/147.
2. `lmrDepth = newDepth - r/1024`.
3. **Capture hoặc nước chiếu** (`capture || givesCheck`):
   - `captHist = captureHistory[movedPiece][to][type(captured)]`.
   - Futility cho capture (chỉ khi `!givesCheck && lmrDepth < 8`): `staticEval + 234 + 247*lmrDepth + PieceValue[captured] + 134*captHist/1024 <= alpha` → continue.
   - SEE: `margin = 177*depth + captHist*34/1024`; `alpha >= VALUE_DRAW && !see_ge(move, -margin)` → continue. Nghĩa là nước chiếu quiet (kể cả **thả chiếu**) chỉ bị cắt bởi SEE với margin 177·depth. Điều kiện `alpha >= VALUE_DRAW` là bản shogi của "không prune hy sinh khi đang thua".
4. **Quiet** (khi `!ss->followPV || !PvNode`):
   - `history = ch[0][pc][to] + ch[1][pc][to] + pawnHist[pc][to]`; `history < -4136*depth` → continue.
   - `history += 69*main/32`; `lmrDepth += history / lmr_divisor(depth)`.
   - Futility parent: `futilityValue = staticEval + 119*lmrDepth + 90*(staticEval > alpha) + 164`. Nếu `!inCheck && lmrDepth < 12 && futilityValue <= alpha` thì `bestValue = max(bestValue, futilityValue)` (nếu không is_win) rồi continue.
   - `lmrDepth = max(lmrDepth, 0)`; `!see_ge(move, -23*lmrDepth*lmrDepth)` → continue (comment: "tỉ lệ bình phương nên hệ số này ảnh hưởng rất lớn").
5. Không có check extension: YaneuraOu **không** extend nước chiếu. Mọi extension đi qua singular.

**Áp dụng CLP:**
- Kijin có LMP + futility, cần bổ sung: history pruning (`-4136*depth`), cộng history vào lmrDepth, futility với `bestValue = futilityValue`, SEE quiet `-23*lmrDepth²`, nhánh capture/check riêng với captHist.
- Với CLP, **thả chiếu đi vào nhánh "capture||givesCheck"**, nên không bị LMP/history prune, chỉ bị SEE. Đây là điều đúng cho CLP (thả chiếu là chiến thuật chính). Nhưng với 4 hướng × nhiều ô, số thả chiếu có thể rất lớn. Cân nhắc giới hạn: nước thả chiếu mà `see_ge` âm vẫn bị cắt nhờ margin 177·depth.
- Bảng LMP `(3+d²)/(2-imp)` áp dụng cho chỉ quiet; capture vẫn search. Với CLP nên giữ công thức, rồi tune hệ số (SPSA) vì branching lớn: d=8 cho 33 quiet trong 1500 là rất gắt, nhưng YaneuraOu dùng đúng như vậy cho shogi (khoảng 100–200 nước).
- **Check extension**: Kijin đang có. YaneuraOu/SF cho thấy khi đã có singular extension thì check extension không cần (SF bỏ nó năm 2023). Với CLP, chiếu nhiều (thả), check extension có thể làm nổ cây. Sau khi có singular, SPRT "bỏ check extension". **B**.
- **Elo:** gói pruning nông đầy đủ **+30–60** (SF đánh giá futility parent + history pruning + SEE quiet là các khối Elo lớn). **A**.

---

## 14. Singular / double / triple / negative extension, multi-cut (YS:3933–4038)

- Điều kiện: `!rootNode && move == ttMove && !excludedMove && depth >= 6 + ttPv && valid(ttValue) && !decisive(ttValue) && (ttBound & LOWER) && ttDepth >= depth - 3 && !is_shuffling(move) && !seekMate`.
- `singularBeta = ttValue - (59 + 66*(ttPv && !PvNode))*depth/63`; `singularDepth = newDepth/2`.
- `value = search<NonPV>(pos, ss, sB-1, sB, singularDepth, cutNode)` với `ss->excludedMove = move`, dùng **cùng TT entry** (không đổi key, nhưng không ghi khi có excludedMove, YS:2814–2864).
- `value < singularBeta` (singular):
  - `corrValAdj = |cv|/198368`.
  - `doubleMargin = -2 + 204*PvNode - 152*!ttCapture - corrValAdj - 1175*ttMoveHistory/114178 - 38*(ply > rootDepth)`.
  - `tripleMargin = 70 + 279*PvNode - 188*!ttCapture + 81*ttPv - corrValAdj - 43*(ply > rootDepth)`.
  - `extension = 1 + (value < sB - doubleMargin) + (value < sB - tripleMargin)`.
  - **`depth++`**: tăng depth của chính node đó, ảnh hưởng mọi nước sau (comment SF: "ss->extension"…).
- Ngược lại nếu `value >= beta && !decisive(value)` (**multi-cut**): `ttMoveHistory << -421 - 110*depth`; update correction history (§6.2); return value.
- Ngược lại nếu `ttValue >= beta || cutNode`: `extension = -3` (negative extension).
- `ttMoveHistory`: thống kê "ttMove có thường là best không" (+918/-747 ở non-PV), giúp nới hoặc siết double margin.
- **Giới hạn bùng nổ**: tham số `(ply > rootDepth)` cộng vào margin, và LMR có `ss->ply < 2*rootDepth ? 2 : 0` (§17).
- Comment YaneuraOu (YS:3913–3930): với shogi, margin kiểu `2*depth` cũ làm hầu hết nước thành singular, nên đã chỉnh hệ số để khoảng 10% là singular.
- `is_shuffling` (YS:862–886): không singular nếu nước không phải capture, không phải thả, `plies_from_null >= 6`, `ply >= 20`, và `move.from == (ss-2).to && (ss-2).from == (ss-4).to` (quân đi qua đi lại). Shogi bỏ thả ra khỏi định nghĩa.

**Áp dụng CLP:**
- Kijin chưa có singular. Đây là kỹ thuật **lớn nhất còn thiếu** về tactic.
- Thả quân 4 hướng làm "nước thay thế" rất nhiều, nên singular sẽ ít xảy ra hơn shogi. Margin nên tune bằng SPSA và theo dõi tỉ lệ singular (mục tiêu ~5–15%).
- `is_shuffling` cho CLP: định nghĩa thêm **xoay qua lại tại chỗ** (rotate L rồi R) là shuffling, vì luật lặp-thua khiến các vòng xoay đặc biệt nguy hiểm.
- `excludedMove` dùng cùng TT entry, không ghi.
- **Elo:** SF: singular +20–40, double +5–10, multi-cut +5–10, negative +5. Với CLP ước **+20–50** tổng. **A** (singular + multi-cut + negative ext.); **B** (double/triple + ttMoveHistory).

---

## 15. SEE cho shogi và đề xuất cho chồng quân (PO:2588–2844)

- `see_ge(m, threshold)`: không tính đúng giá trị SEE mà dùng null-window kiểu αβ, nên thoát sớm.
- Nước thả: `from = SQ_NB` (XOR vô hiệu), quân ban đầu là quân thả. `swap = PieceValue[to] - threshold` (thả thì to trống nên swap = -threshold); `<0` thì false. Sau đó `swap = Value[from_pt] - swap`; `<=0` thì true.
- Thứ tự LVA: P, L, N, S, G (gồm quân phong vàng), B, R, Horse, Dragon, K. Mỗi bước kiểm tra `(swap = V - swap) < res` để thoát sớm.
- Pin: nếu `pinners(~stm) & occupied` thì loại `blockers_for_king(stm)` khỏi attackers.
- X-ray: sau khi bỏ attacker ở sq, thêm tia từ `to` qua `sq` theo hướng (`directions_of`). Hướng U/D thêm R/Dragon + **lance của đúng màu**, chéo thêm B/Horse. Knight không có x-ray.
- Vua bắt: nếu đối phương còn attacker thì đảo kết quả.
- Không tính giá trị phong ở nước cuối (comment PO:2838).
- Dùng ở: GOOD_CAPTURE (`-value/18`), ProbCut, pruning (§13), qsearch (§16), bonus chiếu trong ordering (`-75`).

**Áp dụng CLP:**
- Giá trị ô `to` = **tổng giá trị cả chồng** của đối phương (bắt lấy cả chồng).
- Quân "tấn công" là đơn vị di chuyển: nếu CLP cho chỉ quân top đi thì giá trị bị đặt vào rủi ro là quân top; nếu đi cả đội thì là cả chồng. Sau khi bắt, ô `to` chỉ còn đơn vị vừa đi tới (chồng bị bắt đã vào tay), nên nếu bị bắt lại thì mất đúng đơn vị đó. SEE phải mô phỏng: `gain[i] = value(đơn vị đang đứng ở to)`; nước bắt kế tiếp chọn đơn vị rẻ nhất có thể tới `to` (theo cách đi và hướng của quân top). Cần kiểm tra lại với `ref/rule.md` xem đội có được tách ra hay không.
- X-ray: L (rook) và P (bishop) như shogi. **X (lance) chỉ theo hướng nó đang quay**, nên x-ray chỉ thêm X nếu hướng của nó chỉ về `to`. K nhảy (không bị chặn, không x-ray).
- Thả: from = "tay", attacker đầu là quân thả (lên ô trống hoặc **lên chồng của mình**; khi thả lên chồng mình, giá trị bị đe dọa là cả chồng).
- Pin: cần `blockers_for_king` cho CLP (có thể bỏ qua lúc đầu, sai số nhỏ).
- **Elo:** SEE đúng là nền cho mọi pruning; sai SEE với chồng quân có thể -50 Elo. Nếu Kijin chưa có SEE chồng đúng thì **A**.

---

## 16. Qsearch (YS:4660–5391)

1. PV: `(ss+1)->pv = &pv; ss->pv->clear()`. `inCheck`; repetition như search; `ply >= MAX_PLY`; quá số nước.
2. TT probe; cutoff non-PV khi `ttDepth >= 0 && valid && bound đúng hướng`. Comment YS:4786–4790: nếu MovePicker chỉ sinh capture thì không cần kiểm tra lặp. Nhưng phải đảm bảo TT move không tạo vòng vô tận (YaneuraOu vẫn kiểm tra lặp).
3. `pvHit = ttHit && is_pv`; `ttMate` (PV, TT move có giá trị mate-in-1) thì không prune nước đó.
4. Static eval:
   - Bị chiếu: `bestValue = futilityBase = -INF`.
   - TT hit: eval từ TT (eval cổ điển: PV thì evaluate lại), correct, `bestValue = ttValue` nếu bound đúng hướng và không decisive.
   - TT miss: **mate1ply** (đã nói ở §5), rồi evaluate + correct.
   - **Stand pat**: `bestValue >= beta` thì `bestValue = (441*bestValue + 583*beta)/1024`, ghi TT `LOWER, DEPTH_UNSEARCHED` nếu không ttHit, return.
   - `bestValue > alpha` thì `alpha = bestValue`. `futilityBase = staticEval + 306`.
5. MovePicker(DEPTH_QS): TT move (bất kỳ loại) → captures (hoặc evasions). `contHist = {ss-1}`. **Không sinh nước chiếu trong qsearch.**
6. Pruning (khi `!is_loss(bestValue) && !(ttMate && move == ttMove)`):
   - Nếu `!givesCheck && to != prevSq && !is_loss(futilityBase)`:
     - **`moveCount > 2` → continue**: chỉ thử 2 nước đầu ngoài các nước bắt lại.
     - `futilityValue = futilityBase + PieceValue[captured] <= alpha` → `bestValue = max(bestValue, futilityValue)`, continue (comment: "ảnh hưởng ~R30").
     - `!see_ge(move, alpha - futilityBase)` → `bestValue = max(bestValue, min(alpha, futilityBase))`, continue.
   - `!capture` → continue. Áp dụng cho TT move quiet và **evasion quiet sau khi đã có một nước không thua**. Khi bị chiếu, `bestValue = -INF` là is_loss, nên evasion đầu tiên không bao giờ bị prune.
   - `!see_ge(move, -74)` → continue.
7. Search đệ quy, cập nhật best như search.
8. `inCheck && moveCount == 0` → mated_in(ply).
9. `!decisive && bestValue > beta` → `(462*bestValue + 562*beta)/1024`.
10. Ghi TT `LOWER/UPPER, DEPTH_QS, bestMove, unadjustedEval`.

**Áp dụng CLP:**
- Kijin qsearch chỉ capture. Nên thêm: TT probe và ghi, stand-pat trộn beta, futilityBase + 306 (scale), **moveCount > 2 cho nước không bắt lại**, SEE pruning, mate1ply, fail-high trộn.
- Với CLP, bắt quân lấy cả chồng nên captures có giá trị biến động lớn: `PieceValue[captured]` phải là **tổng giá trị chồng**.
- Không thêm thả chiếu vào qsearch (YaneuraOu không làm, dù shogi cũng nhiều thả chiếu); mate1ply thay vai trò đó.
- **Elo:** gói qsearch +15–30 (mate1ply tính riêng ở §5). **A**.

---

## 17. LMR chi tiết (YS:4040–4220)

Sau `do_move`, `newDepth += extension`. Điều chỉnh `r` (đơn vị 1/1024):

| Điều kiện | Thay đổi |
|---|---|
| `ss->ttPv` | `r -= 3023 + 1004*PvNode + 885*(ttValue > alpha) + (ttDepth >= depth)*(816 + 940*cutNode)` |
| Luôn luôn | `r += 697` (offset bù trừ) |
| Luôn luôn | `r -= moveCount*65` ← **cần chặn cho CLP** |
| Luôn luôn | `r -= |correctionValue|/26310` |
| `cutNode` | `r += 4026 + 933*!ttMove` |
| `ttCapture` | `r += 1079` |
| `(ss+1)->cutoffCnt > 1` | `r += 264 + 1095*(cutoffCnt > 2) + 1138*allNode` |
| ngược lại, `move == ttMove` | `r -= 2179` |

Thêm nữa:
- `statScore`: capture thì `873*PieceValue[captured]/128 + captHist`; quiet thì `(2252*main + 1126*ch0 + 1093*ch1)/1024`. `r -= statScore*439/4096`.
- Quiet và `!decisive(alpha)`: `r += 3*clamp(alpha - eval, -64, 96)`. Nước quiet phải bù khoảng cách tới alpha thì reduce nhiều hơn khi eval thấp hơn alpha.
- `allNode`: `r += r*276/(256*depth + 268)`.
- `seekMate && r > 0`: `r += (givesCheck ? -r : r)/4`.
- Áp dụng khi `depth >= 2 && moveCount > 1`:
  - `d = max(1, newDepth + min(-r/1024, ply < 2*rootDepth ? 2 : 0)) + PvNode`. r âm cho phép **extend tối đa 2** khi chưa quá sâu; PV node luôn +1.
  - `ss->reduction = newDepth - d`; `value = -search<NonPV>(d, cutNode=true)`; `ss->reduction = 0`.
  - `value > alpha`: `doDeeper = d < newDepth && value > bestValue + 53`; `doShallower = value < bestValue + 8`; `newDepth += doDeeper - doShallower`. Nếu `newDepth > d` thì re-search `(newDepth, !cutNode)`. Sau đó `cont << 1334`.
- Không LMR (`!PvNode || moveCount > 1`): `if (!ttMove) r += 1127`; search `newDepth - (r > 5234) - (r > 5487 && newDepth > 2)` với `!cutNode`. Đây là reduction 1–2 ply ngay cả khi "không LMR".
- PV (moveCount == 1 hoặc value > alpha): nếu là ttMove và (`ttValue decisive && ttDepth > 0` hoặc `ttDepth > 1`) thì `newDepth = max(newDepth, 1)`. Không rơi vào qsearch với TT move có thông tin sâu. Search `<PV>(-beta, -alpha, newDepth, false)`.
- `cutoffCnt`: `ss->cutoffCnt += (extension < 2) || PvNode` khi beta-cut (YS:4430).
- cutNode: con của LMR luôn là cutNode=true; re-search full là `!cutNode`.

**Áp dụng CLP:**
- **`r -= moveCount*65`**: chess/shogi thường có moveCount ≤ 60 sau LMP, tức tối đa ~4 ply. CLP có hàng trăm capture/check/bad move được search, moveCount = 300 thì -19500 (-19 ply), triệt tiêu LMR. **Phải chặn**, ví dụ `min(moveCount, 48)*65`, hoặc thay bằng `65*log2`. **A** (bug tiềm năng nếu chép nguyên).
- Phần còn lại chép nguyên, scale lại hằng số liên quan PieceValue.
- `cutoffCnt`, `statScore`, `doDeeper/doShallower`, `allNode` scale, `ttPv` adjustments: tất cả rẻ.
- **Elo:** gói LMR đầy đủ so với log-LMR đơn giản: **+30–70**. **A**.

---

## 18. Cập nhật best move và các mẹo nhỏ (YS:4401–4468)

- **Mẹo `inc`**: `inc = (value == bestValue && ply + 2 >= rootDepth && (nodes & 14) == 0 && !is_win(|value|+1))`; so sánh `value + inc > bestValue/alpha`. Khi bằng điểm gần lá, đôi khi (1/8) đổi bestMove sang nước sau. Đa dạng hóa, tránh các PV "cứng".
- PV update cả khi fail-high (`PvNode && !rootNode`).
- **Alpha được nâng mà chưa cut**: `if (depth > 3 && depth < 12 && !decisive(value)) depth -= 3`. Các nước còn lại search nông hơn 3 ply (SF dùng -2; YaneuraOu shogi -3).
- Ghi nước đã search vào danh sách capture/quiet (≤ 32).
- `stop` thì `return VALUE_ZERO` ngay, không cập nhật gì (YS:4273–4274).
- Hết vòng: `bestValue >= beta && !decisive(bestValue) && !decisive(alpha)` → `bestValue = (bestValue*depth + beta)/(depth+1)`: fail-high trộn với beta theo depth.
- Hết nước: `excludedMove ? alpha : mated_in(ply)`. **Stalemate = thua** (YS:4495–4505), khớp với CLP.
- Fail low (`bestValue <= alpha`): `ss->ttPv = ss->ttPv || (ss-1)->ttPv`. Nước của đối phương có lẽ tốt nên node này thành "PV".
- Ghi TT: không ghi khi có excludedMove hoặc ở root với `pvIdx > 0`. Bound: `>= beta` thì LOWER; `PvNode && bestMove` thì EXACT; còn lại UPPER. Depth: `moveCount ? depth : depth+6`.

**CLP:** chép hết. `depth -= 3` (thay vì -2) cần SPRT. Mẹo `inc` +2–5. Fail-high trộn +3–8. **A/B**.

---

## 19. Root, iterative deepening, aspiration, MultiPV

### 19.1 Trước khi search (YS:999–1240)
- Thứ tự: không có nước hợp lệ → resign → thắng tuyên bố → book → search. Mate1ply **không** gọi ở root (để MultiPV không kết thúc sớm).
- `pre_start_searching`: `tm.init` trước khi nhận ponderhit (tránh ghi đè thời điểm ponderhit), reset `nmpMinPly, seekMate, bestMoveChanges, rootDepth`.
- Stochastic Ponder: lần go trước khác bên đi thì đảo dấu `bestPreviousScore/AverageScore` (YS:1577–1584).
- `iterValue[4]` được fill bằng `bestPreviousScore` (hoặc 0).

### 19.2 Vòng ID (YS:1649–2287)
- Mỗi iteration: lưu `previousScore, previousPV, previousScoreExact = i < multiPV`.
- `searchAgainCounter++` khi `!increaseDepth` (main quyết định không tăng depth do thời gian).
- **seekMate**: `threshold = 750 + 220000/rootDepth²` (ví dụ d=10: 2950; d=30: 994). `seekMate = |previousScore| >= threshold`. Khi bật: tắt razoring, futility chỉ ở depth < 6, NMP R/2, tắt singular và small ProbCut, LMR giảm cho nước chiếu và tăng cho nước không chiếu. Chế độ "đánh tới bí" khi điểm đã rất lớn.
- **Aspiration**:
  - `delta = 5 + threadIdx%8 + |meanSquaredScore|/10193`, quanh `averageScore` (không phải previousScore). Mỗi thread một độ rộng khác nhau.
  - Fail low: `beta = alpha; alpha = max(bestValue - delta, -INF); failedHighCnt = 0; stopOnPonderhit = false`. Chú ý `beta = alpha`, không phải trung bình.
  - Fail high: `alpha = max(beta - delta, alpha); beta = min(bestValue + delta, INF); ++failedHighCnt`.
  - `delta += 47*delta/128` (×1.367).
  - `adjustedDepth = max(1, rootDepth - failedHighCnt - failHighRecovery - 3*(searchAgainCounter+1)/4)`.
  - `failHighRecovery`: pvIdx 0 thì `max(0, fhr-2)` trước vòng; sau khi có fail-high thì `(fhc+1)/2 + 2`. Sau một chuỗi fail-high, các iteration sau cũng search nông hơn rồi hồi phục dần.
- `stable_sort(rootMoves + pvIdx, + pvLast)` sau mỗi lần search. Nước không phải PV có `score = -INF` nên giữ thứ tự cũ.
- Xuất PV khi fail-high/low chỉ khi `nodes > 10M` và qua `PvInterval` (300 ms).
- MultiPV: bảo vệ dòng bị ngắt giữa chừng không vượt dòng trước khi dòng trước là "thua đã chứng minh" (YS:1906–1961).
- **forgottenMate**: nếu iteration mới mất mate đã tìm thấy hoặc là mate dài hơn, khôi phục PV/điểm cũ (YS:2001–2053). Loss chính xác từ search bị ngắt thì rollback.
- **Dừng sớm khi đã tìm mate** (YaneuraOu riêng): `(VALUE_MATE - bestValue + 2)*5/2 < rootDepth` thì break (tương tự cho bị bí). Ví dụ mate in 5 dừng ở depth > 17.
- `ponder_candidate = rootMoves[0].pv[1]` mỗi iteration (dự phòng cho ponder).

### 19.3 Thống kê nước root (YS:4280–4395)
- `effort += nodes - nodeCount` (gồm cả node của nước đó).
- **EMA có trọng số theo effort**: `N` = nodes lần này, `E_prev = effort - N`; `w = clamp(32*N*2 / (N*2 + 3*E_prev), 12, 24)` (37.5%–75%); `w_mss = min(w, 16)`. `averageScore = (value*w + avg*(32-w))/32`; `meanSquaredScore` tương tự với `value*|value|`.
- PV mới: `score = uciScore = value`, `selDepth`, `inexactLower/Upper` khi `>= beta` / `<= alpha` (uciScore = beta/alpha), `pv = move + child pv`; `bestMoveChanges++` nếu `moveCount > 1 && pvIdx == 0`.
- Không phải PV: `score = -INF`.

**CLP:** Kijin có aspiration + PVS. Bổ sung: delta theo meanSquared + threadIdx, `beta = alpha` khi fail low, ×1.367, giảm depth khi fail-high + failHighRecovery, averageScore EMA, forgottenMate, dừng sớm khi mate, seekMate. **Elo** +10–25 tổng. **A** cho aspiration + averageScore; **B** cho seekMate (CLP nhiều mate do thả, có thể có giá trị), forgottenMate, dừng sớm khi mate.

---

## 20. Quản lý thời gian

### 20.1 Tính ngân sách (TM:275–456; nhánh YaneuraOu, không phải SF)
- Tùy chọn: `NetworkDelay=120`, `NetworkDelay2=1120`, `MinimumThinkingTime=2000`, `SlowMover=100`, `RoundUpToFullSecond=true`.
- `remain_time = time + byoyomi - NetworkDelay2`, tối thiểu 100 (hoặc 1 nếu không làm tròn).
- `rtime` (ngẫu nhiên cho tự đấu): `r += rand(min(r*0.5, r*10/ply))`. `movetime` cố định.
- `MoveHorizon = 160`. Cờ chết giờ (không inc, không byoyomi): `move_horizon = 200 - min(ply, 40)`; ngược lại `180 - min(ply, 80)`. `MTG = min(maxMoves - ply + 2, move_horizon)/2`.
- `minimumTime = max(MinThink - NetworkDelay, 1000)`.
- `remain_estimate = time + inc*MTG + byoyomi*MTG - (MTG+1)*1000` (nếu làm tròn giây).
- `optimum = min + remain_estimate/MTG`; `maximum = min + remain_estimate*max_ratio/MTG` với `max_ratio = 5` (chết giờ: `clamp(time/60s, 1, 5)`), và `maximum <= 0.3*remain_estimate`.
- `optimum *= SlowMover/100`; Ponder bật (không Stochastic) thì `optimum += optimum/4`.
- **Byoyomi**: nếu `time < 1.2*byoyomi` thì `min = opt = max = byoyomi + time`, `isFinalPush = true` (dùng hết byoyomi).
- `round_up(t)`: làm tròn lên giây, `max(·, MinThink)`, trừ NetworkDelay; nếu nhỏ hơn t thì +1000; chặn ở remain_time.

### 20.2 Quyết định dừng mỗi iteration (YS:2116–2286), chỉ main thread
- `nodesEffort = rootMoves[0].effort*100000/totalEffort`.
- `fallingEval = clamp((11.48 + 2.30*(bestPrevAvg - score) + 1.1*(iterValue[iterIdx] - score))/100, 0.576, 1.728)`.
- `timeReduction = clamp(interpolate(rootDepth - lastBestMoveDepth, 4.96→0.639, 18.79→1.712), 0.629, 1.544)`; `reduction = (1.468 + prevTimeReduction)/(2.284*timeReduction)`. bestMove càng ổn định thì càng ít thời gian.
- `totBestMoveChanges /= 2` rồi cộng bestMoveChanges của mọi thread (và reset). `instability = 1.077 + 2.229*tot/threads`.
- `highBestMoveEffort = clamp(interpolate(nodesEffort, 75800→0.969, 104510→0.714), 0.693, 0.838)`.
- `totalTime = optimum*fallingEval*reduction*instability*highBestMoveEffort`; chỉ 1 nước hợp lệ thì `min(500ms, ·)`.
- `elapsed > min(totalTime, maximum)`: đang ponder thì `stopOnPonderhit = true`; ngược lại `tm.set_search_end(elapsed)` (không dừng ngay mà dùng hết tới giây tròn tiếp theo, vì shogi tính giờ theo giây).
- Ngược lại `increaseDepth = ponder || elapsed <= 0.5*totalTime`.
- `iterValue[iterIdx] = score; iterIdx = (iterIdx+1) & 3`. `previousTimeReduction` lưu cho lần sau; khởi tạo 0.85 mỗi ván.

### 20.3 `check_time` (YS:5748–5822)
- Mỗi 512 lần gọi (gọi ở đầu search của main thread). `ponder` thì không dừng.
- Dừng ngay: movetime, nodes, `search_end && search_end <= elapsed`. Còn `elapsed > maximum || stopOnPonderhit` thì chỉ đặt `search_end` (làm tròn giây).
- `set_search_end` (TM:496–522): tính từ thời điểm **ponderhit**: `t1 = elapsed_from_ponderhit`, `t2 = minimum (+ offset nếu không isFinalPush)`, `search_end = round_up(max(t1, t2))` quy về startTime.

**Áp dụng CLP:**
- Điều kiện trận của user: 150 ms/nước, 6 s + 0.4 s byoyomi, 1 s/nước. Chép:
  1. Nhóm hệ số **fallingEval / timeReduction / instability / bestMoveEffort** (SF, đã kiểm chứng nhiều).
  2. Chặn 1 nước hợp lệ (CLP hiếm, nhưng rẻ).
  3. Byoyomi: `time < 1.2*byoyomi` thì dùng hết byoyomi (trừ delay).
  4. Logic **search_end** chỉ có ý nghĩa nếu server làm tròn giây; với byoyomi tính theo ms thì đặt RoundUpToFullSecond = false.
- Ở 150 ms/nước cố định (movetime) thì toàn bộ phần này vô hiệu: chỉ `check_time` với chu kỳ đủ dày (512 node ở 0.6 Mnps là ~1 ms, ổn). Đảm bảo overhead an toàn.
- **Elo:** TM kiểu SF so với TM đơn giản: +15–40 ở TC có ngân sách (6s+0.4s). **A** cho trận 6s+0.4s.

---

## 21. Lazy SMP

- Không đa dạng hóa depth (comment YS:1653–1665: SF10 bỏ "helper thread đi trước", điều này làm yếu ở TC ngắn; có thể thêm lại khi rootDepth nhỏ).
- Đa dạng hóa: aspiration `delta += threadIdx % 8`; NMP `R -= threadIdx & 1`.
- Dùng chung: TT, **continuation history, pawn history, correction history** (atomic relaxed, theo NUMA node). Main/capture/lowPly/contCorr là riêng thread.
- **Bỏ phiếu chọn thread** (TH:538–598):
  - `minScore = min` điểm root của các thread; `votes[move] += score - minScore + 14`.
  - Nếu best hiện tại là decisive chính xác: chỉ đổi sang thread decisive có |score| lớn hơn (mate ngắn hơn) cùng dấu.
  - Ngược lại: đổi nếu thread mới decisive chính xác, hoặc (`!is_loss(new)` và (`vote` lớn hơn, hoặc bằng và PV dài hơn)).
  - Không áp dụng khi `limits.depth`, `limits.mate`, hoặc search bị bỏ qua.
- Thread lấy best thì xuất lại PV nếu khác main.

**CLP:** Kijin có Lazy SMP. Kiểm tra: (1) chia sẻ cont/corr history (giảm bộ nhớ, tăng học, SF +5–10 ở 4+ thread); (2) bỏ phiếu đúng công thức; (3) delta theo threadIdx; (4) NMP R theo thread lẻ. **B** (4 thread là điều kiện trận nên đáng).

---

## 22. Ponder, MultiPV, xuất, từ bỏ

- `ponder_candidate`: nếu PV chỉ có 1 nước, `extract_ponder_from_tt` probe TT sau bestMove; nếu không có thì dùng `pv[1]` của iteration trước (YS:6186–6239).
- `ponderhit`: ghi `ponderhitTime` **trước** khi đổi cờ ponder (YS:376–385).
- Khi search xong nhưng còn ponder/infinite: `sleep(1)` thay vì busy-wait (YS:1240–1266).
- `ResignValue`: chỉ khi điểm root chính xác (không inexact) (YS:1374–1392).
- ConsiderationMode: PV đi theo TT cho tới khi gặp lặp (YS:6052–6119).

**CLP:** tùy giao thức clp-ep. **C**.

---

## 23. Những "viên ngọc nhỏ" khác

1. `followPV` (YS:2635–2638, 3557, 3833): chỉ trên dòng PV của iteration trước (cho từng pvIdx). Tắt IIR và (ở PV node) quiet pruning. Tránh pruning nông làm vỡ PV cũ. **B**.
2. **Ghi TT eval ngay khi evaluate** (YS:3141–3142): con trỏ cho các lần probe sau và đánh dấu "đã chạy mate1ply". **A**.
3. Khi bị chiếu, `staticEval = (ss-2)->staticEval` (YS:3085). **A** (rẻ).
4. TT cutoff **trước** `goto moves_loop` khi bị chiếu. **A**.
5. `bestValue = futilityValue` khi futility prune quiet (YS:3867–3868), để fail-low trả về giá trị chặt hơn -INF. **A**.
6. Qsearch: `bestValue = max(bestValue, min(alpha, futilityBase))` khi SEE prune. **A**.
7. Lazy evaluate: chỉ cập nhật accumulator khi thật sự cần (YS:2641–2685). Với eval tay của Kijin, có thể làm "eval lười": tính phần material (incremental) trước, mobility/king-zone chỉ khi cần cho pruning. **B**.
8. Danh sách nước đã search 32 > 64 (đo). **A**.
9. `mainHistory *= 729/1024` mỗi go, `lowPlyHistory = 102` mỗi go. **A**.
10. Partial sort 2 phần tử. **C**.
11. Root stable_sort + `score = -INF` cho nước không PV. **A** (nếu chưa có).
12. Entry mate depth+6; secondary aging của entry mate. **A/B**.
13. `value_draw` jitter ±1 cho điểm lặp (nếu áp dụng 0 cho lặp 2 lần trong cây). **B**.
14. Thứ tự root: thắng tuyên bố > book > search. CLP: "prelude" (thả L/P ở hàng 2) có thể bỏ qua search, sinh nước cố định hoặc dùng book mini. **C**.
15. `NODES_LIMIT_OUTPUT = 10M` cho in fail-high/low, `PvInterval` 300 ms: tránh nghẽn I/O. **C**.
16. `do_move` tăng `nodes` relaxed, không dùng lock. **A** (hiệu năng).
17. Xác thực TT move bằng `pseudo_legal` + `legal` (cả trong MovePicker và GHI check), và `to_move()` kiểm tra quân ở from. Với CLP: kiểm tra quân top, hướng, chiều cao chồng, tay. **A** (đúng đắn).
18. `cutNode` không bao giờ true ở PV node (assert YS:2550). Quy ước truyền cutNode: LMR luôn gọi con với cutNode=true; full-depth / re-search gọi con với `!cutNode`; PV search gọi với false; singular search giữ nguyên `cutNode`; ProbCut gọi `!cutNode`. **A**.

---

## 24. Danh sách kiểm tra ưu tiên cho Kijin

Thứ tự đề xuất (mỗi mục = 1 thay đổi + 1 SPRT). Elo là ước lượng thô ở các TC của trận.

### Ưu tiên A (làm trước)
1. [ ] **Luật lặp CLP đúng trong search**: đếm lần xuất hiện trong do_move (cửa sổ 16–32 ply, giới hạn pliesFromNull); lần thứ 3 → `mate_in(ply)` cho bên đang đi; "mọi nước đều lặp → hòa"; ở root không coi lặp với lịch sử trước root là kết thúc. *(tính đúng đắn)*
2. [ ] **SEE đúng cho chồng quân** (giá trị = tổng chồng; LVA theo đơn vị di chuyển; x-ray L/P và X theo hướng; thả lên ô trống hoặc chồng mình). *(nền tảng)*
3. [ ] **Reduction đơn vị 1/1024** + bảng log `22.44·ln` + hàm `reduction()` (+948, non-improving ×197/512).
4. [ ] **Continuation history** (ss-1, -2, -3, -4, -6; `[inCheck][capture]`; piece gồm hướng) + **capture history** + `update_all_stats` / `update_quiet_histories` / `update_continuation_histories` với đủ hằng số; bỏ killer khi cont hist chạy tốt. *(+40–80)*
5. [ ] **MovePicker**: chấm quiet `2main + 2pawn + ch0..ch3 + ch5 + check bonus 16384 (SEE ≥ -75) + lowPly`; good capture `see ≥ -score/18`; partial sort `-3560·d`; good quiet > -14000; bad capture **sau** quiet; legal lười ở select; sinh thả quân lười. *(+10–20, +nps)*
6. [ ] **Pruning nông đầy đủ** (§13): LMP `(3+d²)/(2-imp)`, history prune `-4136·d`, lmrDepth + history/lmr_divisor, futility parent `119·lmrDepth + 164 + 90·(eval > alpha)`, SEE quiet `-23·lmrDepth²`, capture futility + SEE `177·d`. *(+30–60)*
7. [ ] **LMR đầy đủ** (§17) với **chặn `moveCount*65`** (ví dụ min(moveCount, 48)); doDeeper/doShallower; cutoffCnt; statScore; allNode scale; reduction 1–2 ply ngay cả khi không LMR. *(+30–70)*
8. [ ] **Correction history** (B-key, minor T/S/K/X, nonPawn[c], hand-key, cont-corr 2/4/6) + dùng |cv| trong RFP/LMR/singular. *(+30–80, eval tay)*
9. [ ] **Singular extension + multi-cut + negative extension (-3)**, `depth++` khi singular; `is_shuffling` có cả xoay qua lại. *(+20–50)*
10. [ ] **mate1ply** cho CLP (thả + đi, 4 hướng, chỉ khi TT miss, cả trong qsearch), lưu TT depth+6. *(+20–50)*
11. [ ] **Qsearch theo YaneuraOu** (§16): TT, stand-pat trộn 441/583, futilityBase +306, `moveCount > 2`, SEE `alpha - futilityBase`, SEE -74, fail-high trộn 462/562. *(+15–30)*
12. [ ] **Static eval/improving**: bị chiếu dùng (ss-2), opponentWorsening, hindsight depth ±1, evalDiff → mainHistory. *(+10–20)*
13. [ ] **TT**: bit bên đi trong index, thay thế `depth - 8·age`, ghi `+2·pv > depth-4`, giữ ttMove, ghi eval ở Step 5, prefetch trong do_move, cutoff `cutNode == (v >= beta) || depth > 4`. *(+10–25)*
14. [ ] **NMP/RFP/razoring/IIR** đúng điều kiện (§9): chỉ cutNode, `+365 - 13d`, priorNMPFailHigh, R theo `(eval-beta)/256`, verification d ≥ 16; RFP trộn beta, `(!ttMove || ttCapture)`; razoring chỉ all-node; IIR `!followPV && !allNode && d ≥ 6`. *(+15–30)*
15. [ ] **Aspiration kiểu mới**: delta = 5 + thread%8 + mss/10193 quanh averageScore (EMA theo effort); `beta = alpha` khi fail low; ×1.367; depth - failedHighCnt - failHighRecovery. *(+10–20)*
16. [ ] **Time management** (fallingEval, timeReduction, instability, bestMoveEffort, 1 nước → 500 ms, byoyomi push) cho TC 6s+0.4s. *(+15–40 ở TC đó)*
17. [ ] Các viên ngọc A ở §23 (bestValue = futilityValue, mate depth+6, mainHistory ×729/1024 mỗi go, list 32, TT cutoff trước khi xử lý chiếu…).

### Ưu tiên B
18. [ ] ProbCut (beta + 241 - 64·imp, d - 5/3, qsearch trước) + small ProbCut (beta + 428). *(+10–30)*
19. [ ] Double/triple extension + ttMoveHistory + giới hạn `(ply > rootDepth)`. *(+5–15)*
20. [ ] Kiểm tra GHI khi TT cutoff ở depth ≥ 7; penalize entry bound sai hướng; secondary aging cho mate. *(+3–10, ổn định với luật lặp-thua)*
21. [ ] Thế ưu/thế kém (cùng bàn, tay ⊇) → ±VALUE_SUPERIOR. *(+5–15)*
22. [ ] Pawn history (theo B-key), lowPly history, fail-low prior bonus đầy đủ. *(+5–15)*
23. [ ] Lazy SMP: chia sẻ cont/corr/pawn history; bỏ phiếu `score - min + 14`; NMP R theo thread lẻ. *(+5–15 ở 4 thread)*
24. [ ] seekMate (750 + 220000/d²), forgottenMate, dừng sớm khi tìm thấy mate `(MATE - v + 2)·5/2 < d`. *(+3–10)*
25. [ ] SPRT bỏ check extension sau khi có singular. *(±)*
26. [ ] followPV; `depth -= 3` sau khi alpha được nâng (thay cho -2); mẹo `inc`; fail-high trộn `(v·d + beta)/(d+1)`. *(+5–10)*
27. [ ] Eval lười (chỉ tính phần đắt khi cần). *(+nps)*

### Ưu tiên C
28. [ ] ponder_candidate, sleep thay busy-wait, PvInterval, ResignValue, prelude bằng nước cố định.
29. [ ] Threat-by-lesser trong ordering (YaneuraOu thử bản tốt và không mạnh lên; với CLP có thể khác, thử muộn).
30. [ ] Sort AVX-512, partial sort 2 phần tử.

### Cảnh báo khi port
- **Không chép `r -= moveCount*65` nguyên xi** (CLP có moveCount rất lớn).
- Mọi margin tính theo `PawnValue = 90` phải scale theo thang điểm Kijin.
- Bảng `reductions` phải có kích thước ≥ số nước tối đa của CLP.
- History `[piece][to]` phải gồm hướng; nếu không, các nước thả cùng ô nhưng khác hướng sẽ dùng chung một thống kê.
- Ghi TT khi có excludedMove là sai. Lưu eval **chưa correct**.
- Ở root không dùng mate1ply (MultiPV) và không coi lặp với vị trí trước root là kết thúc ngay (chỉ khi đạt đúng lần thứ 3 theo luật).
