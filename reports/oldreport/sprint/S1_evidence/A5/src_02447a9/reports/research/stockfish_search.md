# Stockfish: search, move ordering, time, TT, threads, testing. Thu hoạch kỹ thuật cho Kijin

Nguồn đọc: `external/Stockfish/src` (bản dev 2026, copyright 2004-2026). Các file đọc trọn vẹn: `search.cpp` (2378 dòng), `search.h`, `movepick.cpp/.h`, `history.h`, `timeman.cpp`, `tt.cpp/.h`, `thread.cpp`, `evaluate.cpp`, `tune.h`. Từ `position.cpp` chỉ đọc `see_ge`, `is_draw`, `is_repetition`, `upcoming_repetition` và phần prefetch trong `do_move`. Ngoài ra đọc `tests/*.sh`, `tests/testing.py` và các workflow CI (`games.yml`, `matetrack.yml`, `sanitizers.yml`). Phần web gồm fishtest wiki, các commit log của SF và engine-testing-guide (nguồn ở cuối file).

Quy ước:
- `file:line` trỏ vào `external/Stockfish/src`.
- Đơn vị giá trị là **internal units của SF**: `PawnValue=208`, `Knight=781`, `Bishop=825`, `Rook=1276`, `Queen=2538` (`types.h:198-202`). Muốn chuyển một hằng số sang thang điểm của Kijin thì nhân với `(giá trị tốt của Kijin)/208`.
- Reduction `r` trong LMR tính theo **1/1024 ply**.
- Elo ước lượng là con số **cho cờ vua** (fishtest, theo trí nhớ và lịch sử commit), chỉ để xếp ưu tiên. Với CLP con số thật phải đo bằng SPRT.
- Ưu tiên: **A** = làm ngay, lợi lớn và chắc chắn. **B** = làm sau khi có A. **C** = tinh chỉnh nhỏ hoặc rủi ro.

**Nhận xét tổng quát quan trọng:** bản SF này **không còn killer move, countermove, check extension, optimism hay PSQT-blend**. Tất cả đã được thay bằng: continuation history nhiều tầng, correction history, singular extension và một LMR "chấm điểm" bằng hàng chục số hạng. Kijin hiện có killers và check extension; sau khi có contHist và SE thì nên SPRT việc bỏ chúng (xem mục 10).

---

## 0. Khung dữ liệu nền (cần có trước mọi thứ)

### 0.1 Search Stack (`search.h:116-133`)
Mỗi ply giữ `pv, continuationHistory*, continuationCorrectionHistory*, ply, currentMove, excludedMove, staticEval, statScore, moveCount, inCheck, ttPv, ttHit, followPV, cutoffCnt, reduction, priorNMPFailHigh`. Mảng stack được cấp `MAX_PLY+10` phần tử, `ss = stack+7`, nên truy cập được `ss-7 .. ss+2`. Các phần tử `ss-1..ss-7` có `continuationHistory` trỏ vào một **sentinel** `continuationHistory[0][0][NO_PIECE][0]`, và `staticEval = VALUE_NONE` (`search.cpp:295-307`). Nhờ vậy không cần kiểm tra biên khi đọc `(ss-6)->...`.
- **CLP:** làm y hệt. Sentinel chính là "NO_PIECE" của Kijin.

### 0.2 Mã hóa nước đi 16 bit (gem)
SF đánh chỉ số butterfly history bằng `move.raw()` 16 bit (`history.h:127`, `UINT_16_HISTORY_SIZE=65536`).
- **CLP:** `from` gồm 81 ô cộng ≤10 loại quân trên tay (thả quân), tức khoảng 91 giá trị. `to` có 81 ô. Hướng cuối có 4 giá trị. Tích 91·81·4 = 29 484 < 2^15, nên **một move CLP vừa 15–16 bit**. Nước xoay tại chỗ được mã `from==to` với hướng mới; "đi rồi xoay" được mã bằng hướng cuối.
- Hệ quả: dùng được một bảng `mainHistory[2][65536]` i16 (256 KB) giống hệt SF, và **drop tự động có chỉ số riêng** (from = mã loại quân trên tay). TT cũng chỉ cần 16 bit cho move. **A.**

### 0.3 StatsEntry và "gravity" (`history.h:70-77`)
```
clamped = clamp(bonus, -D, D);  v += clamped - v*|clamped|/D;
```
Giá trị tự bão hòa trong `[-D, D]` và không bao giờ tràn. Các giới hạn D trong SF:

| Bảng | D |
|---|---|
| butterfly (main) | 7183 |
| lowPly | 7183 |
| capture | 10692 |
| continuation | 30000 |
| pawn | 8192 |
| correction | 1024 |
| ttMoveHistory | 8192 |

Kiểu dữ liệu là `i16`. **A.** Nếu Kijin đang dùng history kiểu `+= d*d` rồi chia đôi thì nên thay bằng công thức này.

### 0.4 Khởi tạo history (`search.cpp:699-722`, `334-338`)
- Lúc `ucinewgame`: `mainHistory=-5`, `captureHistory=-731`, `correctionHistory=-5`, `pawnHistory=-1292`, `continuationHistory=-553`, `ttMoveHistory=-40`, `contCorrHist=5`. Giá trị âm ban đầu nghĩa là "nước chưa biết thì hơi xấu".
- Đầu mỗi lệnh `go`: `lowPlyHistory.fill(105)` và **`mainHistory *= 720/1024`** (lão hóa giữa các nước). Các bảng còn lại giữ nguyên giữa các nước. **B.**

---

## 1. Iterative deepening và aspiration (`search.cpp:278-657`)

### 1.1 Aspiration quanh averageScore, rộng theo meanSquaredScore (`384-387`, `426-446`)
- Cửa sổ ban đầu: `delta = 5 + threadIdx%8 + |meanSquaredScore|/11172`, `alpha = avg - delta`, `beta = avg + delta`, với `avg = rootMoves[pvIdx].averageScore` (EMA, không phải điểm của vòng trước).
- Khi fail low: `beta = alpha; alpha = bestValue - delta; failedHighCnt=0`.
- Khi fail high: `alpha = max(beta - delta, alpha); beta = bestValue + delta; ++failedHighCnt`.
- Sau mỗi lần thất bại: `delta += 49*delta/128` (nhân khoảng 1.38).
- **Giảm độ sâu khi fail high:** `adjustedDepth = max(1, rootDepth - failedHighCnt - failHighRecovery - 3*(searchAgainCounter+1)/4)`.
  - `failHighRecovery = (failedHighCnt+1)/2 + 2` sau một vòng có fail high ở PV đầu, và giảm 2 mỗi vòng sau đó (`396`, `452-453`).
  - `searchAgainCounter++` khi time manager báo `increaseDepth=false` (đã dùng hơn 50% thời gian dự kiến), tức là lặp lại cùng độ sâu thay vì tăng (`364-365`, `630`).
- **Vì sao tốt:** điểm EMA ổn định hơn điểm của một vòng. Độ rộng tự thích nghi theo độ biến động. `threadIdx%8` làm mỗi thread có cửa sổ khác nhau, tăng đa dạng cho Lazy SMP.
- **CLP:** eval biến động mạnh vì drop tạo đòn chiến thuật. Nên thay hằng số 11172 bằng hằng tương ứng với thang điểm của Kijin, rồi tune. **A** (Kijin đã có aspiration, chỉ cần nâng cấp).

### 1.2 EMA theo effort cho averageScore và meanSquaredScore (`1466-1491`)
Với `N` = số node của root move ở lần này, `E_prev` = effort trước đó:
```
w = clamp(32*N*2 / (2N + 3*E_prev), 12, 24)          (tức 37.5%..75%)
avg = (value*w + avg*(32-w))/32
w_mss = min(w,16);  mss = (value*|value|*w_mss + mss*(32-w_mss))/32
```
**B.**

### 1.3 Thứ tự root move (`411`, `505`, `1494-1528`)
Mọi root move trừ PV có `score=-INF`. Sau mỗi lần search, `std::stable_sort` đưa nước tốt mới lên đầu và giữ nguyên thứ tự cũ cho phần còn lại. So sánh: `score`, nếu bằng thì so `previousScore` (`search.h:150-152`). Root không có sắp xếp nào khác: lần đầu theo thứ tự movegen, và MovePicker ở root vẫn chạy (TT move = `rootMoves[pvIdx].pv[0]`, `825`).
- **CLP:** với 1000–2000 root move, nên sắp xếp ban đầu bằng qsearch hoặc static eval của từng nước, kiểu YaneuraOu. Có thể giữ toàn bộ thứ tự root bằng stable sort như SF. **B.**

### 1.4 Đếm bestMoveChanges (`1521-1522`)
`++bestMoveChanges` khi một nước khác nước đầu (moveCount>1) trở thành PV ở pvIdx 0. Dùng cho time management (mục 7).

### 1.5 Mate an toàn khi search bị dừng (`455-562`)
- Không tin điểm thua "exact" từ một lần search bị abort; rollback về PV và điểm của vòng trước (`abortedLossSearch`, `forgottenMate`).
- Không thay một mate ngắn hơn đã tìm ở vòng trước.
- **CLP:** không có hòa, mate quyết định ván. Nên làm. **B.**

### 1.6 lastIterationIdxPV / followPV (`378`, `776-779`)
`ss->followPV` đúng khi đường đi hiện tại trùng PV của vòng trước. Trên các node này IIR bị tắt (`1072`) và quiet move không bị prune nếu node là PV (`1214`). Đây là cách bảo vệ PV khỏi bị cắt nhầm. **B.**

### 1.7 Chế độ seekMate (`347`, `389-390`)
`seekMate` bật khi `|previousScore| >= 750 + 220000/rootDepth²` (khoảng 3.6 tốt). Khi bật:
- tắt razoring, small-ProbCut và SE;
- RFP chỉ áp dụng khi `depth<6` (thay cho 19);
- NMP `R -= R/2`;
- LMR: `r += (givesCheck ? -r : r)/4`, tức là giảm reduction cho nước chiếu và tăng cho nước không chiếu.

Comment của SF ghi rõ "không tune, không phục vụ sức mạnh" (chỉ để tìm mate). **CLP:** đây là game không hòa và có tsume (mate bằng drop). Khi đã thắng lớn, việc **kết liễu nhanh** quan trọng, vì ván kéo dài sẽ có nguy cơ lặp lần 3 hoặc lỗi. **B/C.**

---

## 2. Node khởi đầu trong `search()` (`727-997`)

| # | Kỹ thuật | Vị trí | Hành vi chính xác | CLP | Ưu tiên |
|---|---|---|---|---|---|
| 2.1 | Upcoming repetition (cuckoo) | `742-747`, `position.cpp:1612` | `if alpha<0 && upcoming_repetition → alpha=value_draw`, rồi `if alpha>=beta return`. | Trong CLP lặp lần 3 là **thua cho bên tạo ra nó**, nên ý nghĩa đảo ngược (xem 2.3). Không chép. | C |
| 2.2 | Draw randomization | `143` | `value_draw = VALUE_DRAW - 1 + (nodes & 2)` dao động ±1 để tránh "mù lặp 3". | CLP không có hòa nên bỏ. Ý tưởng "nhiễu nhỏ để phá đối xứng" vẫn dùng ở 6.9. | – |
| 2.3 | Is_draw / repetition | `792-794`, `position.cpp:1586-1596` | SF coi 1 lần lặp sau root là hòa (`repetition < ply`). | **CLP:** đếm số lần xuất hiện = lịch sử ván + trong cây. Nước tạo lần thứ 3 thì người vừa đi thua, xét **trước** chiếu hết (`ref/rule.md` §8.2). Trong search: con trả `+MATE`-like cho bên phải đi (tức người đi thua); tốt nhất là **lọc ngay trong move loop** để không tốn node. Xem thêm GHI ở 4.3. | A |
| 2.4 | Mate distance pruning | `801-804` | `alpha=max(mated_in(ply),alpha); beta=min(mate_in(ply+1),beta); if alpha>=beta return alpha`. | Giữ nguyên. | A |
| 2.5 | Hindsight depth adjust | `872-875` | `priorReduction = (ss-1)->reduction` (reduction LMR mà cha đã áp cho nước này). Nếu `priorReduction>=3 && !opponentWorsening` thì `depth++`. Nếu `priorReduction>=2 && depth>=2 && staticEval + (ss-1)->staticEval > 166` thì `depth--`. | Sửa sai LMR "nhìn lại" mà không phải search lại. Rẻ. | B |
| 2.6 | improving / opponentWorsening | `868-869`, `1067` | `improving = staticEval > (ss-2)->staticEval`. `opponentWorsening = staticEval > -(ss-1)->staticEval`. Sau NMP: `improving |= staticEval >= beta`. Khi đang bị chiếu thì `staticEval = (ss-2)->staticEval`. | Như SF. Lưu ý trong CLP thả quân làm eval nhảy, nhưng so sánh ply-2 vẫn hợp lý. | A |
| 2.7 | evalDiff → history của nước trước | `990-997` | Nếu nước trước quiet và không bị chiếu: `evalDiff = clamp(-(prevSE+SE), -191, 177) + 60`. Cập nhật `mainHistory[~us][prevMove] << evalDiff*10`. Nếu `!ttHit`: `pawnHistory << evalDiff*14`. | Dạy history bằng biến thiên eval tĩnh, gần như miễn phí. Áp cho cả drop và xoay (đều là quiet). | B |

---

## 3. Correction history (gem lớn nhất về eval). **A**

### 3.1 Tính (`95-116`)
```
cv = 14120*pawnCorr[queenExists] + 9650*minorCorr + 12401*(nonPawnW + nonPawnB)
   + (prev move hợp lệ ? 8335*CCH(ss-2) + 8337*CCH(ss-4) + 6237*CCH(ss-6) : 76511)
staticEval = clamp(raw + cv/131072, ±TB_range)
```
Trong đó `CCH(ss-k) = (*(ss-k)->continuationCorrectionHistory)[piece_on(prevTo)][prevTo]`, tức cặp (nước ở ply−k, nước ở ply−1).

### 3.2 Cập nhật (`118-140`, `1649-1658`)
Điều kiện: cuối node, `!inCheck && !(bestMove là capture) && (bestValue > staticEval) == bool(bestMove)`.
- Hướng sai số phải khớp với bound: nếu fail low thì chỉ được kéo eval xuống; nếu có bestMove thì chỉ được kéo lên.
- `bonus = clamp((bestValue - staticEval)*depth*(bestMove?12:19)/128, ±256)`, rồi áp `1057*bonus/1024`.
- Trọng số: pawn `×1`, minor `×144/128`, nonpawn mỗi màu `×179/128`, cont(ss−2) `×124/128`, cont(ss−4) `×70/128`, cont(ss−6) `×32/128`.
- Có thêm một lần cập nhật trong multicut (`1298-1304`): `bonus = clamp((value-SE)*704/1024, ±256)*1098/1024`.

### 3.3 Dùng ở đâu (ngoài việc sửa eval)
- RFP margin `+ |cv|/187260` (`1015`).
- LMR `r -= |cv|/25622` (`1341`).
- SE margins `corrValAdj = |cv|/201447` (`1276`).

Nghĩa là |cv| lớn = eval không chắc, nên prune và reduce ít hơn.

### 3.4 Lưu ý
- TT lưu **eval chưa sửa** (`858`, `1647`) để không cộng correction hai lần.
- Các bảng correction **chia sẻ giữa các thread** (atomic relaxed, kích thước theo số thread, `history.h:189-256`).

### 3.5 CLP
Cần tìm "khóa cấu trúc" tương ứng với pawn/minor/nonpawn:
1. **Hand key**: Zobrist của quân trên tay hai bên. Đây là khóa quan trọng nhất cho game có thả quân, vì eval sai hệ thống theo thành phần quân trên tay.
2. **Khóa vùng vua** của từng bên (quân trong 3×3 hoặc 5×5 quanh vua).
3. **Khóa quân theo màu** (giống nonPawn White/Black).
4. Một khóa cho loại quân "tốt" nếu CLP có.
5. Continuation correction `[piece][to]`; với drop thì `piece` = loại quân được thả.

Kích thước mỗi bảng khoảng 65536 × (số thread lũy thừa 2). Ước lượng trong cờ vua +20–40 Elo tổng; với CLP có thể hơn, vì NNUE non trẻ nên sai hệ thống nhiều. Chi phí: vài lần đọc cache (SF prefetch trong `do_move`, `position.cpp:1105-1109`, `search.cpp:669-671`).

---

## 4. Transposition table (`tt.cpp`, `tt.h`, `search.cpp:819-931`)

### 4.1 Cấu trúc (`tt.cpp:38-109`)
- Entry 8 byte gồm `depth8, genBound8 (5 bit gen + 2 bit bound + 1 bit pv), move16, value16, eval16`.
- Cluster 32 byte gồm 3 entry và **một u64 chứa ba khóa 21 bit**. Tra khóa bằng một phép SWAR (`tt.cpp:272-288`): `matches = (keyXors - KeyLsb) & ~keyXors & KeyMsb`.
- Index tính bằng `mul_hi64(key, clusterCount)` (`310`), nên không cần kích thước lũy thừa 2.
- `depth8 == 0` nghĩa là ô trống; depth được offset bởi `DEPTH_NONE=-3`.
- **CLP:** move 16 bit vừa (0.2), và eval/value i16 vừa. Với 256 MB có khoảng 25 triệu entry. Kijin 0.6 Mnps × 4 thread × 1 s chỉ ra khoảng 2.4 triệu node, nên TT không phải nút cổ chai, nhưng 3-way cluster và bit pv vẫn đáng làm. **A.**

### 4.2 Thay thế và ghi (`tt.cpp:114-153`, `266-305`)
- Khi probe miss, chọn nạn nhân có `depth8 - 8*relative_age` nhỏ nhất.
- Ghi đè khi: `bound==EXACT || khóa khác || d + 2*pv > oldDepth - 4 || entry cũ khác generation`.
- **Giữ TT move cũ** nếu nước mới là none và khóa trùng.
- **Secondary aging:** nếu không ghi đè được, entry cũ có depth ≥ 5, không EXACT và giá trị decisive thì `depth8--`. Comment ghi rằng điều này quan trọng cho việc tìm mate sơ cấp.
- Generation 5 bit, `new_search()` tăng mỗi lệnh `go`.
- `penalize(1)` (`search.cpp:922-930`): TT đủ sâu nhưng bound chỉ sai hướng (Case B, depth>5) thì giảm depth của entry đi 1.
- **Ghi eval ngay** khi vừa tính static eval mà TT miss: `write(VALUE_NONE, BOUND_NONE, DEPTH_UNSEARCHED, eval)` (`858`). Lần sau gặp lại chỉ cần đọc eval từ TT (eval NNUE đắt).
- Qsearch cũng ghi tương tự khi stand-pat cắt (`1769-1771`).
- **B.**

### 4.3 TT cutoff (`877-920`)
- Điều kiện: non-PV, không có excludedMove, `ttDepth > depth - (ttValue <= beta)`, bound phù hợp, và **`(cutNode == (ttValue >= beta) || depth > 4)`**. Ở độ sâu thấp chỉ cắt khi loại node khớp với hướng cắt.
- Khi cắt bằng fail high và có ttMove: thưởng quiet history `142*depth`, và phạt contHist của nước trước `-2240` nếu nước trước là quiet sớm (`moveCount<5`).
- **Chống GHI:** khi `rule50 < 96` và `depth>=7` và có ttMove không decisive, SF thử đi ttMove, probe TT của vị trí con, và chỉ trả cutoff nếu TT con cũng đồng ý (`902-916`). Khi `rule50 >= 96` thì không cắt TT (`900`).
- **CLP (quan trọng):** luật lặp 3 lần khiến giá trị phụ thuộc đường đi (graph history interaction, GHI). Có hai lựa chọn:
  - (a) **XOR số lần xuất hiện hiện tại (0/1/2) vào Zobrist key** để TT tách các vị trí "đã từng xuất hiện" khỏi vị trí mới. Gần như miễn phí, vì chỉ các vị trí trong chu kỳ bị ảnh hưởng.
  - (b) Như SF: không cắt TT khi vị trí hiện tại đã xuất hiện ≥1 lần trong lịch sử ván hoặc cây, và hạ giá trị mate đọc từ TT trong trường hợp đó (tương tự `value_from_tt` hạ mate theo rule50, `1933-1967`).

  Nên làm (a), cộng thêm phần "verify con" ở depth≥7 (là B). **A.**
- **value_to_tt / value_from_tt** (`1925-1967`): chuẩn hóa mate theo ply. Bắt buộc.

### 4.4 Dùng TT value làm eval (`847-850`, `1751-1754`)
Nếu bound cho phép (`ttValue > eval` và bound có LOWER, hoặc ngược lại) thì `eval = ttValue`. Biến `eval` này (không phải `staticEval`) được dùng cho razoring, RFP và NMP. **A**, rẻ.

### 4.5 ttPv (`827`, `1636-1637`)
- `ss->ttPv = PvNode || (ttHit && tt.is_pv)`, lưu vào bit pv của TT.
- Khi node fail low thì `ttPv |= (ss-1)->ttPv`: nước của đối thủ có lẽ tốt, nên vị trí này "thuộc cây PV".
- Dùng ở: RFP bị tắt khi ttPv; LMR `+958` trước pruning rồi `-(3188 + 986*PvNode + 889*(ttValue>alpha) + (ttDepth>=depth)*(834+933*cutNode))` sau do_move; SE `depth >= 6+ttPv`, `singularBeta` hạ thêm khi `ttPv && !PvNode`; TT ưu tiên giữ entry pv (`+2*pv`).
- **A/B.**

---

## 5. Pruning trước move loop

| # | Kỹ thuật | Vị trí | Điều kiện và công thức | Vì sao tốt | CLP | Elo (cờ vua) | Ưu tiên |
|---|---|---|---|---|---|---|---|
| 5.1 | Razoring | `1002-1003` | `allNode && eval < alpha - 339*depth && !seekMate` thì **trả thẳng qsearch** (không verify). | Node ALL có eval quá thấp thì search sâu cũng không cứu được. | Trong CLP drop có thể tạo đe dọa mà qsearch (chỉ capture) không thấy. Bắt đầu với margin lớn (≈2 tốt × depth) và tune. | +3–8 | B |
| 5.2 | Reverse futility (child) | `1007-1019` | `!ttPv && depth < (seekMate?6:19) && eval >= beta && (!ttMove \|\| ttCapture) && !is_loss(beta) && !is_win(eval)`. `mult = min(45+4d, 87) - 20*!ttHit`. `margin = mult*d - (2790*improving + 316*opponentWorsening)*mult/1024 + \|cv\|/187260`. Nếu `eval - margin >= beta` thì trả **`(702*beta + 322*eval)/1024`** (trộn, không trả eval thô). | Độ sâu tối đa rất cao (19). Giá trị trả về được kéo về phía beta để giảm "điểm ảo". | Áp dụng. Điều kiện `(!ttMove \|\| ttCapture)`: nếu TT move là quiet (có thể là drop đe dọa) thì không cắt. | +20–40 | A |
| 5.3 | Null move | `1022-1065` | `cutNode && SE + 50*priorNMPFailHigh >= beta - 13d - 46*improving + 390 && !excluded && npm(us) && ply >= nmpMinPly && beta >= -2028`. `R = 7 + d/3 + clamp((SE-beta)/261, 0, ply/2) - (threadIdx&1)`, và `R -= R/2` nếu seekMate. Fail high và không phải win: nếu `nmpMinPly \|\| depth<16` thì trả nullValue; ngược lại **verification**: `nmpMinPly = ply + 3*(d-R)/4`, search `(beta-1, beta, d-R)`, rồi reset. **Chỉ làm ở cutNode.** `priorNMPFailHigh`: đếm số anh em (cùng cha) đã null-cut; mỗi lần cộng 50 vào vế trái (cha reset ở `815`). | R động, verify ở độ sâu lớn chống zugzwang. Thread lẻ dùng R nhỏ hơn 1 để đa dạng hóa. | **Zugzwang trong CLP:** PAT (hết nước) là thua, nên zugzwang có thật khi **tay trống** và ít quân. Thay `npm(us)` bằng `hand(us) non-empty \|\| số quân không phải vua ≥ k`. Có quân trên tay thì gần như luôn có nước tốt để thả, nên NMP rất an toàn và có thể tăng R. | (Kijin đã có) điều chỉnh +5–15 | A (nâng cấp) |
| 5.4 | IIR | `1072-1073` | `!followPV && !allNode && depth >= 6 && !ttMove` thì `depth--`. Comment ghi rằng làm mạnh hơn thì scale kém. | Node không có TT move có thứ tự kém, nên rẻ hơn khi search nông rồi để ID lấp. | Áp dụng nguyên. | +3–10 | B |
| 5.5 | ProbCut | `1078-1117` | `probCutBeta = beta + 242 - 66*improving`. Điều kiện `depth >= 3 && !decisive(beta) && !(ttValue valid && ttValue < probCutBeta)`. MovePicker chỉ lấy capture có `see_ge(m, probCutBeta - SE)`. Với mỗi capture: qsearch null-window ở `probCutBeta`; nếu giữ được thì search `depth - (improving?5:3)` với `!cutNode`. Thành công thì ghi TT `LOWER, depth+1−...` và trả `value - (probCutBeta - beta)`. | Capture tốt cộng search nông vượt beta lớn thì cắt. | CLP: capture cả chồng quân (giá trị lớn) là ứng viên tốt. SEE phải tính giá trị **cả chồng**. | +5–15 | B |
| 5.6 | Small ProbCut | `1122-1125` | `ttBound LOWER && ttDepth >= depth-4 && ttValue >= beta+404 && !decisive && !seekMate` thì trả `beta+404`. Chạy cả khi bị chiếu (đặt sau `moves_loop:`). | Gần như miễn phí. | Áp dụng. | +2–5 | B |

---

## 6. Move loop (`1127-1570`)

### 6.1 LMR base (`55-58`, `79-84`, `1170-1179`, `1900-1903`)
```
reductions[i] = int(2872/128 * ln(i))                   // ≈ 22.44*ln i
reduction(imp,d,mc) = R[d]*R[mc] + !imp * R[d]*R[mc]*193/512 + 961   // đơn vị 1/1024 ply
r -= 532 if PvNode;  r += 958 if ttPv
```
`lmrDepth = newDepth - r/1024` (dùng cho pruning).
- **CLP:** moveCount có thể tới 1500, và `ln(1500)≈7.3`. Bảng reductions phải có kích thước ≥ MAX_MOVES của CLP (khoảng 2048–4096). Nhờ log-log nên reduction tăng chậm và không bùng nổ. Kijin đã có log-log; nên chuyển sang **đơn vị 1/1024** để cộng được nhiều số hạng nhỏ. **A.**

### 6.2 Pruning ở độ sâu thấp (Step 15, `1183-1248`)
Điều kiện chung: `!root && npm(us) && !is_loss(bestValue)`.
- **LMP** (`1186-1187`): `if moveCount >= (3 + d²)/(2 - improving)` thì `mp.skip_quiet_moves()`. Ví dụ d=1 cho 2 (hoặc 4 nếu improving), d=5 cho 14 (hoặc 28). **CLP:** con số này cực nhỏ so với 1500 nước. Đó chính là điểm mạnh: phần đuôi drop sẽ không bao giờ được xem ở độ sâu thấp. Nhưng nó cũng đòi hỏi **thứ tự quiet và drop thật tốt** (mục 8). Cân nhắc nhân hằng số theo log(số nước) và tune. **A.**
- **Capture hoặc nước chiếu:**
  - Futility capture (`1198-1205`): `!givesCheck && lmrDepth < 8 && SE + 234 + 238*lmrDepth + PieceValue[captured] + 117*captHist/1024 <= alpha` thì bỏ qua.
  - SEE (`1209-1212`): `margin = 173*depth + captHist*33/1024`; nếu `!see_ge(move, -margin)` thì bỏ qua. Có bảo vệ: không prune hy sinh quân cuối cùng khi `alpha<0` (tránh stalemate; trong CLP PAT thì thua, nên cần nghĩ lại điều kiện này).
- **Quiet** (`1214-1247`), chỉ khi `!followPV || !PvNode`:
  - `history = (961*ch0 + 923*ch1 + 1012*pawnHist)/1024`; nếu `history < -4346*depth` thì bỏ qua (**continuation history pruning**).
  - `history += 69*mainHist/32`; `lmrDepth += history / lmr_divisor(depth)` với `lmr_divisor = 2989 + 6*(d-9)*(d-8)` (d≤16). History tốt thì lmrDepth lớn, nên ít bị prune.
  - **Futility parent:** `!inCheck && lmrDepth < 12 && SE + 112*lmrDepth + 86*(SE>alpha) + 152 <= alpha` thì nâng `bestValue = max(bestValue, futilityValue)` (nếu không phải win) rồi bỏ qua.
  - SEE quiet: `lmrDepth = max(lmrDepth,0)`; nếu `!see_ge(move, -25*lmrDepth²)` thì bỏ qua.
  - **CLP:** drop vào ô bị tấn công có SEE âm và bị prune rất rẻ. Đây là bộ lọc drop hiệu quả nhất. Cần `see_ge` cho drop (mục 9). **A.**

### 6.3 Singular extension, multicut, negative extension (Step 16, `1262-1320`)
Điều kiện: `!root && move==ttMove && !excluded && depth >= 6 + ttPv && ttValue valid && !decisive && (ttBound & LOWER) && ttDepth >= depth-3 && !is_shuffling && !seekMate`.
```
singularBeta  = ttValue - (947*d + 970*(ttPv && !PvNode)*d)/1024
singularDepth = newDepth/2
value = search<NonPV>(excluded=move, singularBeta-1, singularBeta, singularDepth, cutNode)
```
- **value < singularBeta (singular):**
  - `doubleMargin = -2 + 191*Pv - 161*!ttCapture - corrValAdj - 383*ttMoveHistory/32768 - 37*(ply>rootDepth)`
  - `tripleMargin = 70 + 267*Pv - 198*!ttCapture + 79*ttPv - corrValAdj - 42*(ply>rootDepth)`
  - `extension = 1 + (value < sB - doubleMargin) + (value < sB - tripleMargin)`, tức tối đa **+3**. Kèm theo **`depth++` cho chính node** (`1285`).
- **Multicut:** `value >= beta && !decisive` thì `ttMoveHistory << -396 - 102*d`, cập nhật correction history nếu `value > SE`, và **trả value**.
- **Negative extension:** `ttValue >= beta || cutNode` thì `extension = -3`.
- Không có giới hạn double-extension theo số lần; bùng nổ được kìm bằng `(ply > rootDepth)` trong các margin và bằng `min(-r/1024, ply<2*rootDepth ? 2 : 0)` trong LMR.
- `ttMoveHistory` (`1593`): ở non-PV, `bestMove == ttMove ? +948 : -786`. Đây là thống kê toàn cục "TT move có đáng tin không", dùng để điều chỉnh doubleMargin.
- **is_shuffling** (`161-168`): không SE cho nước "đi tới đi lui" (`from == to` của nước ply−2, và nước ply−2 cũng là lui của ply−4), khi `rule50 >= 10 && repWindow >= 6 && ply >= 20`. Comment ghi rằng tham số không được tune.
- **CLP:** SE là thay thế tự nhiên cho check extension. Rất nên làm, nhưng cần TT tốt (mục 4). Với drop: TT move có thể là drop; SE vẫn áp dụng. Thêm `is_shuffling` kiểu CLP: xoay qua lại tại chỗ, hoặc đi tới đi lui, khi ply lớn. Elo cờ vua khoảng +20–40 (cả cụm). **A** (sau TT và history).

### 6.4 LMR đầy đủ (Step 18, `1332-1415`)
Sau `do_move`, theo thứ tự:
```
if ttPv:   r -= 3188 + 986*PvNode + 889*(ttValue>alpha) + (ttDepth>=depth)*(834 + 933*cutNode)
r += 696
r -= 70*moveCount
r -= |cv|/25622
if cutNode: r += 4267 + 1031*!ttMove
if ttCapture: r += 1057
if (ss+1)->cutoffCnt > 1: r += 257 + 1061*(cutoffCnt>2) + 1154*allNode
else if move == ttMove: r -= 1909
statScore = capture ? (973*PieceValue[captured] + 124*captHist)/128
                    : (2236*mainHist + 1160*ch0 + 1082*ch1)/1024
r -= statScore*429/4096
if !capture && !decisive(alpha): r += 3*clamp(alpha - eval, -64, 96)
if allNode: r += r*268/(256*depth + 286)
if seekMate && r>0: r += (givesCheck ? -r : r)/4
if depth >= 2 && moveCount > 1:
    d = max(1, newDepth + min(-r/1024, ply < 2*rootDepth ? 2 : 0)) + PvNode
    ss->reduction = newDepth - d
    value = -search<NonPV>(-(alpha+1), -alpha, d, cutNode=true)
    if value > alpha:
        newDepth += (d < newDepth && value > bestValue + 58) - (value < bestValue + 8)
        if newDepth > d: value = -search<NonPV>(..., newDepth, !cutNode)
        update_continuation_histories(ss, piece, to, 1305)   // thưởng "sống sót LMR"
```
Các điểm cần ghi nhớ:
- **cutoffCnt** (`1552`): đếm số lần node con fail high (`+= extension<2 || PvNode`). Con hay cắt nghĩa là node này "dễ", nên reduce mạnh hơn.
- **LMR có thể kéo dài**: r âm thì `d` có thể lớn hơn `newDepth` tối đa 2, nhưng chỉ khi `ply < 2*rootDepth`.
- **doDeeper / doShallower** quyết định độ sâu của lần search lại.
- Step 19 (`1418-1427`): khi không áp LMR (moveCount==1 ở non-PV, hoặc depth<2): nếu `!ttMove` thì `r += 1244`; search `newDepth - (r > 5114) - (r > 5309 && newDepth > 2)`.
- Step 20 (`1432-1446`): PV search đầy đủ. Nếu là ttMove và `ttDepth>1` (hoặc decisive), thì `newDepth = max(newDepth, 1)` để không rơi vào qsearch.
- **CLP:** statScore cho drop dùng `mainHist[drop-index] + ch0 + ch1`, tự nhiên. Với capture chồng quân, `PieceValue[captured]` = giá trị cả chồng. Elo cờ vua: statScore +10–20, cutNode/cutoffCnt/ttPv mỗi cái vài Elo, deeper/shallower +3–5. **A** (statScore, cutNode, ttPv) và **B** (phần còn lại).

### 6.5 Cập nhật best (Step 22, `1534-1564`)
- **Tie-break ngẫu nhiên** (`1534-1537`): `inc = (value == bestValue && ply+2 >= rootDepth && (nodes & 14) == 0 && !win)`. Nước có điểm bằng đôi khi được đẩy lên làm best. Giúp đa dạng và tránh lặp lại cùng một nước. **C.**
- **Alpha raise thì giảm depth** (`1558-1559`): ở PV, khi alpha tăng mà chưa beta cut, nếu `3 < depth < 12 && !decisive` thì **`depth -= 3`** cho các nước còn lại. Mạnh và lạ. **B.**
- **Fail-high blend** (`1577-1578`): `bestValue = (bestValue*depth + beta)/(depth+1)` khi không decisive. **B.**
- **Mate/PAT** (`1583-1584`): `!moveCount` thì `excluded ? alpha : inCheck ? mated : DRAW`. **CLP: PAT thua**, nên luôn trả `mated_in(ply)` (trừ trường hợp excluded).

### 6.6 Cập nhật history cuối node (`1586-1629`, `1971-2070`)
**update_all_stats** (có bestMove):
```
bonus = min(133d - 85, 1379) + 378*(best==ttMove) + 38*(ss-1)->statScore/1024
bonus += bonus * (#quiets + #captures searched)/256        // node khó thì thưởng nhiều hơn
malus = min(968d - 235, 2244)
best là quiet: update_quiet_histories(best, bonus*903/1024)
               actualMalus = malus*1168/1024; với mỗi quiet đã search: actualMalus *= 922/1024; phạt -actualMalus
               (nước search sau bị phạt nhẹ hơn: malus giảm dần ~0.9^k)
best là capture: captHist[pc][to][captured] << bonus*1423/1024
nước trước là quiet và là nước đầu tiên (moveCount == 1 + ttHit) và bị refute: contHist(ss-1) << -malus*704/1024
mọi capture đã search (không phải best): captHist << -malus*1380/1024
```
**update_quiet_histories:**
- `main += b`
- `lowPly[ply<5] += b*734/1024`
- `contHist(b*795/1024)`
- `pawnHist += b*(b > -5 ? 1056 : 423)/1024` (bất đối xứng: thưởng mạnh, phạt nhẹ)

**update_continuation_histories** (`2029-2053`):
- Các ply và trọng số `{1:511, 2:345, 3:151, 4:257, 6:203}` (ply 5 bị bỏ).
- `multiplier = [95,98,113,108,123,119][positiveCount]`, với positiveCount = số entry trước đó đang dương. Đây là "history consistency": các tầng cùng đồng ý thì update mạnh hơn.
- `entry << b*w*mult/65536 + 73*(i<2)`. Khi bị chiếu chỉ cập nhật 2 tầng đầu.
- **Continuation history** có chiều `[inCheck][capture][piece][to]` cho tầng cha (`679`): bảng con được chọn theo việc nước trước là capture hay không, và có đang bị chiếu không.

**Thưởng nước trước khi node fail low** (`1597-1619`), nếu nước trước là quiet:
```
scale = -235 - prevStatScore/109 + min(59d, 431) + 200*(prevMoveCount > 8)
      + 152*(!inCheck && bestValue <= SE - 111) + 153*(!prevInCheck && bestValue <= -prevSE - 64)
scale = max(scale, 0)
scaled = min(148d - 83, 1217) * scale
contHist(ss-1) << scaled*286/16384;  main[~us] << scaled*212/32768;  pawnHist << scaled*329/8192
```
Nếu nước trước là capture thì `captHist << 847`.

**CLP:**
- `piece` trong contHist và captHist = **loại quân × hướng** (4 hướng), hoặc chỉ loại quân nếu bảng quá lớn. Ước lượng: khoảng 2×14 loại × 4 hướng = 112 "piece" × 81 ô = 9072. Bảng con `[9072][9072]` i16 = 165 MB cho một tầng, **quá lớn**. Vì vậy:
  - Tầng ngoài (nước trước) dùng `[pieceType(+color)][to]` không có hướng. Tầng trong có thể có hướng.
  - Hoặc bỏ hướng ở cả hai tầng: 28×81 = 2268, và 2268² × 2 byte ≈ 10 MB mỗi bảng, ×4 (inCheck×capture) = 41 MB. Chấp nhận được và nên chia sẻ giữa các thread như SF (`continuationHistory` nằm trong `SharedHistories`).
- **Drop** dùng `piece` = loại quân được thả, `to` = ô thả. Cờ drop có thể đi vào bảng `[isDrop]` riêng thay cho `[capture]`. Gợi ý: `continuationHistory[inCheck][prevKind]` với `prevKind ∈ {quiet, capture, drop}`.
- **Pawn history → "hand history"**: `[handKey & mask][piece][to]`. Thành phần quân trên tay quyết định rất nhiều nước nào tốt. **B**, nhưng có thể là gem riêng của CLP.
- **lowPlyHistory** `[ply<5][move16]`, cộng vào điểm sắp xếp `8*lph/(1+ply)`. Hữu ích ở root với 1500 nước. **B.**
- Elo cờ vua: contHist 1/2 ply +30–50, các tầng 4/6 +5–10, các trọng số và gravity vài Elo, pawnHist +5–10.

---

## 7. Time management (`timeman.cpp`, `search.cpp:577-631`, `2115-2142`)

### 7.1 Phân bổ ban đầu (`timeman.cpp:48-166`, chế độ sudden death + increment)
```
mtg = 50 (hoặc movestogo); nếu time < 1 s: mtg = time*0.05
timeLeft = time + inc*(mtg-1) - overhead*(2+mtg)
originalTimeAdjust (một lần mỗi ván) = 0.3272*log10(timeLeft) - 0.4141
optConstant = min(0.0029869 + 0.00033554*log10(time_s), 0.004905)
maxConstant = max(3.3744 + 3.0608*log10(time_s), 3.1441)
optScale = min(0.012112 + (ply + 3.22713)^0.46866 * optConstant, 0.19404*time/timeLeft) * originalTimeAdjust
maxScale = min(6.873, maxConstant + ply/12.352)
optScale *= 1 + 0.9*min(timeAdvantage, 0)     // đang ít giờ hơn đối thủ thì dùng ít thời gian hơn
optimum = optScale*timeLeft;  maximum = max(optimum, min(0.8097*time - overhead, maxScale*optimum))
ponder: optimum *= 1.25
```

### 7.2 Quyết định dừng sau mỗi vòng (`577-631`)
```
nodesEffort = effort(bestMove)*100000/totalNodes
fallingEval = clamp((11.48 + 2.30*(prevAvgScore - score) + 1.1*(iterValue[i-4] - score))/100, 0.576, 1.728)
timeReduction = clamp(lerp(rootDepth - lastBestMoveDepth, 4.96→0.639, 18.79→1.712), 0.629, 1.544)
reduction = (1.468 + prevTimeReduction)/(2.284*timeReduction)
totBestMoveChanges = totBestMoveChanges/2 + Σ_threads bestMoveChanges
instability = 1.077 + 2.229*totBestMoveChanges/numThreads
highBestMoveEffort = clamp(lerp(nodesEffort, 75800→0.969, 104510→0.714), 0.693, 0.838)
totalTime = optimum * fallingEval * reduction * instability * highBestMoveEffort
(chỉ có 1 nước hợp lệ: totalTime ≤ 500 ms)
stop nếu elapsed > min(totalTime, maximum) || đã có mate-in-3 || bị mated-in-2
increaseDepth = elapsed <= 0.50*totalTime
```
- `iterValue[4]` là vòng đệm điểm của 4 vòng trước.
- `check_time` chạy mỗi 512 lần gọi search: dừng nếu `elapsed > maximum` hoặc chạm `movetime`.

### 7.3 CLP
Hai trong ba mức thi đấu là **movetime cố định** (150 ms, 1 s). Ở đó chỉ cần dùng gần hết thời gian, trừ overhead, và kiểm tra thời gian đủ dày. Ở 150 ms, mỗi lần check cách nhau 512 node, khoảng 1 ms ở 0.6 Mnps, vậy là ổn. Nên cho phép **dừng sớm** khi chỉ có 1 nước hợp lệ hoặc khi đã tìm thấy mate.

Với **6 s + 0.4 s byoyomi** thì cần TM thật:
- Byoyomi là phần "dùng hoặc mất", nên **luôn dùng gần hết byoyomi** (trừ overhead).
- Ngân sách tối ưu: `opt = byo - overhead + main/(K≈15–25 nước còn lại)`.
- Nhân `opt` với các hệ số fallingEval, instability, effort như SF.
- Trần cứng: `max = byo - overhead + min(main*0.3, maxScale*opt_main)`.
- Khi đã hết `main`, chỉ còn byoyomi: dừng tại `byo - overhead`, không dùng thời gian mềm.
- Kijin hiện có TM đơn giản. Phần effort và instability đáng khoảng +10–30 Elo ở TC có đồng hồ. **A** cho byoyomi-TM, **B** cho effort/instability.

---

## 8. MovePicker (`movepick.cpp`)

### 8.1 Các stage (`30-43`, `287-362`)
Thứ tự: `TT → INIT → GOOD_CAPTURE → GOOD_QUIET → BAD_MOVES` (bad captures trước, rồi bad quiets). Riêng `QSEARCH`, `EVASION` và `PROBCUT` mỗi cái một danh sách.
- **Capture** (`229-231`): `value = captHist[pc][to][capturedType] + 7*PieceValue[captured]`. Sắp xếp toàn bộ.
  - Good capture khi **`see_ge(m, -value/18)`**: ngưỡng SEE phụ thuộc vào chính điểm history và MVV, nên một capture có history tốt được phép SEE âm một chút. Số còn lại bị dời vào vùng bad.
- **Quiet** (`233-259`):
  ```
  v = 2*main + 2*pawnHist + ch0 + ch1 + ch2 + ch3 + ch5      // ch4 không dùng
  v += PieceValue[pt] * 20 * ([from bị quân rẻ hơn tấn công] - [to bị quân rẻ hơn tấn công])
  v += 8*lowPly/(1+ply)  (ply<5)
  v += 16384 nếu nước chiếu (to ∈ check_squares(pt)) && see_ge(m, -75)
  ```
  - `partial_insertion_sort(limit = -3560*depth)`: chỉ sắp xếp các nước có điểm ≥ ngưỡng, phần đuôi để nguyên thứ tự.
  - Good quiet khi `value > -14000`; còn lại vào BAD_MOVES (sau bad captures).
- **Evasion** (`261-267`): capture lấy `PieceValue + 2^28`; quiet lấy `main + ch0`.
- **skip_quiet_moves** (`364-368`): bỏ cả các quiet đang chờ lẫn bad quiets.
- AVX-512 sorter cho 16 phần tử là tối ưu vi mô, không cần.

### 8.2 CLP
- **Sinh drop theo stage riêng hoặc lazy.** Với 1000–2000 nước mà phần lớn là drop, việc sinh và chấm điểm tất cả quiet tốn kém, và thường bị lãng phí vì TT move hoặc good capture đã cắt. Gợi ý thứ tự: `TT → good captures → board quiets (đi/xoay) → drops → bad`.
  - Có thể chấm drop chỉ bằng `main[drop16] + ch0 + ch1` (rẻ). Thêm đặc trưng: "thả vào ô bị quân rẻ hơn tấn công thì phạt", "thả tạo chiếu thì thưởng", "thả gần vua địch thì thưởng".
  - **partial sort với ngưỡng `-k*depth`** là bắt buộc khi danh sách dài: gần như O(n) ở độ sâu thấp. **A.**
- **Threat-by-lesser** (`194-203`, `248-249`): chạy khỏi ô bị quân rẻ hơn tấn công thì thưởng, đi vào ô đó thì phạt. CLP cần bảng threat theo cấp giá trị quân. Với chồng quân, giá trị là giá trị cả chồng. **B.**
- **Rotation** là quiet: dùng chỉ số `from==to` với hướng mới. Threat-by-lesser của xoay luôn là 0 cho `to-from`, nhưng có thể thưởng nếu xoay tạo tấn công mới.
- **Check bonus 16384 có điều kiện SEE**: trong CLP, nước chiếu bằng drop rất nhiều. Nên giữ điều kiện SEE và có thể giảm bonus. **B.**

---

## 9. SEE (`position.cpp:1479-1582`)
- Thuật toán swap kiểu null-window `see_ge(m, threshold)`:
  - `swap = V(to) - thr` (nếu < 0 thì false); `swap = V(from) - swap` (nếu ≤ 0 thì true).
  - Sau đó luân phiên lấy kẻ tấn công rẻ nhất, thêm x-ray (bishop/rook/queen) sau mỗi lần nhấc quân, áp ràng buộc pin (`pinners & occupied`), và xử lý vua: nếu đối phương còn kẻ tấn công thì đảo kết quả.
- Nước đặc biệt (castling, promotion, en passant) được coi như "SEE = 0" (`1484-1485`).
- **CLP:**
  1. **Drop:** `V(to) = 0` (ô trống, hoặc xem quy tắc thả lên chồng nếu luật cho phép). Quân "đi" là quân được thả, `occupied` không bỏ bit `from`. Cùng thuật toán. **Không được** coi drop là SEE=0 như SF, nếu không sẽ mất toàn bộ khả năng lọc drop vô ích.
  2. **Chồng quân:** giá trị bị ăn = **tổng cả chồng**. Kẻ tấn công trong chồng: chỉ quân đỉnh tấn công (theo luật). Khi đỉnh đi, quân dưới có lộ ra không? Kiểm tra `ref/rule.md`. Nếu có thì đó là "x-ray dọc chồng".
  3. **Quân trượt một tia theo hướng (lance-like):** khi nhấc một quân khỏi tia thì thêm lance phía sau nếu hướng của nó trỏ tới ô `to`. Cần bảng tấn công theo hướng.
  4. Bắt quân xong có được thêm quân vào tay không? SEE truyền thống bỏ qua phần này; shogi engine cũng bỏ qua. Có thể cộng một phần giá trị "quân vào tay" vào V nếu luật CLP cho tù binh dùng lại.
- **A** (SEE đúng cho drop và chồng quân là nền của futility, LMP, qsearch).

---

## 10. Quiescence search (`search.cpp:1672-1898`)

| Bước | Vị trí | Hành vi |
|---|---|---|
| TT cutoff | `1728-1730` | Non-PV, `ttDepth >= DEPTH_QS(0)`, bound phù hợp thì trả ngay. |
| Static eval + correction | `1738-1761` | Như search; TT value thay eval nếu bound cho phép. Bị chiếu thì `bestValue = -INF` (không stand-pat). |
| Stand pat | `1764-1773` | `bestValue >= beta` thì trả **`(478*bestValue + 546*beta)/1024`** và ghi TT eval-only nếu miss. |
| futilityBase | `1778` | `SE + 316`. |
| Picker | `1788` | Chỉ capture (cộng phong cấp hậu). Bị chiếu thì sinh evasion. **Không có nước chiếu quiet trong qsearch.** |
| **moveCount pruning** | `1806-1809` | Nếu `!givesCheck && to != prevSq (không phải recapture) && futilityBase không phải loss`: **`moveCount > 2` thì continue**. Nghĩa là ngoài recapture và nước chiếu, qsearch chỉ xét **2 capture đầu tiên**. |
| Futility | `1811-1819` | `futilityBase + V(captured) <= alpha` thì `bestValue = max(bestValue, futilityValue)`, continue. |
| SEE futility | `1822-1826` | `!see_ge(m, alpha - futilityBase)` thì `bestValue = max(bestValue, min(alpha, futilityBase))`, continue. |
| Bỏ quiet | `1830-1831` | Khi bị chiếu và đã có nước không thua (`!is_loss(bestValue)`), bỏ evasion quiet. |
| SEE cứng | `1834-1835` | `!see_ge(m, -74)` thì continue. |
| Mate / stalemate | `1870-1884` | Hết nước khi bị chiếu thì `mated_in(ply)`. Stalemate chỉ kiểm tra trong điều kiện vật chất rất hẹp. |
| Fail-high blend | `1886-1887` | `bestValue > beta` thì `(482*bv + 542*beta)/1024`. |
| Ghi TT | `1891-1893` | `DEPTH_QS`, bound LOWER hoặc UPPER, eval chưa sửa. |

**CLP:**
- **moveCount > 2** là cực mạnh khi có nhiều capture (chồng quân, nhiều quân trượt). **A.**
- **Nước chiếu bằng drop**: SF đã bỏ check trong qsearch. Với CLP, mate bằng drop là chiến thuật chủ đạo. Gợi ý cần SPRT:
  - (a) qsearch ply đầu (depth 0) thêm **drop chiếu có SEE ≥ 0**, giới hạn N nước.
  - (b) Hoặc một **mate-in-1 / tsume 1–3 ply** riêng (kiểu `mate1ply` của YaneuraOu) gọi ở node gần lá. Đây có lẽ hiệu quả hơn.
- **PAT = thua**: khi qsearch không có capture, không biết bên đi có hết nước không. Nhưng nếu tay có quân và có ô trống thì luôn có nước (drop). Chỉ kiểm tra "có nước hợp lệ nào" khi **tay trống và ít quân**: một phép kiểm tra rẻ cho trường hợp hiếm, tương tự điều kiện hẹp của SF ở `1880-1882`.
- Vấn đề "đang bị chiếu thì không stand-pat": giữ nguyên.

---

## 11. Lazy SMP (`thread.cpp`, `search.cpp`)

| Kỹ thuật | Vị trí | Hành vi | CLP | Ưu tiên |
|---|---|---|---|---|
| Đa dạng hóa thread | `search.cpp:384`, `1031` | Aspiration `delta += threadIdx%8`; NMP `R -= threadIdx&1`. | Kijin 4 thread: thêm 2 dòng này. | B |
| **Shared histories** | `history.h:201-256`, `thread.cpp:205-217` | Correction history, pawn history và **continuation history** được chia sẻ giữa các thread trong một NUMA node (atomic relaxed, không khóa). Kích thước correction và pawn = base × `next_power_of_two(#threads)`. butterfly, capture và lowPly vẫn riêng từng thread. | Rất hợp với bảng contHist lớn của CLP (mục 6.6): tiết kiệm RAM và giúp các thread học lẫn nhau. Kiểu `i16` với atomic relaxed, chấp nhận race. | B |
| Best thread voting | `thread.cpp:339-390` | `votes[move] += score - minScore + 14`. Nếu best đang decisive thì chỉ thay bằng decisive dài hơn về abs (mate ngắn hơn). Ngược lại chọn thread mới nếu nó decisive, hoặc (không thua và vote cao hơn, hoặc bằng vote nhưng PV dài hơn). Không chọn khi giới hạn `depth` (`search.cpp:252`). | Áp dụng nguyên. +3–10 Elo ở 4 thread. | B |
| bestMoveChanges cộng mọi thread | `search.cpp:597-601` | Instability tính trên tất cả thread. | Như trên. | B |
| Khởi động | `thread.cpp:292-337` | Root move, vị trí và limits được copy cho từng thread; non-main vào thẳng `iterative_deepening`. TT clear đa luồng (`tt.cpp:202-232`). | – | C |
| Sau search | `search.cpp:255-256` | `bestPreviousScore` và `bestPreviousAverageScore` lấy từ best thread, dùng cho TM nước sau. | – | B |

---

## 12. Eval glue (`evaluate.cpp`)
- `v = nnue; v += material*v/90649` (material = `521*pawns + npm`), tức eval lớn hơn khi còn nhiều quân. Sau đó `v -= v*rule50/189`, rồi clamp vào ngoài vùng TB (`50-65`).
- **Không còn optimism và PSQT blend** trong bản này. NNUE trả `positional/OutputScale`, chọn layer-stack bucket theo cấu hình vật chất (`network.cpp:150-176`).
- `to_cp` dùng mô hình WDL: `cp = 100*v/a(material)` (`uci.cpp:580-589`). Thang cp được chuẩn hóa để 100cp ≈ 50% thắng.
- **CLP:**
  - Scale theo tổng vật chất trên bàn và trên tay là hợp lý (thả quân làm tăng tính chiến thuật).
  - Bỏ rule50.
  - Nên **chuẩn hóa thang eval của Kijin** sao cho 1 "tốt" ≈ một giá trị cố định, để các hằng số của SF chuyển đổi được, hoặc đơn giản là để SPSA tune trên thang của Kijin.
  - **C.**

---

## 13. Tune infrastructure (`tune.h`)
- Macro `TUNE(var...)` biến một biến `int` (đã bỏ `const`) thành UCI option, với range mặc định `[0, 2v]` (hoặc `[2v, 0]` nếu âm), hoặc `SetRange(min,max)`. Có thể kèm hàm post-update (ví dụ tính lại bảng `reductions`). `UPDATE_ON_LAST()` để cập nhật một lần sau option cuối.
- **CLP:** làm tương tự với `setoption` trong giao thức clp-ep: một bảng `struct Param{const char* name; int& v; int min,max;}`. Bản release biên dịch thành `constexpr`. Tham số ban đầu bằng 0 thì không tune được (default range `[0,0]`), nên đặt range thủ công. **A** (hạ tầng cho SPSA).

---

## 14. Danh sách gem nhỏ (chưa nêu hoặc đáng nhấn mạnh)
1. Ghi eval vào TT ngay khi tính (`858`). Lần sau không phải chạy NNUE.
2. TT giữ TT move cũ khi ghi bound mới không có move (`tt.cpp:123-124`).
3. `penalize` entry TT "đủ sâu nhưng sai hướng" (`922-930`).
4. Secondary aging cho entry decisive (`tt.cpp:144-152`).
5. Trả `(702β + 322·eval)/1024` thay vì eval trong RFP; blend stand-pat và fail-high. Giảm lan truyền điểm ảo.
6. `priorNMPFailHigh`: anh em đã null-cut thì nới điều kiện NMP (`1023`, `1044`, `1061`).
7. `cutoffCnt` ở `ss+1` quyết định reduction của ss (`1352-1353`).
8. Malus giảm dần theo thứ tự search: `×922/1024` mỗi nước (`1998-2003`).
9. Bonus tăng theo số nước đã search: `bonus*(1 + n/256)` (`1991`).
10. Thưởng contHist "sống sót LMR" `+1305` (`1413`).
11. History consistency multiplier (`2034`).
12. TT cutoff ở depth thấp chỉ khi `cutNode == (ttValue>=beta)` (`884`).
13. ProbCut trả `value - (probCutBeta - beta)` (`1114`).
14. `depth++` cho chính node khi singular (`1285`); `depth -= 3` sau khi alpha tăng (`1559`).
15. Prefetch TT, correction và pawn-hist ngay trước `do_move` (`664-671`, `position.cpp:1105-1109`).
16. mainHistory lão hóa `×0.70` mỗi lệnh `go` (`336-338`).
17. Sentinel stack giúp bỏ kiểm tra biên (`298-304`).
18. `extract_ponder_from_tt` khi PV chỉ có 1 nước (`2359-2374`).
19. Một nước hợp lệ thì dùng tối đa 500 ms (`611-613`). Trong byoyomi CLP có thể trả lời ngay.
20. **Bench signature**: số node của `bench` là "chữ ký" của mỗi commit (`tests/signature.sh`). Thay đổi non-functional phải giữ nguyên chữ ký.

---

## 15. Checklist triển khai theo ưu tiên (cho Kijin)

Mỗi bước là 1 commit và 1 cổng SPRT. Thứ tự đã tính đến phụ thuộc giữa các bước.

**Giai đoạn A, nền móng (ước lượng +150–300 Elo tổng nếu Kijin đang ở mức "PVS cơ bản")**
1. [ ] Hạ tầng: bench signature cố định (30–50 vị trí CLP, depth cố định, 1 thread); bảng tham số dạng `TUNE` qua `setoption`; đơn vị reduction 1/1024.
2. [ ] Mã hóa move 16 bit (drop và xoay có index riêng); `StatsEntry` gravity; khởi tạo history âm; mainHistory decay mỗi lệnh `go`.
3. [ ] **SEE chuẩn cho drop, chồng quân và lance theo hướng**, kèm unit test (so với brute-force swap list).
4. [ ] TT: cluster 3 entry với khóa 21 bit; bit pv; replacement `depth - 8*age`; điều kiện ghi `d + 2pv > old - 4`; giữ move cũ; ghi eval-only; eval lưu chưa sửa; **chống GHI cho lặp 3 lần (XOR occurrence-count vào key)**.
5. [ ] **Continuation history** ply 1, 2, 4, 6 (cộng 3 cho ordering), tách `[inCheck][prevKind]`, chia sẻ giữa các thread; công thức bonus và malus của `update_all_stats`; capture history `[piece][to][capturedType]` với giá trị chồng.
6. [ ] MovePicker: good/bad capture theo `see_ge(-v/18)`; quiet bằng tổ hợp history; partial sort `-k*depth`; stage drop lazy; `skip_quiet_moves`.
7. [ ] LMR nhiều số hạng: statScore, cutNode, ttPv, ttCapture, cutoffCnt, moveCount, allNode scaling, doDeeper/doShallower, thưởng post-LMR.
8. [ ] Pruning quiet: LMP `(3+d²)/(2-imp)`, contHist pruning `< -4346d`, futility parent với lmrDepth đã điều chỉnh theo history, SEE quiet `-25·lmrDepth²`; capture futility và SEE `-173d`.
9. [ ] **Correction history**: hand key, vùng vua, quân theo màu, continuation 2/4/6; dùng |cv| trong RFP, LMR và SE.
10. [ ] RFP mới (depth<19, blend return, `(!ttMove || ttCapture)`); NMP chỉ ở cutNode với điều kiện zugzwang kiểu CLP và verification depth≥16.
11. [ ] Qsearch: moveCount>2, futility và SEE futility, SEE −74, stand-pat blend; kiểm tra PAT rẻ khi tay trống.
12. [ ] **Singular extension, multicut, negative extension** (cần 4 và 5); rồi SPRT **bỏ check extension** và **bỏ killers**.
13. [ ] TM byoyomi đúng (mục 7.3); movetime dùng hết thời gian trừ overhead.

**Giai đoạn B, tinh chỉnh (+30–80 Elo)**
14. [ ] Aspiration theo averageScore và meanSquaredScore, giảm depth khi fail high, failHighRecovery.
15. [ ] ttPv lan truyền khi fail low; IIR; ProbCut (capture cả chồng); small ProbCut; razoring.
16. [ ] Hindsight depth adjust; evalDiff → history; thưởng nước trước khi fail low; lowPlyHistory; ttMoveHistory; priorNMPFailHigh.
17. [ ] TM effort, instability, fallingEval cho byoyomi; best-thread voting; đa dạng hóa thread; mate rollback.
18. [ ] Hand history (thay pawn history); threat-by-lesser trong ordering; check bonus có SEE.
19. [ ] Root ordering ban đầu bằng qsearch; followPV.
20. [ ] Mate-in-1/3 bằng drop (tsume nhỏ) gần lá. Ý tưởng shogi, rất đáng thử cho CLP.

**Giai đoạn C**
21. [ ] seekMate; is_shuffling (xoay qua lại); tie-break ngẫu nhiên; verify TT con ở depth≥7; `depth-=3` sau alpha raise; secondary aging; eval scale theo vật chất.
22. [ ] SPSA toàn bộ hằng số (mục 16.4) sau khi kiến trúc search ổn định.

---

## 16. Giao thức kiểm thử cho 1 PC 6 nhân / 12 luồng

Ràng buộc từ `CLAUDE.md`: tối đa 10/12 luồng; việc nặng chỉ chạy **thứ 2–6, 00:01–18:00**; mọi job phải gọi `tools/window.py`.

### 16.1 Kiểm thử chức năng (nhẹ, chạy bất cứ lúc nào), theo kiểu CI của SF
- **Bench signature** mỗi commit (`tests/signature.sh`): ghi `Bench: N` vào commit message. Thay đổi "không chức năng" phải ra cùng N.
- **Reprosearch** (`tests/reprosearch.sh`): hai chuỗi `newgame; position; go nodes X` lặp lại phải cho cùng số node, với X biến thiên theo 20 giá trị. Phát hiện history hoặc TT không được reset.
- **Perft** so với trọng tài (`rules-auditor`).
- **Ván debug** (`games.yml`): build có assert, đánh 8 ván siêu nhanh tự đấu (SF dùng `tc=4+0.04`, concurrency 4); grep "Assertion" hoặc "disconnect" phải rỗng. Thêm ThreadSanitizer cho SMP (`sanitizers.yml`). Với MSVC/clang-cl có thể dùng `-fsanitize=address`.
- **Matetrack** (`matetrack.yml`): bộ thế mate kèm số nước mate đã biết. Chạy ở `nodes 100000` với 1 và 4 thread; báo lỗi nếu mate sai, mate dài hơn, hoặc "mated" sai. Với Kijin: 4 thế trong `ref/mate.md` cộng bộ tsume tự sinh (thế mà Kijin search sâu xác nhận mate-in-N). Bắt buộc sau mọi thay đổi pruning, vì comment của SF nhắc nhiều lần "depth condition important for mate finding".

### 16.2 SPRT, các con số chuẩn
- Fishtest dùng **α = β = 0.05**, nên ngưỡng LLR là **±2.94**. Mô hình **pentanomial** chấm theo cặp ván cùng khai cuộc đổi màu.
- Bounds chuẩn của fishtest (theo log commit SF):
  - STC gainer `[0, 2]`
  - LTC gainer `[0.5, 2.5]`
  - non-regression / simplification `[-1.75, 0.25]` (cả STC lẫn LTC)
- STC fishtest là 10+0.1 với 1 thread, Hash 16. LTC là 60+0.6 với Hash 64. SMP là 8 thread. "Scaler" là 180+1.8 (VLTC), dùng cho tham số được đánh dấu `(*Scaler)`.
- Fishtest dùng **normalized Elo** (nElo), để thời lượng test chỉ phụ thuộc vào bounds chứ không vào tỉ lệ hòa. **Gem cho CLP:** vì gần như không có hòa, độ lệch chuẩn mỗi ván là 0.5, nên `nElo = (s-0.5)/0.5 · 400/ln10 ≈ (s-0.5)·695`, đúng bằng Elo logistic quanh 50%. Nói cách khác, **ở CLP nElo ≈ Elo**, và bounds `[0,2]` của fishtest sẽ cực đắt.
- Với engine trẻ, nên dùng bounds Elo thường (theo engine-testing-guide): gainer **[0, 10]** cho engine yếu hoặc tính năng lớn, **[0, 5]** cho tinh chỉnh; non-regression **[-10, 0]** hoặc **[-5, 0]**.

### 16.3 Số ván dự kiến
Ước lượng bằng xấp xỉ chuẩn, không hòa, σ² = 0.25/ván, Δs ≈ ΔElo/695. Pentanomial thường giảm khoảng 10–30%.

| Bounds (Elo) | Ván nếu Elo thật = elo1 | Ván nếu Elo thật = 2·elo1 | Gợi ý dùng cho |
|---|---|---|---|
| [0, 10] | ≈ 7 000 | ≈ 2 400 | tính năng lớn (mục 15 A) |
| [0, 5] | ≈ 28 000 | ≈ 9 500 | tinh chỉnh B/C, kết quả SPSA |
| [-10, 0] | ≈ 7 000 (Elo thật = 0) | – | đơn giản hóa (bỏ killers, bỏ check-ext) |
| [-5, 0] | ≈ 28 000 | – | đơn giản hóa tinh tế |

Đặt trần cứng khoảng 30–40k ván. Nếu chưa kết luận thì coi như thất bại và ghi vào `rejected.md`.

### 16.4 Time control và phân bổ máy
Kijin khoảng 0.6 Mnps/thread. Ba mức thi đấu (4 thread) tương ứng xấp xỉ 0.3 M / 2.4 M node mỗi nước (150 ms / 1 s), cộng TC đồng hồ.
- **STC gate (mặc định cho mọi thay đổi):** 1 thread mỗi engine, **Hash 16–32 MB**, **concurrency 8** (8 luồng, chừa 2 luồng). TC đề xuất **movetime 150 ms**, giống mức thi đấu thứ nhất, hoặc đồng hồ **2 s + 0.1 s byoyomi** nếu thay đổi chạm TM. Với khoảng 120 ply mỗi ván (cần đo lại), một ván mất khoảng 18 s, nên đạt khoảng **1 500 ván/giờ**. Một SPRT [0,10] mất khoảng 2–5 giờ.
- **LTC xác nhận** (bắt buộc cho thay đổi pruning/LMR lớn và cho mọi tham số SPSA, bài học "*Scaler" của SF): 1 thread, **movetime 600 ms** hoặc **6 s + 0.4 s byoyomi** (đúng mức thi đấu), concurrency 8, bounds [0, 5] hoặc [-5, 0] non-regression. Khoảng 400 ván/giờ.
- **SMP kiểm tra** (chỉ cho thay đổi thread hoặc TM): 4 thread mỗi engine, concurrency 1 (8 luồng), 6 s + 0.4 s. Chạy đêm qua 1–2 khung giờ.
- **Khai cuộc:** bộ cân bằng tự sinh của Kijin (không dùng `openings.txt` của Homei), mỗi thế 2 ván đổi màu (pentanomial). Thứ tự ngẫu nhiên, seed ghi lại.
- **Adjudication:** CLP không hòa, nên chỉ xử thắng sớm khi cả hai engine báo |eval| > ngưỡng lớn trong ≥ 8 ply liên tiếp (tiết kiệm thời gian), và đặt `max_ply` như quy ước harness.
- **Tiến độ vs Homei:** không dùng làm cổng, chỉ đo định kỳ (vài trăm ván) theo đúng điều kiện ở mục 2 của `CLAUDE.md`.

### 16.5 SPSA (theo phương pháp fishtest)
- Gradient ngẫu nhiên đồng thời. Mỗi iteration là **2 ván** (θ+cΔ vs θ−cΔ, cùng khai cuộc đổi màu).
- `c_k = c/(1+k)^γ`, `a_k = a/(A+1+k)^α`, `r_k = a_k/c_k²`, với **α = 0.602, γ = 0.101** (Spall chuẩn; fishtest mặc định theo trí nhớ). `A` khoảng 10% tổng số iteration (theo trí nhớ, cần kiểm lại).
- Người dùng chỉ cần khai báo cho từng tham số `start, min, max, c_end, r_end`, đánh giá tại `k = N/2 − 1` (fishtest wiki):
  - `c_end` = độ dịch làm thay đổi khoảng vài Elo (wiki: "θ ± cΔ gives a small, measurable Elo gap (≈ a few Elo)"). Thường bằng ~5–10% giá trị.
  - `r_end` khoảng 0.002 (mặc định fishtest).
- Không đổi được số ván sau khi khởi chạy, vì siêu tham số phụ thuộc N. Nếu sau vài nghìn ván tham số gần như không dịch thì dừng.
- **Cho Kijin:** nhóm 10–25 tham số liên quan (ví dụ toàn bộ LMR, hoặc toàn bộ pruning), STC 1 thread, concurrency 8 (4 cặp song song), **30k–60k ván** mỗi đợt (khoảng 20–40 giờ máy, nghĩa là 2–3 ngày làm việc trong khung giờ cho phép). Sau đó **SPRT LTC [0,5]** cho bộ giá trị mới so với cũ. Đợt SPSA phải lưu checkpoint θ để dừng lúc 18:00 và chạy tiếp ngày hôm sau.

---

## Nguồn
- Mã nguồn: `E:\all-code\Code1\CLP_engine\Kijin\external\Stockfish\src\*` (đọc trực tiếp), `tests/*`, `.github/workflows/{games,matetrack,sanitizers}.yml`.
- [Fishtest wiki: Creating my first test](https://github.com/official-stockfish/fishtest/wiki/Creating-my-first-test): TC 10+0.1, 60+0.6, scaler 180+1.8, ví dụ `<-1.75,0.25>`, tham số SPSA `c_end`, `r_end`, quy tắc 2 ván/iteration, range mặc định `[0,2v]`.
- [Fishtest wiki: Fishtest mathematics](https://github.com/official-stockfish/fishtest/wiki/Fishtest-mathematics): normalized Elo, pentanomial, chuẩn hóa `c_i` cho SPSA.
- [Fishtest docs: Mathematics](https://official-stockfish.github.io/docs/fishtest-wiki/Fishtest-Mathematics.html).
- [Engine testing guide: SPRT](https://dannyhammer.github.io/engine-testing-guide/sprt.html): bounds [0,10], [0,5], [-10,0], [-5,0], LLR ±2.94, TC 8+0.08.
- Log commit SF có `<0.00,2.00>` (STC), `<0.50,2.50>` (LTC), `<-1.75,0.25>` (non-regression), ví dụ [nextchessmove dev builds](https://m.nextchessmove.com/dev-builds/sf14/fa8b6add9df33cbdd279a3480df6c2cb2f43d6f8).
- [OpenBench wiki: SPRT and fixed-game workloads](https://github.com/AndyGrant/OpenBench/wiki/SPRT-and-Fixed%E2%80%90Game-Workloads).
- Ghi chú: các ước lượng Elo cho cờ vua và giá trị mặc định α/γ/A của SPSA là theo trí nhớ, không trích từ trang web đã tải được trong phiên này.
