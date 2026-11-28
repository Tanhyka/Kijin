# Fairy-Stockfish: những gì đáng học cho game thả quân (áp dụng cho Kijin / CLP)

Nguồn đọc (chỉ đọc): `Docs\all reference sources\Shogi engine\Fairy-Stockfish-master\src\` (nhánh dựa trên Stockfish 14, eval cổ điển + NNUE HalfKAv2 biến thể).
Tham chiếu dạng `file:dòng` đều tính trong thư mục `src\` đó.
Web: wiki của Fairy-Stockfish và variant-nnue-pytorch (mục 9).

Đơn vị điểm: Fairy dùng thang nội bộ của Stockfish (PawnValueEg = 208, ShogiPawn 90/100 MG/EG). Muốn đổi sang centipawn kiểu shogi thì nhân khoảng 100/90.

Ký hiệu `cth` = `captures_to_hand()` (là 1 với crazyhouse, shogi và mọi game "ăn quân vào tay"). Phần lớn tinh chỉnh dành riêng cho game thả quân trong Fairy chỉ là **nhân hoặc cộng thêm theo `cth`**. Danh sách các chỗ đó gần như chính là "bản đồ" những tham số mà game thả quân cần khác cờ vua.

---

## 0. Tóm tắt điều quan trọng nhất

1. **Luật lặp trong search** (`position.cpp:2806-2880`). Trong cây search, **chỉ cần lặp 1 lần (2-fold) sau root** là kết thúc ván ngay với giá trị `nFoldValue`, có tính đến chiếu liên tục. Trước root (lịch sử ván thật) thì phải đủ `nFoldRule` lần. Tori shogi dùng `nFoldValue = VALUE_MATE`: bên đang đến lượt **thắng**, tức là bên vừa đi để tạo lặp **thua**. Luật này trùng gần hết với "lặp lần 3 thì thua" của CLP. → Ưu tiên A.
2. **Giá trị quân trên bàn bị chia đôi, quân trong tay được cộng thêm một khoản cố định** (`psqt.cpp:246-349`). Quân càng rẻ thì khi nằm trong tay càng đáng giá hơn so với trên bàn: tốt trong tay ≈ 2,6 lần tốt trên bàn (MG), xe chỉ khoảng 1,07 lần. Kijin đang nhân cố định ×1.12 cho mọi loại quân, nên thô hơn. → A.
3. **King danger tính cả quân trong tay**: các ô thả được tính là ô có thể chiếu, có trọng số "kẻ tấn công trong tay", nhân với *mật độ vật chất* chứ không theo phase (`evaluate.cpp:626-664, 699-829`). → A.
4. **DropMobility**: +S(10,10) cho mỗi ô thả được ở nửa bàn đối phương mà địch không kiểm soát (`evaluate.cpp:642-643`). Mobility tổng nhân ×2 trong game thả quân (`evaluate.cpp:1559`). → B+.
5. **Search**: chỉ có vài hằng số nhân theo `cth`: aspiration ×2, SEE-prune capture nới thêm −120·depth, ProbCut +50, statScore/LMR nhạy hơn khoảng 43%. Quiet check drops được đưa vào qsearch ở ply đầu (`movegen.cpp:127-128`). → A/B.
6. **Một điểm yếu của Fairy nên tránh**: `mainHistory[from_to]` của nước thả **không có loại quân**, vì mọi drop có `from = SQ_NONE`. Kết quả là mọi drop vào cùng một ô dùng chung một ô history (`types.h:786-792`, `search.cpp:1896`). Kijin nên đánh chỉ số drop theo (loại quân, hướng, ô đến).

---

## 1. Luật lặp và kết thúc ván trong search (phần khớp nhất với CLP)

### 1.1 Gán `st->repetition` khi do_move. `position.cpp:2263-2280`
- Hành vi: sau mỗi `do_move`, engine quét lùi theo bước 2 ply, từ ply thứ 4 đến `end`, để tìm `key` trùng. Có hai cách chọn `end`:
  - Game có `captures_to_hand`: `end = st->pliesFromNull`, **quét toàn bộ lịch sử** từ null move gần nhất. Lý do: trong game thả quân không có nước nào thực sự không thể đảo ngược.
  - Cờ vua: `min(rule50, pliesFromNull)`.

  Nếu gặp key trùng: `st->repetition = i` (khoảng cách tính bằng ply), hoặc `-i` nếu lần xuất hiện trước đó cũng đã là lặp (khi đó đây là lần thứ 3).
- Hash có hand theo số lượng: `Zobrist::inHand[pc][n]`, và mỗi lần đổi số lượng thì `k ^= hand(pc,n-1) ^ hand(pc,n)` (`position.cpp:186-189, 1780-1784, 1811-1816`). Có thêm `key_after()` cho drop (`position.cpp:2509-2544`) để prefetch TT.
- Vì sao có ích: CLP không có nước không đảo ngược thật sự (bị ăn thì quân vào tay, rồi lại thả ra được), nên phải quét toàn bộ lịch sử. Lưu sẵn khoảng cách và dấu (2 lần hay 3 lần) trong `StateInfo` thì lúc vào node chỉ cần kiểm tra một số nguyên.
- CLP: Kijin nên lưu `repDist` (dương: lần 2, âm: lần ≥3) ngay trong `do_move`, quét theo bước 2 ply. Hash phải gồm: chồng quân (thứ tự trong chồng), hướng của quân xoay, số lượng từng loại trong tay, và trạng thái giai đoạn prelude nếu có. Chi phí là O(độ dài ván / 2) mỗi node. Có thể giới hạn bằng `pliesFromNull` như Fairy, vì null move cắt chuỗi lặp.
- Ưu tiên: **A**. Gần như không tốn gì, và bắt buộc để đúng luật.

### 1.2 Xử lý n-fold, chiếu liên tục và đuổi bắt khi vào node. `position.cpp:2806-2880`, gọi từ `search.cpp:717-719` và `search.cpp:1550-1552` (cả qsearch)
Thuật toán (đọc từng dòng):
```
if (n_fold_rule() && (st->repetition || moveRepetitionIllegal)) {
  end = cth ? pliesFromNull : min(rule50, pliesFromNull);
  if (end >= 4) {
    stp = st->previous->previous; cnt = 0;
    perpetualThem = perpetualCheckIllegal && st->checkersBB && stp->checkersBB;          // đối thủ (bên vừa đi) đang chiếu ta liên tục
    perpetualUs   = perpetualCheckIllegal && st->previous->checkersBB && stp->previous->checkersBB;
    chaseThem/chaseUs = ...  (xiangqi AXF)
    for (i = 4; i <= end; i += 2) {
      stp = stp->previous->previous;
      perpetualThem &= bool(stp->checkersBB);
      if (stp->key == st->key &&
          ++cnt + 1 >= (ply > i && !moveRepetition && !chaseUs && !chaseThem && !perpetualUs && !perpetualThem ? 2 : n_fold_rule()))
      {
        result = perpetual ? (!perpetualUs ? +MATE : !perpetualThem ? -MATE : DRAW)
               : chase     ? (...)
               : (nFoldValueAbsolute && stm==BLACK) ? -nFoldValue : nFoldValue;   // từ góc nhìn bên đang đến lượt
        result = convert_mate_value(result, ply);   // VALUE_MATE -> mate_in(ply)
        return true;
      }
      if (i + 1 <= end) perpetualUs &= bool(stp->previous->checkersBB); ...
    }
  }
}
```
Những điểm tinh tế:
- **`ply > i`**: nếu lần xuất hiện trước nằm *sau root* (trong cây search), **2-fold là đủ** để kết thúc ván với `nFoldValue`. Nếu lần trước nằm ở root hoặc trước root (lịch sử ván thật), phải đếm đủ `nFoldRule` lần. Đây là cùng một ý với "draw on 2-fold after root" của Stockfish, mở rộng cho trường hợp lặp có giá trị thắng/thua.
- Có chiếu liên tục hoặc đuổi bắt thì **không** dùng lối tắt 2-fold, mà phải đủ `n_fold_rule` lần. Lý do: phải xác định đúng ai là bên chiếu suốt chu kỳ.
- `perpetualThem` nghĩa là ở **mọi** vị trí trong chu kỳ mà ta đến lượt, ta đều bị chiếu, tức đối phương chiếu liên tục, và kết quả là ta thắng (`+MATE`). Nếu cả hai bên cùng chiếu liên tục thì hòa.
- Kết quả là `mate_in(ply)` hoặc `mated_in(ply)`: điểm mate thật, có tính khoảng cách ply. Nó được lưu vào TT như điểm mate bình thường. **Không có xử lý graph-history-interaction (GHI) riêng**, ngoài mẹo "rule50 ≥ 90 thì không cắt TT" (`search.cpp:813`), vốn gần như vô dụng trong game thả quân.
- Cấu hình liên quan (`variant.cpp`):
  - Shogi: `nFoldRule=4`, `nFoldValue=DRAW`, `perpetualCheckIllegal=true` (`variant.cpp:819-825`, `1249-1261`).
  - Minishogi: `nFoldValue=-VALUE_MATE` với `nFoldValueAbsolute=true`, tức Đen thua khi lặp (`variant.cpp:835-836`).
  - **Tori shogi: `nFoldRule=4`, `nFoldValue=VALUE_MATE`**, tức bên tạo lặp thua (`variant.cpp:976-979`).
  - Yari: `nFoldRule=3` (`variant.cpp:1321`).
  - Stalemate thua: `stalemateValue=-VALUE_MATE` cho mọi biến thể shogi (`variant.cpp:822`). Giá trị này được trả về khi không còn nước hợp lệ (`search.cpp:1474-1477`, `position.h:916-958`).
- `has_game_cycle()` (thuật toán cuckoo phát hiện "sắp lặp") **bị tắt** khi `nFoldValue != DRAW` hoặc `perpetualCheckIllegal` (`position.cpp:3286`). Ngoài ra bảng cuckoo chỉ chứa `CHESS_PIECES` (`position.cpp:201-207`). Như vậy với shogi/CLP, Fairy không dùng mẹo nâng alpha lên `value_draw` khi sắp lặp. Chuyện này đúng, vì lặp ở đây không phải hòa.

**Áp dụng cho CLP (đề xuất cụ thể):**
- Mặc định CLP tương ứng với `nFoldRule=3, nFoldValue=VALUE_MATE` theo kiểu Fairy, tức bên đi vào thế lặp thua.
- Trong cây (lần trước nằm sau root): 2-fold thì trả `mate_in(ply)` cho bên đang đến lượt (bên vừa đi thua). Cách này *an toàn*: tổ tiên đầu tiên có thế P chính là node mà bên đó còn các nước khác để tránh, nên trả "thua" chỉ là cắt bỏ nhánh vòng lặp, không làm mất nước tốt nào.
- Trước root: đếm đúng 3 lần thật.
- "Chỉ hòa khi không tránh được": Fairy **không có** khái niệm này. Kijin phải tự làm. Đề xuất: ở cuối move loop, nếu `moveCount > 0` và **mọi** nước hợp lệ đều dẫn tới thua-vì-lặp *thật* (lần 3 thật, kiểm bằng `key_after` và bộ đếm lặp, không dùng lối tắt 2-fold) thì trả `VALUE_DRAW`. Khi dùng lối tắt 2-fold trong cây, đánh dấu riêng các nước "thua vì lặp giả định" để khỏi nhầm thành "bắt buộc phải lặp". Cách rẻ là đếm `repLossMoves`; nếu `repLossMoves == moveCount` thì kiểm lại bằng đếm thật.
- **Tránh làm bẩn TT**: điểm thua-do-lặp phụ thuộc đường đi. Có hai cách:
  - (a) khi kết quả node được suy ra từ một lặp *nằm trong path*, không lưu nó dưới dạng mate EXACT, tức hạ xuống bound hoặc không lưu;
  - (b) dùng hằng `VALUE_REP_LOSS = -(VALUE_MATE_IN_MAX_PLY - 1)` gần mate nhưng ngoài dải mate, để `value_from_tt` có thể kẹp lại.

  Fairy chấp nhận rủi ro này. Với luật "lặp thì thua", GHI nguy hiểm hơn luật lặp thì hòa, vì sai lệch có thể là cả một trận thắng hoặc thua.
- Gợi ý thêm cho luật CLP: nếu luật CLP có điều khoản chiếu liên tục, dùng đúng mẫu `perpetualThem/perpetualUs` ở trên. Chỉ cần `checkersBB` trong `StateInfo`, cộng thêm vòng lặp bước 2 ply.
- Ưu tiên: **A**. Lợi ích: tránh thua oan vì lặp và tận dụng được việc ép đối phương lặp. Với đối thủ có luật lặp yếu, đây thường là nguồn Elo "miễn phí" rất lớn. Chi phí khoảng 1 ngày công.

### 1.3 Thứ tự kiểm tra khi vào node. `search.cpp:662-737`
- Thứ tự: `has_game_cycle` (tắt với shogi/CLP) → `qsearch` nếu depth ≤ 0 → `is_game_end(variantResult, ply)`, gồm `is_immediate_game_end` (extinction, flag, nCheck…) **và** `is_optional_game_end` (lặp, n-move) → dừng/MAX_PLY → mate distance pruning.
- qsearch cũng gọi `is_game_end` ngay khi vào (`search.cpp:1550`). Lặp trong qsearch vì thế được phát hiện, điều quan trọng với CLP vì qsearch có chiếu bằng nước thả.
- CLP: đặt kiểm tra lặp trước TT probe, như Fairy. Thêm "thắng ngay" nếu có, ví dụ ăn vua. ⇒ **A**, chi phí rất nhỏ.

### 1.4 Stalemate và chiếu hết
- `search.cpp:1474-1477`: không còn nước thì `checkmate_value(ply)` nếu bị chiếu, ngược lại `stalemate_value(ply)`, với `stalemateValue=-VALUE_MATE` thì là `mated_in(ply)`.
- `checkmate_value` có ngoại lệ "chiếu hết bằng thả tốt là phạm luật" (`position.h:962-970`): nếu mọi checker là tốt shogi, nước vừa rồi không ăn quân và `materialKey` vừa thay đổi (tức vừa thả), thì trả `mate_in(ply)` (bên vừa thả thua). Cách này rẻ: không cần kiểm khi sinh nước, chỉ kiểm ở lá đã hết nước. CLP không có luật uchifuzume nên không cần, nhưng mẫu "kiểm luật đặc biệt ở lá hết nước" vẫn đáng giữ.
- Kijin: stalemate thua là đúng luật CLP. Lưu ý qsearch của Fairy **không** phát hiện stalemate (chỉ phát hiện mate khi bị chiếu, `search.cpp:1736-1741`). Với branching 1000–2000 nước, stalemate ở qsearch gần như không xảy ra, nên bỏ qua được. ⇒ C.

---

## 2. Giá trị quân: trên bàn và trong tay

### 2.1 Hạ dần (saturation) giá trị quân trong game thả quân. `psqt.cpp:246-249`
- `v = v * 7000 / (7000 + v)`, áp riêng cho MG và EG. Ví dụ (MG): tốt shogi 90 → 89, vàng 720 → 653, tượng 825 → 738, xe 1276 → 1079. Quân mạnh bị nén mạnh hơn.
- Lý do: trong game thả quân, chất lượng một quân ít quan trọng hơn so với cờ vua, vì quân nào cũng tái sử dụng được. Fairy cũng **không** cộng bonus "quân mạnh nhất" cho game thả quân (`psqt.cpp:279-283`).
- CLP: nén giá trị xe/tượng của Kijin theo đúng công thức này rồi để Texel/SPSA tinh chỉnh. ⇒ B.

### 2.2 Chia đôi giá trị trên bàn và cộng bonus cho quân trong tay. `psqt.cpp:295-303, 347-349`
- `CapturePieceValue` lưu giá trị đầy đủ (đã nén), dùng cho blast-SEE và một số chỗ khác. `EvalPieceValue` và PSQT thì **chia đôi**: `if (capturesToHand) score = score / 2;`. Chú thích trong mã: "halve the piece values to compensate for double changes by captures".
- Quân trong tay: `psq[pc][SQ_NONE] = score/2 + S(35,10) * (1 + !isSlider)`. Tức là quân nhảy/bước được **+70 MG / +20 EG**, quân trượt được **+35 / +10**.
- Bảng số đã tính (MG, sau khi nén và chia đôi):

| Quân | Trên bàn | Trong tay | Tỉ lệ |
|---|---|---|---|
| Tốt shogi | 44 | 114 | **2,6×** |
| Vàng | 326 | 396 | 1,21× |
| Bạc | ~305 | ~375 | 1,23× |
| Tượng | 369 | 404 | 1,09× |
| Xe | 539 | 574 | 1,065× |

  Tính theo EG thì tỉ lệ nhỏ hơn: tốt 69/49 = 1,4×, vàng 1,06×.
- Phase trong game thả quân được tính bằng `gamePhase = MIDGAME * npm_board / (npm_board + npm_hand)` (`material.cpp:177-188`). Càng nhiều quân trong tay thì eval càng nghiêng về EG, và bonus quân trong tay giảm dần (70 → 20). Ý nghĩa: khi quân trong tay đã nhiều, có thêm một quân không còn đáng giá bằng.
- Vì sao có ích: (1) ăn một quân làm điểm đổi khoảng 2v (địch mất quân trên bàn, ta có quân trong tay); chia đôi giúp eval không "nhảy" quá mạnh, nên các margin của search vẫn dùng được. (2) Bonus cộng (không nhân) phản ánh đúng thực tế: tốt trong tay là "chiến thuật miễn phí" (thả chặn, thả chiếu), còn xe trên bàn đã có sẵn tính cơ động.
- CLP: thay hệ số ×1.12 bằng bonus cộng theo loại quân `HandBonus[pt][MG/EG]`. Giá trị khởi đầu:
  - quân bước (vàng, bạc, tốt) và quân nhảy K (mã CLP): 70/20;
  - xe, tượng, quân trượt X: 35/10.

  Sau đó tune bằng Texel trên dữ liệu self-play. Thêm thành phần "bonus giảm dần theo số quân cùng loại trong tay": Fairy chỉ có cho tốt bị cấm hai tốt cùng cột (`evaluate.cpp:658-660`), nhưng NNUE "thermometer" ở mục 8 cho thấy giá trị cận biên của quân thứ n phải giảm dần. Nếu Kijin dùng phase, tính phase theo công thức `npm_board/(npm_board+npm_hand)`. ⇒ **A**. Ước lượng +20–40 Elo so với ×1.12 phẳng, vì khác biệt chủ yếu nằm ở tốt và quân nhỏ.

### 2.3 Chuẩn hóa quân trượt theo kích thước bàn. `psqt.cpp:233-244`
- `r1 = 5 + (maxRank + maxFile - 2*capturesToHand)/2`, `r0 = 5 + 7`. Với bàn 9×9 có thả quân: r1 = 5 + (8+8−2)/2 = 12 = r0, nên **không đổi**. Nói cách khác, Fairy coi bàn 9×9 có thả quân tương đương bàn 8×8 về giá trị quân trượt, vì bàn đông quân hơn.
- CLP: thông tin tham khảo, không cần làm gì. ⇒ C.

### 2.4 PSQT vua ×2 trong game thả quân. `psqt.cpp:323`
- `KingBonus[...] * (1 + capturesToHand)`. Vị trí vua (vua ở trong góc thành) quan trọng gấp đôi.
- Quân không phải cờ vua được bonus PSQT về trung tâm `(10,10)*(1+isSlowLeaper)*(f + min(r, maxRank-r) - maxFile/2)` (`psqt.cpp:327-329`). Quân bước chậm được thưởng gấp đôi.
- CLP: kiểm tra xem PSQT vua của Kijin có đủ mạnh không (Kijin hiện không có PSQT riêng cho vua thì phải). ⇒ B.

### 2.5 Tempo +80 cho game thả quân. `evaluate.cpp:1588`
- `v = (stm==WHITE ? v : -v) + 80 * captures_to_hand();`. Đây là tempo rất lớn: 80/208 ≈ 0,38 tốt cờ vua, gần bằng một tốt shogi. Lý do: trong game thả quân, quyền đi trước bằng một lần thả chiếu hoặc thả đe dọa.
- Thêm `v = (v/16)*16` (eval grain).
- CLP: thêm `TEMPO ≈ 0,5–0,8 tốt CLP` rồi tune. Tempo ảnh hưởng trực tiếp tới NMP và futility. ⇒ **A**: rẻ và có lợi đã được chứng minh.

### 2.6 Imbalance giảm 10%. `material.cpp:144-145`
- `bonus -= bonus/10`. ⇒ C.

---

## 3. Eval cổ điển: king danger, mobility và quân trong tay

### 3.1 `hand()`: quân trong tay góp vào tấn công vua và mobility. `evaluate.cpp:626-664`
```
b = drop_region(Us,pt) & ~pieces() & (~attackedBy2[Them] | attackedBy[Us][ALL]);   // ô thả "tạm an toàn"
if ((b & kingRing[Them]) && pt != SHOGI_PAWN) {
    kingAttackersCountInHand[Us]  += count_in_hand(Us,pt);
    kingAttackersWeightInHand[Us] += KingAttackWeights[min(pt,FAIRY)] * count_in_hand(Us,pt);   // FAIRY = 40
    kingAttacksCount[Us] += popcount(b & attackedBy[Them][KING]);
}
theirHalf = nửa bàn của đối phương;
mobility[Us] += DropMobility(10,10) * popcount(b & theirHalf & ~attackedBy[Them][ALL]);
if (drop_promoted && có dạng phong) score += (V_prom - V_unprom)/4 * count;   // Kyoto
if (pt == dropNoDoubled) score -= S(50,20) * max(count_with_hand - files - 1, 0);
```
- "Ô thả an toàn" = ô trống, hợp lệ, và **không bị địch kiểm soát 2 lần, trừ khi ta cũng kiểm soát ô đó**. Đây là bộ lọc rẻ mà hiệu quả.
- Trọng số `KingAttackWeights` cho quân fairy là 40 (`evaluate.cpp:225`). Tốt không được tính là kẻ tấn công từ tay.
- **DropMobility** chỉ đếm ô ở nửa bàn địch, còn trống và địch **không** tấn công. Mỗi ô +10/+10, rồi cả mobility nhân ×(1+cth) = ×2 (`evaluate.cpp:1559`). Một quân trong tay có thể đóng góp vài trăm điểm. Fairy giới hạn gián tiếp vì bàn chỉ có khoảng 30–40 ô như vậy.
- CLP: CLP thả được *mọi ô trống hoặc ô có quân mình* (tức thả lên chồng của mình) với mọi hướng, nên `drop_region` gần như là cả bàn.
  - Áp nguyên bộ lọc "ô thả an toàn" vào vùng vua địch, tính `kingAttackersInHand`.
  - DropMobility cho CLP: đếm theo **loại quân trong tay, không theo số lượng**, để tránh nhân đôi khi có 2 tốt; với hướng xoay thì coi như một ô.
  - Kijin hiện chỉ nhân king-zone danger với *số quân trong tay* của đối phương. Thay bằng: (a) chỉ tính quân có ô thả *an toàn* chạm vòng vua; (b) trọng số theo loại quân; (c) phần chéo `count × weightInHand` (mục 3.2).

  ⇒ **A**. Có thể đem lại khá nhiều Elo trong eval cổ điển.

### 3.2 `king()`: công thức kingDanger cho game thả quân. `evaluate.cpp:668-835`
- `get_attacks(c,pt) = attackedBy[c][pt] | (count_in_hand(c,pt) > 0 ? drop_region & ~pieces() : 0)` (`evaluate.cpp:699-701`). **Chiếu bằng thả quân được tính như chiếu bằng quân trên bàn**: mọi ô trống mà từ đó loại quân pt chiếu được vua đều được xét.
  - `SafeCheck[pt][more_than_one]`: mã 803/1292, tượng 639/974, xe 1087/1878, quân fairy 600/900.
  - Tốt cờ vua thả để chiếu: 600/600 (`evaluate.cpp:729-737`).
  - Ô chiếu không an toàn được dồn vào `unsafeChecks`, mỗi ô ×148.
- Công thức chính (`evaluate.cpp:792-807`), các hạng có `cth`:
  - `+ kingAttackersCount*kingAttackersWeight + kingAttackersCountInHand*kingAttackersWeight + kingAttackersCount*kingAttackersWeightInHand`. Đây là **tích chéo** giữa quân trên bàn và quân trong tay: quân trong tay chỉ thật sự nguy hiểm khi đã có quân trên bàn áp sát.
  - `+ 183 * popcount(kingRing & weak) * (1 + cth)`: ô yếu quanh vua ×2.
  - `+ 69 * kingAttacksCount * (2 + cth)/2`: ×1,5.
  - `+ mg(mobility[Them]-mobility[Us]) * !cth`: **bỏ** hạng chênh lệch mobility trong game thả quân.
  - `- 873 * !(major_pieces(Them) || cth)`: không giảm danger chỉ vì địch không còn quân nặng, vì quân trong tay luôn có thể trở thành quân nặng.
- `score -= FlankAttacks * kingFlankAttack * (1 + 5*cth)`: tấn công vào cánh vua **×6** (`evaluate.cpp:818`).
- Chuyển đổi: `if (kingDanger > 100) score -= S(min(kd,3500)*kd/4096, kd/16)`.
- **Cuối cùng (`evaluate.cpp:826-829`)**: trong game thả quân, `score = S(mg*density/11000, mg*density/11000)`. Tức là **dùng MG cho cả EG**, độc lập với phase, và nhân theo mật độ vật chất `density = (npm + npm_hand + pawns*PawnMg) * countAll / (files*ranks)` (`material.cpp:186-187`). Bàn càng đông, kể cả quân trong tay, thì vua càng nguy hiểm.
- Pawn shelter: tốt ở rank ≤ 2 trước vua tính ×2 (`pawns.cpp:263`); tốt nối ở rank 2 ×3 (`pawns.cpp:174`). Tức là "lá chắn sát vua" đáng giá hơn trong game thả quân.
- CLP:
  - (1) Tính `checkSquares` cho từng (loại, hướng) của quân CLP (mục 5.2) và dùng chúng làm "ô chiếu bằng thả".
  - (2) Áp tích chéo board×hand.
  - (3) Bỏ phase cho king safety, nhân theo mật độ.
  - (4) Bỏ hạng chênh lệch mobility.

  Quân nhảy (mã CLP) nhảy qua quân nên không bị chặn. "Ô chiếu an toàn" cho nó là ô trống không bị kiểm soát, cực kỳ nguy hiểm khi ở trong tay. Có thể cần trọng số riêng (SafeCheck cao như mã: 803/1292). ⇒ **A**.

### 3.3 Phạt quân xa cả hai vua. `evaluate.cpp:514-519`
- Nếu quân không tấn công vòng vua nào: `score -= KingProximity(2,6) * dist(s, ourK) * dist(s, theirK)`. Đây là hàm phạt hai chiều dạng tích. Quân lạc ở góc xa cả hai vua thì vô dụng, chẳng phòng thủ cũng chẳng tấn công. Quân như vậy nên bị ăn rồi thả lại, nhưng ta không ăn quân của chính mình được, nên chính nó là lãng phí.
- CLP: rẻ, áp dụng ngay cho mọi quân trừ tốt. Với chồng quân, chỉ tính quân trên cùng hoặc cả chồng. ⇒ **B+**.

### 3.4 Quân đã phong / Kyoto (gần với "quân xoay" của CLP)
- Kyoto shogi (`variant.cpp:843-864`): `mandatoryPiecePromotion`, `pieceDemotion`, `promotionRegion = AllSquares`. Mỗi nước đi **lật** trạng thái quân (phong ↔ không phong). `dropPromoted = true` cho phép **chọn trạng thái khi thả**.
- Mã hóa nước đi: `make_drop(to, pt_in_hand, pt_dropped)` (`types.h:823-825`) tách *loại trong tay* khỏi *loại được thả*. Hand luôn lưu dạng gốc (`pieceToHand` khi ăn quân đã phong thì về dạng gốc, `position.cpp:1776-1778`).
- Sinh nước thả (`movegen.cpp:119-130`): với mỗi ô, sinh một drop ở dạng gốc và một drop ở dạng phong (nếu loại đó có dạng phong). QUIET_CHECKS lọc theo `check_squares` của **dạng được thả**.
- Eval: quân trong tay có thể thả ở dạng tốt hơn được thưởng `(V_prom − V_unprom)/4` cho mỗi quân (`evaluate.cpp:645-648`). Quân trên bàn có dạng phong tiềm năng (`evaluate.cpp:499-512`):
  - nếu ô đang đứng hoặc ô tấn công nằm trong zone thì `+(Vp−V)/6`, ngược lại `/12`;
  - quân đã phong mà có thể bị hạ cấp thì `−(V−V_unprom)/4`;
  - quân phong trong game thả quân thì `+(V−V_unprom)/8`, vì khi bị ăn đối phương chỉ được dạng gốc.
- CLP: "hướng" của T, S, K, X, B tương ứng với "dạng được thả". Hướng lưu trong move (giống `pt_dropped`), còn hand không có hướng.
  - Ý tưởng 1: **giá trị quân phụ thuộc hướng** = mobility thực tế theo hướng (PSQT theo hướng: ví dụ quân trượt X hướng về phía địch thì tốt hơn hướng về phía mình).
  - Ý tưởng 2: bonus "linh hoạt" cho quân trong tay, vì được chọn hướng khi thả. Trong Fairy, bonus quân trong tay +70/+35 đã gồm ý này.
  - Ý tưởng 3: CLP cho xoay tại chỗ, tức một "nước im lặng không đổi ô". Cần cẩn thận với history (`from_to` trùng nhau, xem 4.3) và với lặp (xoay qua lại tạo chu kỳ ngắn, nên luật lặp ở mục 1 quan trọng hơn nữa).

  ⇒ B.

---

## 4. Search: các nhánh riêng cho game thả quân

| # | Vị trí | Cờ vua | Game thả quân (cth=1) | Ý nghĩa |
|---|---|---|---|---|
| S1 | `search.cpp:427` aspiration | δ=17 | **δ=34** (`17*(1+cth)`) | Eval dao động mạnh hơn, nên cửa sổ rộng hơn để bớt re-search |
| S2 | `search.cpp:1167` SEE-prune capture/check (Step 13) | `see_ge(m, -218*depth)` | **`-338*depth`** | Hy sinh trong game thả quân thường có bù (quân vào tay), nên cắt ít hơn |
| S3 | `search.cpp:986` ProbCut β | β+209 | **β+259** | ProbCut thận trọng hơn |
| S4 | `search.cpp:1339` LMR theo statScore | `r -= statScore/14721` | **`/10287`** (`14721-4434`) | History đáng tin hơn (nước lặp lại nhiều) nên tác động mạnh hơn khoảng 43% |
| S5 | `movepick.cpp:180` GOOD_CAPTURE | `see_ge(-69*v/1024)` | thêm **−500 nếu capture có chiếu** | Ăn quân có chiếu vẫn là "good capture" dù SEE âm tới 500 |
| S6 | `evaluate.cpp:1559` mobility | ×1 | ×2 | – |
| S7 | `search.cpp:930, 1182` futility | margin ×(1+check_counting…) | **không đổi** | Futility child `214*(d-improving)`, parent `174+157*lmrDepth` |
| S8 | `search.cpp:940` NMP | `+200` nếu có PAWN mà không có double step | shogi không có PAWN (chỉ SHOGI_PAWN) nên +0 | NMP giữ nguyên SF14: R = (1090 + 81·d)/256 + min((eval−β)/205, 3) |

Áp dụng cho Kijin:
- **S1**: δ khởi đầu khoảng 2 lần mức đang dùng cho cờ vua (tính theo đơn vị tốt CLP), tăng `δ += δ/4 + 5`. ⇒ B, khoảng +5 Elo, rẻ.
- **S2/S5**: trong CLP, ăn được *cả chồng* vào tay nên swing còn lớn hơn shogi. Nới ngưỡng SEE-prune cho capture/check (`−(k1 + k2)·depth`). Coi **ăn quân có chiếu** là good capture dù SEE âm vừa phải. ⇒ **A/B**.
- **S4**: chia statScore bằng số nhỏ hơn cờ vua. Branching 1000–2000 làm history càng quan trọng, nên LMR mạnh tay hơn với nước có history xấu. ⇒ B (cần tune).
- Kijin đã có futility và LMP. Fairy không chỉnh `futility_move_count` cho game thả quân: `(3 + d²)/(2 − improving)` (`search.cpp:82-84`). Với 1000+ nước, số này quá nhỏ ở depth thấp: depth 3 cho 6 nước quiet sau khi qua các stage tốt. Vì Fairy vẫn mạnh ở crazyhouse/shogi, điều đó cho thấy **cắt quiet drop rất mạnh ở depth thấp là chấp nhận được**, *miễn là* checking drops được ưu tiên (S9, 4.2). Kijin có thể thử LMP chặt hơn với quiet drop không chiếu. ⇒ B.

### 4.1 Nước thả là "quiet"
- `capture_or_promotion()` (`position.h:1438-1441`) chỉ trả true cho capture, PROMOTION hoặc EN_PASSANT. **Drop và phong cấp kiểu shogi (PIECE_PROMOTION) đều là quiet.** Vì vậy drop đi qua mọi nhánh quiet: LMR quiet, contHist pruning, futility parent và SEE quiet `-(30 − min(lmrDepth,18))·lmrDepth²` (`search.cpp:1190`).
- Nước thả có chiếu được hưởng hai thứ: không bị cắt ở các nhánh quiet (khối `captureOrPromotion || givesCheck` chỉ áp SEE-prune `-338·depth`, `search.cpp:1157-1169`), và **gia hạn chiếu** khi `depth > 6 && |staticEval| > 100` (`search.cpp:1253-1256`).
- CLP: Kijin nên phân 3 lớp: capture, *checking drop / checking move*, quiet. Checking drop dùng nhánh "tactical": không bị LMP/futility, chỉ bị SEE-prune lỏng. Gia hạn chiếu có điều kiện như Fairy, để tránh nổ cây khi game thả quân có cực nhiều nước chiếu. ⇒ **A**. Kijin đã có check-ext; cần thêm điều kiện `depth > 6 && |eval| > 100`, vì nếu gia hạn mọi nước chiếu bằng thả thì cây nổ.

### 4.2 qsearch có chiếu bằng thả. `movepick.cpp:249-269`, `movegen.cpp:122-128`, `search.cpp:1564-1568, 1700-1705`
- Ở `depth == DEPTH_QS_CHECKS (0)`, tức ply qsearch đầu tiên: sau captures, sinh `QUIET_CHECKS`, gồm **mọi drop vào `check_squares(pt)`** (`movegen.cpp:127-128`) và nước đi thường có chiếu. Từ ply thứ hai (`DEPTH_QS_NO_CHECKS = -1`) thì chỉ còn capture. Từ depth −5 chỉ còn recapture (`DEPTH_QS_RECAPTURES`).
- Các nước chiếu không ăn quân trong qsearch bị cắt nếu `contHist[0] < 0 && contHist[1] < 0` (`search.cpp:1700-1705`; ngưỡng `CounterMovePruneThreshold = 0`, `search.h:35`). Khoảng giá trị khởi tạo của contHist cho sentinel là `−1` (`thread.cpp:74`), nên ở gốc cây các nước chiếu bị cắt cho tới khi có history tốt.
- Futility trong qsearch: `futilityBase = eval + 155`; không phải nước chiếu và `moveCount > 2` thì bỏ (`search.cpp:1652-1677`). Capture được thử tối đa khoảng 2 nước, trừ khi có chiếu.
- Kijin: qsearch hiện chỉ có capture. **Thêm chiếu bằng thả và chiếu bằng nước đi ở ply qs đầu tiên, có contHist-pruning.** Cách này bắt được mate-bằng-thả gần lá, vốn là chiến thuật số 1 của game thả quân. Lọc thêm bằng SEE ≥ 0 trên ô thả (`see_ge(move)` mặc định ngưỡng 0, `search.cpp:1679-1682`). ⇒ **A**. Thường đáng giá hàng chục Elo trong crazyhouse/shogi, nhưng cần đo NPS.

### 4.3 History và nước thả (cả điểm yếu của Fairy)
- Mã hóa nước đi: drop có `from_sq() = SQ_NONE` (`types.h:786-788`). `from_to = to + (SQ_NONE << SQUARE_BITS)` (`types.h:790-792`), và `ButterflyHistory` có kích thước `(SQUARE_NB+1)·2^SQUARE_BITS` (`movepick.h:89`). Hệ quả: **mọi drop vào cùng một ô dùng chung một ô mainHistory, bất kể loại quân.**
- `gateHistory[us][gating_square(m)]`: với drop, các bit `gating_square` chứa `pt_in_hand` (`types.h:802-804, 823-824`), nên vô tình thành "history theo loại quân trong tay". Nhưng bảng này chỉ được cập nhật khi `pos.walling()` (`search.cpp:805, 1897`), nên với shogi luôn bằng 0.
- Thông tin loại quân chỉ nằm trong `continuationHistory[...][history_slot(pc)][to]` (`search.cpp:1272-1275`, `movepick.cpp:114-120`). `history_slot` gom loại quân vào **8 slot** cho mỗi màu: `pt % 7`, vua ở slot 7 (`movepick.h:82, 117-127`). Với shogi có 14 loại quân (tính cả dạng phong), các loại khác nhau **dùng chung slot**.
- `update_quiet_stats`: phạt "nước ngược" `reverse_move` **trừ drop** (`search.cpp:1901-1903`).
- Countermove: `counterMoves[piece_on(prevSq)][prevSq]` (`search.cpp:1081, 1909`), dùng tốt cho drop vì piece_on(to) là quân vừa thả.
- Điểm quiet: `mainHist + gateHist + 2·cont[0] + cont[1] + cont[3] + cont[5] + lowPly·min(4, d/3)` (`movepick.cpp:113-120`). Sắp xếp một phần với ngưỡng `-3000·depth` (`movepick.cpp:212`), nên với 1000+ nước chỉ phần đầu được sắp xếp, rất rẻ.
- Evasion: capture được xếp theo MVV−type, quiet (kể cả drop chặn chiếu) theo `mainHist + 2·cont[0] − 2^28` (`movepick.cpp:122-131`). Evasion được sinh với `target = between(ksq, checker)`, nên có cả **drop chặn** (`movegen.cpp:389, 411-413`); checker là leaper thì `target = checkers` (không chặn được).
- **CLP (quan trọng):**
  - `mainHistory` cho drop: chỉ số `[color][DROP_BASE + pieceType*NSQ*4 + facing*NSQ + to]`. Với 7 loại × 81 ô × 4 hướng = 2268 ô mỗi màu, rất nhỏ.
  - Xoay tại chỗ: `[from=to][facing mới]`.
  - Nước thường kèm xoay: `[from][to][facing]` hoặc ít nhất `[from][to]` cộng một bảng phụ `[pt][facing][to]`.
  - ContHist: dùng đủ số slot (8 loại × hướng 4 = 32 slot mỗi màu, hoặc ít nhất 8 loại thật, **không gom slot** như Fairy).
  - Không phạt `reverse_move` cho drop.

  ⇒ **A**. Move ordering là chỗ đắt nhất khi có 1000–2000 nước.
- Gem: **"low-ply history"** (`search.cpp:767-773, 1912-1914`, `movepick.cpp:120`) lưu nước quiet thành công ở 4 ply đầu khi depth > 11. Có ích cho branching lớn ở root. ⇒ C/B.

### 4.4 SEE với nước thả. `position.cpp:2623-2774`
- Nước đi loại `NORMAL`, `DROP` và `PIECE_PROMOTION` thì tính SEE; loại khác coi như SEE = 0.
- Drop: `swap = PieceValue[to](=0) − threshold`, sau đó `swap = PieceValue[dropped] − swap`. `occupied = pieces() ^ to` (không có ô `from`). Tức SEE của drop = "quân vừa thả có bị ăn lỗ không". Phần còn lại là vòng LVA chuẩn: P, N, B, R, Q, **quân fairy chọn tùy ý không theo giá trị** (`position.cpp:2757-2765`, đây là chỗ yếu), sau cùng là vua.
- SEE dùng `PieceValue` gốc, **không** dùng giá trị đã chia đôi hay giá trị trong tay. SEE cũng **không mô hình hóa việc quân bị ăn vào tay đối phương** (swing 2v). Fairy bù vào bằng cách nới ngưỡng (S2, S5).
- Có biến thể `blast_see` dùng `CapturePieceValue` và trừ giá trị quân thả (`position.cpp:2575-2576`), nhưng chỉ cho atomic.
- CLP:
  - (1) SEE phải biết chồng quân: ăn một ô thì được *tổng giá trị chồng*; kẻ tấn công lần lượt là *quân/chồng trên cùng*, và cả chồng đi theo; drop lên chồng của mình thì giá trị trên ô là cả chồng.
  - (2) Chọn LVA **theo giá trị thật** (sắp xếp loại CLP theo giá trị), không lấy quân fairy bất kỳ như Fairy.
  - (3) Không cần mô hình 2v trong SEE; giữ SEE theo "giá trị quân" và chỉnh ngưỡng như Fairy.

  ⇒ **A** (đúng đắn) và B (nới ngưỡng).

### 4.5 Kiểm tra chiếu và tính hợp lệ của nước thả. `position.cpp:1548-1590, 1144-1415`
- `gives_check(drop)`: chiếu trực tiếp bằng `check_squares(pt) & to`. **Drop không thể tạo chiếu mở** (`type_of(m) != DROP && blockers & from`), ngoại trừ khi có hopper (`non_sliding_riders`), vì khi đó thả một quân có thể *tạo ngòi* cho pháo.
- `checkSquares[pt] = attacks_bb(~stm, pt, ksq, occupied)` (`position.cpp:598`): tức "ô mà quân pt của ta đứng ở đó thì tấn công vua địch" = tấn công *ngược* từ vua với màu đối phương. Cách này chỉ đúng khi quân đối xứng qua phép đổi màu.
- `legal(drop)`: với `fastLegal` và không bị chiếu, drop **luôn hợp lệ** (`position.cpp:1401-1405`). Đang bị chiếu thì evasion generator đã giới hạn drop vào ô chặn.
- CLP:
  - **Quân có hướng không đối xứng**, nên `checkSquares` phải tính theo `[loại][hướng]` bằng bảng tấn công *ngược*: `revAttacks[pt][facing][ksq]` = tập ô s sao cho quân (pt, facing) ở s tấn công ksq. Với quân nhảy (−2,±1), (2,0), (2,±2) và quân trượt (lance) theo hướng thì bảng ngược khác bảng xuôi.
  - Chồng quân: chiếu do quân trên cùng; drop lên chồng của mình sẽ *đổi quân trên cùng*, nên có thể **làm mất chiếu** hoặc **mở đường** nếu quân cũ trên cùng là quân trượt? Cần xác minh theo luật. Đây là chỗ CLP khác hẳn Fairy.
  - Drop không bị chiếu thì hợp lệ, trừ khi luật CLP có hạn chế khác. Bỏ qua kiểm tra legal đầy đủ cho drop khi không bị chiếu.

  ⇒ **A** (đúng đắn và nhanh).

### 4.6 Các chi tiết nhỏ khác trong search
- Singular extension: `depth >= 7` (`search.cpp:1203`), double extension khi `value < sBeta − 93`, tối đa 3 lần. Không có gì riêng cho game thả quân.
- IID thay bằng "PV node không có ttMove thì depth −= 2" (`search.cpp:1052-1056`).
- `value_draw` thêm nhiễu ±1 (`search.cpp:92-94`); vô dụng với CLP vì lặp không hòa.
- `value_from_tt`: điểm mate quá xa so với `99 − rule50` thì hạ thành `MATE_IN_MAX_PLY − 1` (`search.cpp:1774-1796`). Với game thả quân, `rule50` reset mỗi khi thả hoặc ăn (`position.cpp:1803, 1819`) nên ít ảnh hưởng. **Kijin không nên copy**, vì CLP không có luật 50 nước.
- Bộ đệm nước đi theo pool từng thread, nằm ngoài stack, vì `MAX_MOVES = 8192` (`movegen.cpp:530-538`, `movepick.h:178-181`): tránh tràn stack 8 MB khi search sâu. Kijin có 1000–2000 nước mỗi node, nên **nên làm tương tự** (ExtMove[2048–4096] × 128 ply × số thread). ⇒ B (an toàn).
- Một thread trong 4 (`id % 4 == 3`) không áp LMR ở PV ply ≤ 1 (`search.cpp:1290`): đa dạng hóa Lazy SMP rẻ. Kijin dùng 4 thread nên thử được ngay. ⇒ C.

---

## 5. Sinh nước (movegen) với nước thả. `movegen.cpp:109-134, 377-476`
- Drop được sinh **sau cùng** trong `generate_all`, sau tốt, quân thường và trước vua; chỉ ở các stage không phải CAPTURES. Vùng đích là `target & ~pieces(~Us) & drop_region(Us, pt)`.
- `QUIET_CHECKS`: drop bị lọc bằng `check_squares(pt)`. Đó cũng là cách "sinh nhanh chỉ các drop có chiếu".
- Không có stage tách riêng "drop có chiếu trước". Thứ tự do history quyết định.
- CLP: Kijin đã có staged gen với drop có khả năng chiếu đi trước, tốt hơn Fairy. Bổ sung: (1) dùng `revAttacks[pt][facing][ksq] & empty` để sinh *chính xác* drop có chiếu, không sinh cả bàn rồi lọc; (2) dùng chính hàm đó cho qsearch (4.2). ⇒ A (một phần đã có).

---

## 6. Eval cổ điển và NNUE: ngưỡng chuyển đổi, lazy eval
- `Eval::evaluate` (`evaluate.cpp:1635-1692`): NNUE được scale theo `903 + 32·pawns + 32·npm/1024` (npm chỉ tính trên bàn). Chỉ chuyển sang eval cổ điển khi PSQ chênh lớn *và* biến thể là check-counting (`pure = !check_counting`). Với shogi/crazyhouse thì **luôn dùng NNUE** khi có mạng.
- Lazy eval bị tắt cho biến thể không phải cờ vua (`Eval::isChessVariant`, `evaluate.cpp:1534, 1566`).
- `nnue_applicable()` (`position.h:595-600`): không dùng NNUE ở giai đoạn setup bắt buộc thả quân (`mustDrop` mà hand không được mã hóa), trừ khi mạng có pockets. Liên quan tới **giai đoạn thả quân dự trữ (prelude) của CLP**: nếu mạng NNUE của Kijin không được huấn luyện trên prelude thì dùng eval cổ điển ở giai đoạn đó.
- Damping theo n-move rule (`evaluate.cpp:1677-1682`) không áp dụng cho CLP.
- ⇒ C (thông tin), B cho quy tắc prelude.

---

## 7. Quản lý thời gian. `timeman.cpp:38-113`, `uci.cpp:165-171`
- Không có tinh chỉnh riêng cho game thả quân, ngoài bughouse.
- Byoyomi (USI): `inc = byoyomi; time += byoyomi` rồi dùng công thức increment chuẩn: `optScale = min(0.0084 + sqrt(ply+3)·0.0042, 0.2·time/timeLeft)`, `maxScale = min(7, 4 + ply/12)`, `maximum = min(0.8·time − overhead, maxScale·opt)`.
- Dừng iteration theo `fallingEval`, `bestMoveInstability`, `timeReduction` của SF14 (`search.cpp:522-633`). Nếu chỉ có 1 nước hợp lệ thì giới hạn 500 ms.
- CLP (6 s + 0,4 s byoyomi): cách cộng byoyomi vào time như Fairy khá thô. Kijin nên tách hai nguồn: **byoyomi phải dùng gần hết mỗi nước** (byoyomi không cộng dồn), còn thời gian chính chia theo ply. ⇒ B. (Không phải điểm mạnh của Fairy.)

---

## 8. NNUE cho game thả quân (mã hóa pocket). `nnue/features/half_ka_v2_variants.*`, `variant.cpp:2022-2097`, `nnue_architecture.h`
- Đặc trưng **HalfKAv2 biến thể**: (ô vua của mình) × (quân, ô) cho cả hai màu. Vua dùng chung mặt phẳng cho hai màu: chỉ số `2i + (pt != nnueKing)` (`variant.cpp:2059-2060`). Bàn được đổi chỉ số sang `(maxRank+1)·(maxFile+1)` ô thật (`half_ka_v2_variants.cpp:28-30`). Đen nhìn bàn lật theo rank (không mirror theo file).
- **Pocket** (`nnueUsePockets = pieceDrops && capturesToHand…`, `variant.cpp:2045`):
  - Số slot mỗi (màu, loại) = `nnuePockets = 2·(maxFile+1)`, với 9×9 là **18 slot**.
  - Feature `make_index(perspective, i, pc, ksq) = i + pieceHandIndex[persp][pc] + kingSquareIndex[ksq]`. Có n quân trong tay thì bật các feature i = 0..n−1: **mã hóa "nhiệt kế" (thermometer)** (`half_ka_v2_variants.cpp:63-71`).
  - Cập nhật tăng dần: thêm quân vào tay thì *thêm* feature số `count−1`; thả quân thì *bỏ* feature số `count−1` (`half_ka_v2_variants.cpp:87-97`, `position.cpp:1786-1790, 1899-1907`). Mỗi drop hoặc mỗi lần ăn chỉ đổi 2–3 feature.
  - Pocket cũng nằm *trong* king bucket, tức là feature (ô vua × số quân trong tay).
- Kiến trúc: FT 512 → (×2) → 16 → 32 → 1, có 8 PSQT bucket và 8 layer stack. Bucket chọn theo `(count<ALL_PIECES>() − 1)·8/nnueMaxPieces`, **chỉ đếm quân trên bàn** (`evaluate_nnue.cpp:163`). Khi nhiều quân trong tay, bucket thấp đi, giống "tàn cuộc".
- Refresh accumulator khi vua di chuyển (`requires_refresh`).
- CLP (khi Kijin chuyển sang NNUE):
  - (1) Pocket dùng thermometer, ít nhất 18 slot cho tốt, ít hơn cho quân hiếm.
  - (2) Quân có hướng: thêm hướng vào chỉ số quân trên bàn. 8 loại × 4 hướng (chỉ loại xoay được) × 2 màu.
  - (3) Chồng quân: feature cho quân trên cùng, cộng feature "quân bị đè" theo (loại, ô, độ sâu ≤ 2), hoặc tổng hợp lại.
  - (4) Bucket nên đếm *cả quân trong tay*, hoặc đếm theo cấp chồng; ý định của Fairy chưa rõ ở chỗ này.

  ⇒ A khi bắt đầu dự án NNUE; hiện tại B.

---

## 9. Huấn luyện mạng cho biến thể (web)
Nguồn: [Fairy-Stockfish wiki NNUE](https://github.com/fairy-stockfish/Fairy-Stockfish/wiki/NNUE), [variant-nnue-pytorch: Training data generation](https://github.com/fairy-stockfish/variant-nnue-pytorch/wiki/Training-data-generation), [variant-nnue-pytorch: NNUE training](https://github.com/fairy-stockfish/variant-nnue-pytorch/wiki/NNUE-training), [variant-nnue-tools](https://github.com/ianfab/variant-nnue-tools), [FAQ](https://github.com/fairy-stockfish/variant-nnue-pytorch/wiki/Introduction/FAQ).
- Lệnh sinh dữ liệu mẫu, khởi đầu bằng **eval cổ điển** (`Use NNUE false`):
  `generate_training_data depth 2 count 10000000 random_multi_pv 4 random_multi_pv_diff 100 random_move_count 8 random_move_max_ply 20 write_min_ply 5 eval_limit 10000 data_format bin`, với `eval_diff_limit` mặc định 500 làm bộ lọc vị trí yên tĩnh.
  - Wiki: "depth 4–5 thường đã cho kết quả khá tốt"; "ít nhất 100M vị trí".
  - Các vòng sau dùng mạng tốt nhất (`Use NNUE pure`) để sinh dữ liệu (lặp tự cải thiện).
- Shogi (bản YaneuraOu sửa định dạng): `gensfen loop 20000000 depth 1 write_minply 6 random_multi_pv_diff 200 random_multi_pv 4 random_move_count 8 eval_limit 10000`.
- Huấn luyện: `train.py --max_epochs N`, mỗi epoch 20M vị trí (với 200M vị trí thì khoảng 10 epoch). Có thể resume từ mạng cũ.
- Lưu ý trong FAQ: sinh dữ liệu cho game thả quân **chậm**, do branching lớn và movegen chậm; cách xử lý là tăng `random_multi_pv_diff`. Trong `variant.py` và `variant.h` của trainer, cờ `POCKETS`/`USE_POCKETS` mặc định **tắt**, nên phải bật cho game thả quân.
- CLP: dùng làm tham chiếu khi Kijin làm NNUE. Gợi ý các thông số khởi đầu: depth 4–6 ở giai đoạn 1 với eval cổ điển; multipv 4, diff khoảng 150–200 (branching lớn); random_move_count 8–12 trong 20 ply đầu, *bao gồm prelude*; write_min_ply cao hơn giai đoạn prelude. ⇒ B.

---

## 10. Các "viên ngọc nhỏ" khác
- **Ô thả an toàn** = `~pieces() & (~attackedBy2[Them] | attackedBy[Us])` (`evaluate.cpp:635`): một dòng code mà rất hữu ích. A.
- **Bỏ hạng chênh lệch mobility khỏi king danger** khi `cth` (`evaluate.cpp:800`). B.
- **King danger dùng MG cho cả EG và nhân mật độ** (`evaluate.cpp:826-829`). A.
- **Phase tính theo tỉ lệ quân trên bàn so với quân trong tay** (`material.cpp:185`). B.
- **Ngoại lệ thắng/thua kiểm ở lá** (uchifuzume, `position.h:962-970`) thay vì kiểm khi sinh nước. Mẫu hữu ích cho các luật đặc biệt của CLP. C.
- **`stalemate_value`/`checkmate_value` theo cấu hình**: Kijin nên có hằng `STALEMATE = mated_in(ply)`. Đã đúng.
- **Evasion có drop chặn**; drop chặn chiếu bởi leaper không được sinh (`movegen.cpp:399-401`). CLP: quân nhảy K chiếu thì không chặn được, quân trượt (lance/xe/tượng) chiếu thì chặn bằng drop được. A (đúng đắn và giảm số nước).
- **`partial_insertion_sort(…, −3000·depth)`**: chỉ sắp xếp nước quiet có điểm đủ cao. Với 1000+ nước, đây là tối ưu NPS đáng kể. B.
- **Phần thưởng/phạt cho thứ tự nước dựa trên chênh lệch staticEval** (`search.cpp:908-913`): `mainHistory[~us][prev] << clamp(−4·d·(eval_prev + eval_now), ±1000)`. B (có sẵn trong SF).
- **Cấm hai tốt cùng cột** (`dropNoDoubled`), phạt S(50,20) cho mỗi tốt dư hơn số cột + 1 (`evaluate.cpp:658-660`). CLP không có luật này, nhưng mẫu "giá trị cận biên giảm của quân trùng" thì đáng dùng. C.

---

## 11. Checklist ưu tiên cho Kijin

**Ưu tiên A (làm trước, rẻ hoặc đúng đắn hoặc nhiều Elo):**
1. [ ] Lặp: lưu `repDist` (có dấu) trong `do_move`, quét toàn bộ lịch sử theo bước 2 ply (mục 1.1).
2. [ ] Khi vào node (cả qsearch): **2-fold sau root nghĩa là bên vừa đi thua** (`mate_in(ply)` cho bên đang đến lượt); trước root thì phải đủ 3 lần thật (mục 1.2).
3. [ ] "Hòa chỉ khi không tránh được": nếu mọi nước đều thua-vì-lặp *thật* thì trả DRAW; tách biệt với lối tắt 2-fold (mục 1.2).
4. [ ] Chống làm bẩn TT bởi điểm lặp phụ thuộc đường đi: không lưu EXACT, hoặc dùng `VALUE_REP_LOSS` ngoài dải mate (mục 1.2).
5. [ ] Hand value = giá trị bàn đã chia đôi (sau khi nén) + bonus cộng theo loại (quân bước/nhảy 70/20, quân trượt 35/10); bỏ ×1.12 (mục 2.2). Tune bằng Texel.
6. [ ] Tempo khoảng 0,5–0,8 tốt cho bên đến lượt (mục 2.5).
7. [ ] King danger: ô thả an toàn, `kingAttackersInHand` có trọng số theo loại, tích chéo board×hand, ô chiếu bằng thả (`revAttacks[pt][facing]`), MG-only × mật độ, bỏ hạng mobility (mục 3.1–3.2).
8. [ ] `revAttacks[pt][facing][sq]` cho check squares, `gives_check(drop)` và sinh chính xác drop có chiếu (mục 4.5, 5).
9. [ ] qsearch: thêm drop/nước có chiếu ở ply qs đầu, có SEE ≥ 0 và contHist-pruning (mục 4.2).
10. [ ] History cho drop có loại quân và hướng: `mainHist[c][pt][facing][to]`; contHist không gom slot; không phạt reverse cho drop (mục 4.3).
11. [ ] SEE biết chồng quân, LVA theo giá trị thật (mục 4.4).
12. [ ] Nước thả có chiếu đi nhánh tactical (không LMP/futility); gia hạn chiếu chỉ khi `depth > 6 && |eval| > 100` (mục 4.1).

**Ưu tiên B (sau khi có SPRT):**
13. [ ] Aspiration δ ×2 (S1); SEE-prune capture nới thêm `−k·depth` (S2); good capture có chiếu nới −500 (S5); ProbCut +50 (S3); LMR statScore chia nhỏ hơn khoảng 30–40% (S4).
14. [ ] DropMobility S(10,10) cho ô thả an toàn ở nửa bàn địch (đếm theo loại quân trong tay); mobility ×2 (mục 3.1).
15. [ ] Phạt quân xa cả hai vua `S(2,6)·d1·d2` (mục 3.3).
16. [ ] Nén giá trị quân `v·7000/(7000+v)` làm điểm khởi đầu cho tune (mục 2.1); phase = board/(board+hand) (mục 2.2).
17. [ ] PSQT vua ×2, shelter sát vua ×2 (mục 2.4, 3.2).
18. [ ] Giá trị và PSQT theo hướng quân; bonus "linh hoạt chọn hướng" cho quân trong tay (mục 3.4).
19. [ ] Move buffer pool ngoài stack; `partial_insertion_sort` với ngưỡng `−3000·depth` (mục 4.6, 10).
20. [ ] Thời gian: tách byoyomi khỏi thời gian chính, tận dụng gần hết 0,4 s mỗi nước (mục 7).
21. [ ] Prelude: dùng eval cổ điển nếu mạng không có dữ liệu prelude (mục 6).
22. [ ] NNUE (khi bắt đầu): HalfKA + pocket thermometer 18 slot + hướng + chồng quân; bucket tính cả quân trong tay; dữ liệu ≥ 100M vị trí, depth 4–6, multipv 4 (mục 8–9).

**Ưu tiên C (tham khảo, nhỏ):**
23. [ ] Low-ply history; một thread trong 4 không LMR ở PV gần root (mục 4.3, 4.6).
24. [ ] Mẫu chiếu liên tục `perpetualThem/Us`, nếu luật CLP có điều khoản đó (mục 1.2).
25. [ ] Giảm imbalance 10%; giá trị cận biên giảm dần cho quân trùng loại trong tay (mục 2.6, 10).

**Ước lượng chung**:
- Nhóm A (1–12): đóng góp lớn nhất trong ba nhóm. Mục 1–4 chủ yếu về đúng đắn và tránh thua oan. Mục 5–12 có thể đem lại khoảng +80–200 Elo cộng dồn với eval cổ điển, theo kinh nghiệm crazyhouse/shogi, cần SPRT xác nhận.
- Nhóm B: mỗi mục khoảng +5–20 Elo.
- Chi phí: A khoảng 1–2 tuần công; B tùy tốc độ tune.
