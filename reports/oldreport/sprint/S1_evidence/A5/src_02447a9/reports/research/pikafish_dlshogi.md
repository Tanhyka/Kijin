# Nghiên cứu: Pikafish (Stockfish → cờ tướng) và dlshogi (học sâu cho shogi) — kỹ thuật cho Kijin

Ngày: 2026-11-29. Người viết: kijin-researcher (chỉ đọc mã + web).
Nguồn đã đọc:
- `external/Pikafish/src` (commit `51c86b5`, 2026-11-27) đối chiếu từng file với `external/Stockfish/src` (commit `7a41728`, 2026-11-28). Diff sinh bằng `diff -u` (search.cpp 1548 dòng diff, position.cpp 2348, movegen 350, attacks 471, types.h ...).
- `Docs/all reference sources/Shogi engine/{dlshogi-zero-master, python-dlshogi-master, python-dlshogi2-main}` (.py).
- Web: README/wiki/releases của Pikafish, tổ chức GitHub `official-pikafish`, `DeepLearningShogi/dlshogi/train.py`, `data_loader.py`, `cppshogi.cpp`.

Quy ước: **Ưu tiên A** = làm sớm, lợi lớn/chi phí thấp; **B** = làm sau khi có NNUE hoặc hạ tầng; **C** = thử nghiệm/tùy chọn. "Pika:" chỉ file trong Pikafish, "SF:" chỉ Stockfish. Số dòng là số dòng trong file Pikafish (hoặc diff hunk) tại commit trên.

Lưu ý về luật CLP (đọc lại `ref/rule.md` §8.2, dòng 165–178): khóa lặp gồm 81 ô (loại, chủ, hướng, thứ tự trong ngăn xếp), `Reserve`, `Prisoners`, lượt đi; **lặp lần 3 → bên vừa đi THUA, xét TRƯỚC chiếu hết**; PAT (hết nước) → bên tới lượt thua; **không có hòa** (chỉ `max_ply` của harness). Không thấy ngoại lệ "hòa nếu không tránh được" trong rule.md — nếu phải đi vào lặp lần 3 thì vẫn thua. Mọi đề xuất dưới đây theo rule.md.

---

## Phần 1. Pikafish đã chuyển Stockfish sang cờ tướng như thế nào

### Bức tranh tổng thể (bài học số 1)
Pikafish **giữ nguyên gần như 100% khung search của Stockfish** (PVS, aspiration, TT, NMP, ProbCut, singular extension, LMR với statScore, correction history, continuation history, Lazy SMP, time manager). Thứ họ thay là:
1. Lớp bàn cờ (90 ô → bitboard 128-bit, movegen hợp lệ tuyệt đối, SEE có pháo và "lộ mặt tướng").
2. **Luật kết thúc ván nằm trong search** (`rule_judge`: lặp, chiếu dai, đuổi dai, luật 60 nước, thiếu quân) — thay thế `is_draw` + `upcoming_repetition` của SF.
3. NNUE riêng (feature set K6H4 + FullThreats, bucket theo vua trong cung và theo vật chất).
4. **Retune toàn bộ hằng số** bằng hạ tầng fishtest riêng (PikaFishtest) + SPSA (release 2023-12-03 ghi "tuned via SMP MTC").
5. Dữ liệu train chất lượng rất cao: thế cờ từ dự án zero Px0 (fork lc0), **toàn bộ được chấm lại bằng mạng Px0 mạnh** (release 2026-09-06: "hundreds of billions of positions, all rescored with a strong Px0 net", thêm QAT).

Những gì bị **xóa** khỏi SF: Syzygy/TB (toàn bộ `syzygy_extend_pv`, Step 7), Skill/UCI_Elo, Chess960, nhập thành/bắt tốt qua đường/phong cấp (MoveType), `upcoming_repetition` (cuckoo), trường hợp đặc biệt "stalemate = draw".

---

### 1.1 Luật lặp trong search: `rule_judge` (quan trọng nhất cho CLP)

**Ở đâu:** Pika `position.cpp:1284–1356` (`rule_judge`), `1243–1279` (`detect_chases`), `1164–1239` (`chased`), `1141–1160` (`chase_legal`); gọi trong Pika `search.cpp` Step 2 (hunk `@@ -788,9 +730,25`, ~dòng 733–751) và qsearch (~dòng 1597–1620). Thay cho SF `pos.is_draw(ply)` + `upcoming_repetition`.

**Hành vi chính xác:**
- Chỉ quét lịch sử khi `st->repWindow >= 4 && filter[st->key] >= 1` (bloom filter, xem 1.2). Quét `i = 4, 6, ..., repWindow` (cùng bên đi), so `key` **và** `piecePlacement` (mảng 45 byte nén bàn cờ — chống va chạm hash).
- Điều kiện ra kết quả: lặp **một lần nhưng nằm hẳn sau root** (`ply > i`) **hoặc** lặp **hai lần** (3-fold) tính cả trước root. Tức là: trong cây tìm kiếm, 2-fold đã được coi là "kết cục"; với lịch sử ván thật thì cần 3-fold. Giống ý tưởng SF "2-fold trong cây = hòa".
- Phân loại: theo dõi `checkThem`/`checkUs` = mọi thế của một bên trong chu kỳ đều đang chiếu. Nếu một bên chiếu dai còn bên kia không → bên chiếu dai thua (`mate_in`/`mated_in(ply)`); cả hai cùng chiếu dai → hòa. Nếu không ai chiếu dai → `detect_chases(i, ply)`: lùi bàn cờ về đầu chu kỳ, mỗi bước tính bitmask 16-bit các quân (đánh id duy nhất) đang bị "đuổi" mới phát sinh (`after & ~before`), lấy giao trên cả chu kỳ; đuổi dai một bên → bên đó thua; còn lại hòa. Bàn cờ được `memcpy` lưu/khôi phục quanh việc lùi (`saved[offsetof(Position, filter)]`).
- "Đuổi" (`chased`): tấn công quân lớn hơn (mã/pháo → xe; sĩ/tượng → quân lẻ type&1), hoặc tấn công quân **không được bảo vệ hợp lệ** (thử ăn bằng `do_move` nhẹ rồi xem có nước ăn lại hợp lệ không); loại tướng và tốt khỏi bên đuổi; loại tấn công đối xứng (cùng loại) trừ khi bị ghim; quân bị ghim chỉ tính tấn công lên kẻ ghim.
- 2-fold "mate" cần kiểm thêm: chỉ trả ngay nếu nước trước cũng lặp y hệt (`previous(1) == previous(i+1)`) và không thế nào khác trong chu kỳ có bộ đếm >1 (đảm bảo vòng lặp "ép buộc").
- Khi `rule_judge` trả `false` nhưng có `result` (2-fold thắng/thua chưa chắc chắn), search **siết cửa sổ** thay vì trả: kết quả tốt cho ta → `alpha = max(alpha, DRAW-1)`; xấu cho ta → `beta = min(beta, DRAW+1)` (qsearch dùng `DRAW`, rồi `if alpha >= beta return alpha`).
- Release 2024-08-31: chuỗi lặp có bất kỳ nước chiếu nào thì không còn được coi là đuổi.

**Vì sao giúp:** luật lặp phụ thuộc đường đi; nếu chỉ xử lý ở root (như nhiều engine) thì search sẽ đi vào vòng lặp thua. Đưa luật vào từng nút + nhận 2-fold trong cây giúp phát hiện sớm, cắt cây lặp vô ích.

**Áp dụng CLP (Ưu tiên A):**
1. *Luật cứng (bắt buộc đúng):* trong `search`/`qsearch`, ngay sau `do_move`, nếu trạng thái mới có `count >= 3` → **bên vừa đi thua**: tại nút con trả `mate_in(ply)` cho bên tới lượt (tức nút cha nhận `mated`). Phải xét **trước** kiểm tra chiếu hết/PAT (rule.md §8.2.1). Đặc biệt: nước chiếu hết mà tạo lặp lần 3 vẫn thua → mate-check (mate-1-ply, df-pn) phải loại nước tạo lặp 3.
2. *Lặp lần 2 trong cây (heuristic, cần SPRT):* phỏng theo Pika "2-fold sau root đã là kết cục". Ở CLP, khi thế P xuất hiện lần 2 (bên X tới lượt), nếu cả hai lặp lại chu kỳ thì **bên Y (bên vừa đi vào P)** sẽ là người tạo lần 3 → Y phải đổi hướng. Ba phương án để SPRT:
   - (a) chỉ luật cứng lần 3 (chuẩn, an toàn);
   - (b) lần 2 **sau root** = thua cho bên vừa đi (giống Pika coi 2-fold là kết cục) — cắt cây mạnh nhất, có thể sai khi Y thực ra có đường đổi hướng tốt;
   - (c) siết cửa sổ kiểu Pika: lần 2 sau root → với bên tới lượt `alpha = max(alpha, v_rep)` trong đó `v_rep` là một giá trị "lợi" chưa chắc chắn (ví dụ +eval tĩnh hoặc 0) — không trả ngay. Khởi đầu đề xuất (b) cho cây ≥ root+1 và (a) cho lịch sử trước root, giống Pika "`++cnt == 2 || ply > i`".
3. *Không có hòa:* bỏ `value_draw()` và mọi `VALUE_DRAW` làm giá trị kết cục; CLP chỉ còn thắng/thua. `VALUE_DRAW` chỉ dùng cho `max_ply` của harness (nếu có).
4. *Cửa sổ lặp:* Pika reset `repWindow` khi **ăn quân** (xiangqi ăn quân là không thể đảo ngược). **CLP KHÔNG được reset khi ăn**: quân bị ăn vào `Prisoners` rồi thả lại, thế cờ có thể lặp qua chu kỳ ăn–thả (giống sennichite của shogi). Thứ thực sự không đảo được ở CLP chỉ là thay đổi tổng (Reserve+Prisoners+bàn) — ví dụ thả quân dự bị từ `Reserve` (prelude) nếu `Reserve` không bao giờ được nạp lại. Kiểm tra rule.md: nếu `Reserve` chỉ giảm, mỗi nước thả từ `Reserve` là mốc reset hợp lệ. Vì cửa sổ dài → bloom filter (1.2) gần như bắt buộc.
5. *Kiểm tra va chạm:* như `piecePlacement` của Pika — khi khóa trùng, so sánh trạng thái đầy đủ (bàn + ngăn xếp + hướng + 2 kho + lượt) trước khi tuyên thua. Sai một lần = thua oan một ván.

**Lợi/chi phí:** lợi rất lớn (tránh thua lặp, tận dụng luật để ép đối thủ); chi phí: vài chục dòng + bộ test luật (kijin-rules-auditor). Đây là "luật chiếu dai/đuổi dai" phiên bản CLP; Homei là hộp đen nhưng mọi engine yếu ở luật lặp đều bị khai thác được.

---

### 1.2 Bloom filter đếm lặp (gem)
**Ở đâu:** Pika `types.h` `struct BloomFilter` (bảng `u8[1<<14]`, chỉ số `key & 0x3FFF`); `position.cpp:581` `++filter[st->key]` trong `do_move`, `:742` `--filter[st->key]` trong `undo_move`; null move cũng cập nhật (`:934`, `:969`); `Position::set(const Position&)` copy filter (`position.h:399–400`).
**Hành vi:** mỗi trạng thái trên đường đi tăng bộ đếm ô của nó. `filter[key] == 0` ⇒ chắc chắn chưa từng xuất hiện ⇒ bỏ qua quét lịch sử. 16 KB/thread, nằm trong `Position`.
**CLP:** cửa sổ lặp dài (không reset khi ăn) ⇒ quét O(n) mỗi nút quá đắt; bloom cho O(1) ở >99% nút. Dùng `u8` đủ (tối đa vài lần lặp). **Ưu tiên A**, chi phí ~20 dòng.

### 1.3 Khóa TT phụ thuộc lịch sử lặp (gem)
**Ở đâu:** Pika `position.h:293–300` `key()` → `adjust_key60`: nếu `rule60 >= 14` thì XOR `make_key((rule60-14)/8) << 1` (gom luật 60 nước thành bucket 8 ply); **luôn** XOR `make_key(14) << 1` nếu `filter[k] != 0` (thế này đã xuất hiện trên đường đi).
**Vì sao:** giá trị của cùng một thế khác nhau tùy "đã lặp chưa" → tách entry TT, giảm lỗi graph-history-interaction (GHI).
**CLP:** XOR khóa TT với `min(occurrence_count, 2)` (0/1/2 lần trước). Với CLP điều này còn quan trọng hơn xiangqi vì lần 3 là thua tức thì: entry "lần 1" mà dùng cho "lần 2" sẽ cho nước tạo lặp sai. Không cần bucket luật 60 (CLP không có luật 60). Kèm theo Pika vẫn giữ "không TT-cutoff khi `rule60 >= 116`" — CLP có thể đặt "không TT-cutoff khi occurrence_count ≥ 1 và ply gần root". **Ưu tiên A**, chi phí nhỏ.

### 1.4 PAT/hết nước = thua; qsearch phát hiện bí
**Ở đâu:** Pika `search.cpp` (hunk `@@ -1581` ~dòng 1476): `if (!moveCount) bestValue = excludedMove ? alpha : mated_in(ss->ply)` (bỏ nhánh `VALUE_DRAW`); root không nước → `-VALUE_MATE`; qsearch (~dòng 1772): `if (!moveCount && (ss->inCheck || !MoveList<QUIETS>(pos).size())) return mated_in(ply)`; luật 60 (`position.cpp:1351–1355`): hết 120 ply → nếu không còn nước thì thua.
**CLP:** giống hệt (PAT thua). Tối ưu: nếu bên tới lượt có quân trong kho và còn ô trống hợp lệ để thả ⇒ chắc chắn có nước ⇒ khỏi sinh QUIETS trong qsearch. **Ưu tiên A** (đúng luật), chi phí ~0.

### 1.5 Bàn cờ 90 ô trên bitboard 128-bit
**Ở đâu:** Pika `types.h:117–120` `using Bitboard = u128`; `misc.h:67–70` (`unsigned __int128` cho GCC/Clang, `std::_Unsigned128` cho MSVC); `types.h:83–96` PEXT/PDEP 2 nửa: `pext(b, m, s) = (_pext_u64(b>>64, m>>64) << s) | _pext_u64(b, m)` với `s` = popcount nửa thấp của mask; `bitboard.h:160–230` popcount/lsb 2 nửa; `attacks.h:41–69` struct `Magic` có `shift`, với PEXT lưu `attacks` nén rồi `pdep` bung ra (tiết kiệm bộ nhớ); `magics.h` hằng magic 128-bit dựng sẵn ("since the magics generation is very slow"). Magic cho xe, pháo, **mã chặn chân** (`lame_leaper_path/attack`, `attacks.h:167–230`), tượng chặn mắt, và **KNIGHT_TO** (tấn công ngược của mã: ô nào mã có thể nhảy *tới* s, vì chặn chân không đối xứng), `PAWN_TO`.
**Move:** 7 bit to + 7 bit from (`types.h` Move), `null = 129`, `MAX_MOVES = 128`.
**CLP:** 81 ô cũng vừa u128 (dư 47 bit). Với MSVC/clang-cl: clang-cl hỗ trợ `__int128` trên x64; MSVC thuần dùng `std::_Unsigned128` (nội bộ, chậm hơn) — nên phát hành bằng clang-cl. Các "quân chặn" của CLP (nếu có kiểu chặn chân như mã) → học cách tách `X` và `X_TO` (attack ngược) cho `attackers_to`. Quân có hướng: bảng tấn công theo (loại, hướng) = 8×4 bảng. **MAX_MOVES phải ≥ 2048–4096** (branching 1000–2000 + thả với 4 hướng); move 16-bit: from(7)+to(7) không đủ cho drop+hướng+rotate → cần mã hóa 16-bit thông minh (from 0..80 = ô, 81..(81+loại×hướng) = thả) hoặc 32-bit; nhớ rằng các bảng `mainHistory[c][move.raw()]` của SF giả định 16 bit (`UINT_16_HISTORY_SIZE`). **Ưu tiên A** (kiến trúc lõi), chi phí đã trả ở Kijin hiện tại—chỉ cần đối chiếu.

### 1.6 Sinh nước hợp lệ tuyệt đối (không pseudo-legal)
**Ở đâu:** Pika `movegen.cpp:33–56` `legal_targets()`: với mỗi quân chiếu phải chặn/ăn; quân chiếu là pháo thì tập đích = ô trống giữa ∪ ô pháo; **đặt quân vào giữa pháo và tướng tạo chiếu** ⇒ loại; `constrained` = quân bị ghim ∪ quân làm "ngòi" cho pháo đang chiếu (`movegen.cpp` ~dòng 120–125); vua: `attacks_bb(KING) & target & ~threats_by(ALL_PIECES)` (bản đồ đe dọa toàn cục đã tính sẵn). `generate<ALL>` = EVASIONS hoặc CAPTURES+QUIETS, không có `legal()` lọc lại.
**Vì sao:** bỏ `pos.legal(m)` mỗi nước; đúng nghĩa đếm `moveCount` (LMP/LMR chính xác).
**CLP:** chồng quân + quân top điều khiển + thả quân tạo chiếu/chặn chiếu: sinh hợp lệ trực tiếp khó hơn, nhưng phần lớn nước (thả ở ô không liên quan vua, xoay quân không ghim) có thể đánh dấu "chắc chắn hợp lệ" nhanh: nước không chạm tia tới vua ta và vua không bị chiếu ⇒ hợp lệ. Với 1000–2000 nước, tiết kiệm `legal()` = tiết kiệm lớn. Kết hợp **sinh lười theo giai đoạn** (Kijin đã có staged generation). **Ưu tiên B** (đo profile trước).

### 1.7 SEE cho quân đặc thù
**Ở đâu:** Pika `position.cpp:976–1094` `see_ge`: "flying general" (tướng đối mặt được coi là kẻ tấn công qua tia xe), tách `nonCannons`/`cannons` vì tập tấn công của pháo **thay đổi** khi một ngòi bị lấy đi (phải tính lại), ghim: quân bị ghim không tham gia khi kẻ ghim còn.
**CLP:** SEE của CLP phải xử lý (1) ăn cả ngăn xếp = giá trị tổng ngăn xếp, (2) quân dưới lộ ra làm top sau khi quân trên đi (top mới có hướng riêng ⇒ kẻ tấn công mới), (3) quân bị ăn về kho (giá trị "trong tay" khác "trên bàn" — xem giá trị quân trong kho ở YaneuraOu). Bài học Pika: SEE không cần hoàn hảo nhưng phải đúng các "x-ray" đặc thù của trò chơi. **Ưu tiên A** (SEE dùng khắp pruning).

### 1.8 Hằng số search được retune (bảng đối chiếu SF → Pika)
Tất cả từ `search.cpp` diff; ý nghĩa: cùng cấu trúc, xiangqi cần biên lớn hơn ở pruning theo eval (eval dao động mạnh hơn), giảm LMR theo log nhưng tăng hằng số nền.

| Kỹ thuật | Stockfish | Pikafish | Ghi chú |
|---|---|---|---|
| `reductions[i]` | `2872/128·ln i`, bảng `MAX_MOVES` | `1713/128·ln i`, bảng `MAX_PLY+10` | tích d×mn còn ~36%, bù `+1931` thay `+961` (`reduction()`) |
| `reduction()` không-improving | `+rs·193/512` | `+rs·165/512` | |
| `lmr_divisor(d)` | `2989+6(d−9)(d−8)` | `3000+7(d−8)²` | |
| Aspiration delta | `5 + tid%8 + mss/11172`, tăng `49/128` | `10 + … + mss/39201`, tăng `44/128` | cửa sổ rộng hơn |
| TT cutoff | `depth > 4` | `depth > 5`; `rule60 < 116` | |
| Razoring | `alpha − 339·d` | `alpha − 511·d` | |
| Futility con (RFP) | `d < 19`, mult `min(45+4d,87)`, `−20·!ttHit` | `d < 15`, `min(41+4d,127)`, `−33·!ttHit` | |
| NMP điều kiện | `… + 390`, `non_pawn_material(us)` | `−8d −51·imp +188`, `major_material(us)` (xe/pháo/mã) | zugzwang guard theo quân mạnh |
| NMP R | `7 + d/3 + (se−β)/261` | `8 + d/3 + (se−β)/256` | |
| NMP verify | `depth < 16` | `depth < 15` | |
| ProbCut β | `β+242−66·imp` | `β+252−66·imp` | |
| Small ProbCut | `β+404` | `β+470` | |
| Futility capture | `lmrDepth<8`, `234+238·lmr + PV + 117·ch/1024` | `lmrDepth<19`, `322+331·lmr + PV + 229·ch/1024` | |
| SEE capture/check | `−(173d + ch·33/1024)` + guard stalemate | `−(258d + ch·34/1024)`, bỏ guard | |
| History pruning (quiet) | `< −4346·d` (có trọng số) | `< −3020·d` (tổng không trọng số) | |
| Futility cha (quiet) | `se+112·lmr+86·(se>α)+152`, `lmr<12` | `se+132·lmr+107·(se>α)+313`, `lmr<10` | |
| SEE quiet | `−25·lmr²` | `−35·lmr²` | |
| Singular ext. | `d ≥ 6+ttPv`, β−`(947d+970·…)/1024` | `d ≥ 5+ttPv`, β−`(45+72·…)·d/69` | |
| LMR ttPv | `−3188−986·PV…` | `−2357−959·PV…` | |
| LMR cutNode | `+4267+1031·!tt` | `+3226+1036·!tt` | |
| LMR ttCapture | `+1057` | `+1553` | |
| LMR ttMove | `−1909` | `−2711` | |
| qsearch SEE | `−74` | `−106` | |
| qsearch futilityBase | `se+316` | `se+219` | |
| Correction weights | `14120·pcv + 9650·micv + 12401·npcv` | `4136·pcv + 3448·micv + 7512·npcv` | `pcv` chỉ số theo **có xe** thay "có hậu" |
| History bonus/malus | `min(133d−85,1379)`, `min(968d−235,2244)` | `min(161d−87,1608)`, `min(859d−149,2041)` | |

**CLP:** Không copy hằng số của bên nào: chúng là kết quả SPSA cho trò chơi đó. Bài học thật: (1) giữ cấu trúc, (2) SPSA lại tất cả, (3) với branching ×30 lần chess, `reductions[mn]` phải có bảng đủ dài (≥ MAX_MOVES của CLP, ln 2000 ≈ 7.6 so với ln 40 ≈ 3.7) và hệ số log có lẽ nhỏ hơn nữa + LMP (`moveCount >= (3+d²)/(2−imp)`) gần như sẽ cắt hết quiet ở độ sâu nông — nên LMP CLP cần thứ tự nước rất tốt (xem policy ở Phần 2). Điều kiện NMP: dùng "có quân mạnh trên bàn **hoặc trong kho**" thay `non_pawn_material` — trò chơi có thả quân hầu như không có zugzwang thật khi kho không rỗng. **Ưu tiên A** (làm sau khi có hạ tầng SPSA).

### 1.9 Thứ tự nước (movepick)
**Ở đâu:** Pika `movepick.cpp:195–205`: `threatByLesser` định nghĩa lại theo thang giá trị xiangqi (sĩ/tượng < mã/pháo < xe), đe dọa của pháo dùng `xattacks_by(CANNON, ~us, pieces())` (x-ray qua ngòi); `:253–262` bonus chiếu `+16384` nhưng với pháo loại các ô nằm trên cùng đường với tướng địch (`check_squares(CANNON) & ~line_bb(from, ksq)`) vì pháo đi dọc đường đó thì mất ngòi; `partial_insertion_sort` ngưỡng `−3330·d`.
**CLP:** (1) `threatByLesser` theo bảng giá trị CLP, tính cả việc ăn = lấy **cả ngăn xếp** (đe dọa lên ngăn xếp cao giá trị lớn); (2) "check squares" phụ thuộc **hướng** của quân sau nước đi/xoay/thả ⇒ bảng `check_squares[loại][hướng]`; nước xoay tại chỗ tạo chiếu cũng phải được thưởng; (3) với 1000–2000 nước, sắp xếp toàn bộ quá đắt: giữ ngưỡng partial sort và chia giai đoạn (capture → chiếu → quiet tốt → thả quân theo vùng). **Ưu tiên A**.

### 1.10 Đánh giá: scale theo vật chất, mô hình WDL
**Ở đâu:** Pika `evaluate.cpp` `scale_evaluation`: `material = 144·P + 219·A + 187·B + major_material`; `v += material·v/80030`; `v −= v·rule60/244`; clamp ngoài vùng mate. Pika `uci.cpp` (diff dòng ~42–60): mô hình WDL theo vật chất `material = 10R+5N+5C+3B+2A+P`, `m = clamp(material,17,110)/65`, đa thức bậc 3 `as[]/bs[]` → xác suất thắng; dùng để chuẩn hóa "cp 100 = 50% thắng" (công cụ `official-stockfish/WDL_model`).
**CLP:** (1) scale theo tổng vật chất **bàn + kho** (quân trong kho vẫn là sức mạnh); (2) bỏ damp theo luật 60 (CLP không có hòa; damp về 0 vô nghĩa), nhưng có thể damp theo `occurrence_count` cao? — không, vì lặp ở CLP là kết cục cứng; (3) **fit mô hình WDL** từ self-play của Kijin: cần nó để chuyển eval ↔ xác suất thắng (dùng cho target kiểu dlshogi, cho resign/adjudication, cho chuẩn hóa thang NNUE). **Ưu tiên B**.

### 1.11 NNUE của Pikafish
**Ở đâu:** Pika `nnue/nnue_architecture.h:38–135`, `nnue/features/k6h4.{h,cpp}`, `nnue/features/full_threats.cpp:38–110`, `nnue/network.cpp:111–139, 312–345`.

**Kiến trúc hiện tại:** đầu vào = K6H4 (piece-square) + FullThreats (cặp tấn công), FT `L1 = 1024` mỗi phía, `L2 = 32`, `L3 = 32`, **32 layer stack**; `fc_0` sparse → **SqrClippedReLU ⊕ ClippedReLU nối đôi** (64 đầu vào cho fc_1) → fc_1 → lại sqr⊕clipped → fc_2 nhận nối cả hai tầng (`FC_0*2 + FC_1*2`); skip: `fwdOut += fc_0_out[L2−2] − fc_0_out[L2−1]`; thang đầu ra `600·OutputScale`. **Không có PSQT** riêng (SF hiện dùng K32H3 + 192 stack + pawn-pair).

**K6H4 (gem cho CLP):**
- `PS_NB = 689`: chỉ đánh số các (quân, ô) **hợp lệ** (`ValidBB[pc]`: sĩ chỉ 5 ô, tượng 7 ô, tốt chỉ ô có thể đứng, tướng chỉ trong cung) thay vì 14×90 = 1260 ⇒ net nhỏ hơn, mỗi trọng số được train nhiều hơn.
- 6 king bucket cho 9 ô cung + **gương trái–phải** (cột F gương về D); vua ở cột giữa E: quyết định gương bằng **"mid-mirror"** — một mã hóa 64-bit cập nhật tăng dần (`MidMirrorEncoding[pc][sq]`, cộng/trừ trong `put/remove/move_piece`, `position.h:334–370`), so với `BalanceEncoding` để chọn hướng chuẩn tắc khi thế cờ gần đối xứng ⇒ hai thế đối xứng gương luôn cho cùng đặc trưng.
- 4 "block" theo **vật chất của chính mình**: có xe × có (mã hoặc pháo) ⇒ `Dimensions = 4 · 6 · 689`. Đổi block (khi mất quân) ⇒ refresh accumulator (hiếm, chỉ khi ăn quân).
- FullThreats `Dimensions = 45547`: đặc trưng (kẻ tấn công, từ, tới, bị tấn công) chỉ cho các cặp trong `ValidPairs` (ví dụ tướng không "đe dọa" ai, sĩ không đánh xe đối phương ở ô không với tới), và **loại bản sao đối xứng** (cùng loại tấn công nhau chỉ giữ một chiều `from > to`). Cập nhật tăng dần qua `DirtyThreats` từ `do_move` (`update_piece_threats`).
- Layer stack chọn theo cân bằng vật chất (`network.cpp:111–139`): số xe ta/địch (0..2) và số mã+pháo ta/địch (0..4) → 32 bucket; file mạng lưu `layerStackFallback[]` để **bucket hiếm dùng chung trọng số với bucket khác** (`storedLayerStacks` < 32).
- Lịch sử kiến trúc (release notes): 2023-02 bucket "thiếu sĩ/tượng" (+60 Elo STC); 2023-03 gộp đặc trưng không mất mát; 2024-08 "ATT++"; 2025-06 tăng L1; 2026-01 threat features (+25 Elo); 2026-09 rescore + QAT (+25–40 Elo).

**CLP (ưu tiên):**
- (A) **Nén đặc trưng theo ô hợp lệ**: nếu loại quân nào đó không thể đứng ở vài ô (theo luật CLP/hướng), bỏ khỏi bảng. Với CLP, đặc trưng cơ bản = (vua bucket, loại, chủ, **hướng**, ô, **tầng trong ngăn xếp/có phải top**) + **đặc trưng kho** (mỗi (loại, chủ, chỉ số đếm) một đặc trưng — kiểu "thermometer" của dlshogi/YaneuraOu HalfKP-hand).
- (A) King bucket theo vùng vua + gương nếu luật CLP đối xứng trái–phải (gương phải ánh xạ cả **hướng** E↔W của quân xoay). Nếu thế đặt quân/prelude không đối xứng thì bỏ gương.
- (B) Block/bucket theo vật chất **gồm kho**: "có quân mạnh trong tay" thay đổi bản chất thế cờ (đe dọa thả). Layer stack theo (tổng quân trong kho của ta, của địch) hoặc theo giai đoạn (prelude vs trung cuộc).
- (B) `layerStackFallback`: GTX 1060 + dữ liệu ít ⇒ nhiều bucket sẽ thiếu dữ liệu; cơ chế fallback cho phép khai báo 16–32 bucket nhưng chỉ train/ lưu số bucket đủ dữ liệu.
- (C) Threat features: đắt (45k chiều, cập nhật phức tạp với chồng quân/hướng); để sau khi net cơ bản đã mạnh. Pika chỉ thêm năm 2026 sau 4 năm NNUE.
- Kích thước: bắt đầu nhỏ (FT 256–512, 1 stack hoặc 4–8 stack) vì GPU 6 GB và dữ liệu tự sinh; Pika L1=1024 dựa trên hàng trăm tỷ thế.

### 1.12 Quản lý thời gian
**Ở đâu:** Pika `timeman.cpp:120–160` (hằng số tune lại: `optConstant = min(0.0034013 + 0.00020657·logT, 0.004536)`, `maxConstant = max(3.7803 + 2.8003·logT, 2.5470)`, `optScale = min(0.017244 + (ply+2.71111)^0.43433·optConstant, 0.20577·time/timeLeft)`, `maxScale = min(7.002, maxConstant + ply/13.184)`, max `0.8237·time − overhead`); `search.cpp` (hunk `@@ -562`): `fallingEval = (16.93 + 2.73·Δavg + 0.8·Δiter)/100` clamp [0.610, 1.860]; `timeReduction` nội suy (8..17 → 0.67..1.44); `bestMoveInstability = 0.960 + 1.630·changes/threads`; `highBestMoveEffort` nội suy 78000..94000 → 0.96..0.74; **`rootMoves.size()==1` ⇒ dừng ngay** (SF thì cap 0.5 s); `increaseDepth` khi `elapsed ≤ 0.26·totalTime` (SF 0.50).
**CLP:** 3 mức thi đấu: 150 ms/nước, 1 s/nước (thời gian cố định — TM ít tác dụng, chỉ cần "dừng sớm khi chỉ 1 nước" và "không bắt đầu iteration mới nếu không kịp"), và 6 s + 0.4 s byoyomi (TM quan trọng: chi tiêu kho 6 s ở trung cuộc then chốt, phần còn lại dựa vào byoyomi). Gợi ý: (1) chỉ 1 nước hợp lệ → đi ngay (A, mọi mức); (2) với byoyomi: optimum = byoyomi·k + phần kho theo ply, như dlshogi `time_limit = remaining/(14+max(0,30−move)) + inc`, tối thiểu = byoyomi − margin (B); (3) tune `fallingEval/instability` bằng SPSA trên 6+0.4 (B).

### 1.13 Đa luồng và lịch sử
**Ở đâu:** Pika `thread.cpp` `start_thinking`: `rootPos.set(pos)` sao chép **cả StateInfo lịch sử + bloom filter** (`position.h:399–400` "Special cares for bloom filter"), không chỉ FEN như SF `set(fen)`.
**CLP:** helper thread phải có cùng lịch sử lặp, nếu không chúng sẽ đánh giá sai nước tạo lặp lần 3. **Ưu tiên A** (đúng luật trong Lazy SMP), chi phí nhỏ. Kiểm tra Kijin ngay.

### 1.14 Những thứ nhỏ khác
- `is_shuffling()` (SF #6447, Pika giữ, dùng `rule60 ≥ 10`, `repWindow ≥ 6`, `ply ≥ 20`) chặn singular extension bùng nổ trong chuỗi đi đi lại lại. CLP: dùng "số ply từ lần ăn/thả cuối" thay rule60. (B)
- `value_from_tt` hạ cấp mate score nếu `VALUE_MATE − v > 120 − r60c` (mate có thể sai do luật). CLP: hạ cấp mate nếu đường mate có thể bị cắt bởi lặp (ví dụ nếu entry được lưu ở occurrence khác) — đơn giản: không dùng mate score từ TT khi `occurrence_count ≥ 1`. (B)
- Đặc trưng correction history: `minorPieceKey` = mã+pháo (xiangqi), `pawn[bool(pieces(ROOK))]`. CLP: thêm **correction history theo khóa kho** (hand key) — eval NNUE trong game thả quân thường sai hệ thống theo thành phần kho. (B, gem)
- Root không có nước: trả `-VALUE_MATE` (không có hòa). (A)
- Chiếu trong luật 60 có giới hạn 10 chiếu mỗi bên (`check10`, `position.cpp:594–605`) — không áp dụng CLP.

### 1.15 Pipeline huấn luyện & hạ tầng test của Pikafish (web)
- Trainer: `official-pikafish/pikafish-nnue-pytorch` (fork nnue-pytorch; một phần repo "not publicly available right now" — wiki). Công cụ sinh dữ liệu đầu tiên: nhánh `tools` (gốc nodchip Stockfish tools, `gensfen`). Wiki "Advanced topics": "trained on evaluations of millions of positions at moderate search depth" (mô tả chung).
- Dữ liệu: **Pika Xiangqi Zero (px0)** — fork lc0 (`official-pikafish/px0`, `pxzero-training` fork lczero-training, `lczero-client` fork), dữ liệu công bố trên Kaggle `pikacat/px0data` (ODbL). Release 2026-09-06: "hundreds of billions of positions, all rescored with a strong Px0 net" + Quantization-Aware Training.
- Bootstrap net đầu tiên: **không tìm được nguồn xác nhận**. Bối cảnh: Fairy-Stockfish (Pikafish "inspired by Fairy-SF") đã train NNUE xiangqi bằng `variant-nnue-pytorch` với dữ liệu `generate_training_data depth …` chấm bằng eval cổ điển/NNUE cũ — con đường chuẩn "HCE → gensfen độ sâu thấp → net 1 → gensfen bằng net 1 → …". Sau đó Pikafish chuyển sang dữ liệu zero (px0). Đánh dấu là suy luận.
- Hạ tầng test: PikaFishtest (backend fork fishtest) + frontend, `test.pikafish.org`, worker `visualgpt`; tune "SMP MTC" (release 2023-12-03); SPRT kiểu fishtest. Pika còn dùng `WDL_model` và `matetrack`.
- Elo các bản (release notes): 2022-10 → 2026-09 mỗi bản +20…+60 Elo, chủ yếu từ **net/dữ liệu**, phần còn lại từ tune.

**CLP bài học:** sức mạnh cuối cùng của Pikafish đến từ **dữ liệu chấm bởi một engine zero mạnh** chứ không phải từ search riêng. Với 1 GTX 1060, Kijin không thể chạy lc0-quy-mô, nhưng có thể dùng "value-net teacher" nhỏ kiểu dlshogi (Phần 2) để chấm lại thế cờ từ self-play alpha-beta. (B)

---

## Phần 2. dlshogi: mạng sâu cho game thả quân

### 2.1 Đặc trưng đầu vào (input planes)
**python-dlshogi2** `pydlshogi2/features.py:12–35`:
- 14 loại quân × 2 màu = 28 plane bàn cờ (one-hot 9×9).
- Kho: với mỗi màu, `sum(MAX_PIECES_IN_HAND) = 38` plane (tốt 18, hương 4, quế 4, ngân 4, kim 4, giác 2, xe 2); plane thứ k của loại X được **tô đầy 1 nếu số quân X trong kho > k** (mã hóa nhiệt kế/unary) ⇒ 76 plane. Tổng `FEATURES_NUM = 104`.
- **Góc nhìn bên đi**: nếu trắng đi, bàn quay 180° (`piece_planes_rotate`) và đảo thứ tự kho.
**python-dlshogi (v1)** `pydlshogi/features.py:7–28`: giống vậy (mỗi số lượng một plane đầy 1/0), quay 180° bằng `bb_rotate_180`.
**dlshogi-zero** `dlshogi_zero/features.py:4–49`: kiểu AlphaZero — **8 bước lịch sử × 45 plane** (14+14 quân, **3 plane số lần lặp (1/2/3)**, 7+7 số quân trong kho chuẩn hóa `num/max`), + 1 plane màu + 1 plane `tanh(movecount/150)` ⇒ 362 plane.
**DeepLearningShogi C++** (`cppshogi.cpp`, web): thêm **plane ô bị tấn công theo từng loại quân** (`PIECETYPE_NUM + pt − 1`), **plane số kẻ tấn công 1/2/3+** (`MAX_ATTACK_NUM`), kho ở `features2` (broadcast), **plane "đang bị chiếu"**.

**CLP:** plane bàn = (loại 8 × hướng 4 × chủ 2) cho quân top + plane "chiều cao ngăn xếp"/ quân dưới (ít nhất: loại quân ngay dưới top, hoặc tổng giá trị ngăn xếp), kho Reserve/Prisoners theo nhiệt kế, plane bị tấn công + số kẻ tấn công (giúp rất nhiều với quân có hướng), plane bị chiếu, **plane số lần thế hiện tại đã xuất hiện (0/1/2)** (theo dlshogi-zero — luật lặp 3 thua của CLP làm thông tin này quyết định), plane "giai đoạn prelude". Quay 180° theo bên đi (xoay luôn hướng quân). Gain: thiết kế chuẩn; cost: chỉ dùng cho mạng CNN (teacher/policy), NNUE dùng đặc trưng thưa riêng. **Ưu tiên B**.

### 2.2 Mã hóa nhãn nước đi (policy head), gồm nước thả
**python-dlshogi2** `features.py:3–89`: 20 "hướng" = 10 hướng đi (8 hướng vua + 2 hướng quế `UP2_LEFT/RIGHT`) × {không phong, phong} + 7 plane thả (mỗi loại quân trong kho một plane) ⇒ `MOVE_PLANES_NUM = 27`, `MOVE_LABELS_NUM = 27·81 = 2187`; nhãn = `hướng·81 + ô_đích` (theo **ô đích**, quay 180° nếu trắng). Hướng được suy ra từ dấu (dx, dy) — quân trượt xa dùng cùng hướng với bước 1 (vì từ (ô đích, hướng) và bàn cờ có thể suy ra ô xuất phát gần như duy nhất).
**dlshogi-zero** `features.py:51–100`: kiểu AlphaZero theo **ô xuất phát**: 64 "queen moves" (8 hướng × 8 khoảng cách) + 2 quế, × phong ⇒ 132, + 7 thả (theo ô đích) ⇒ `MAX_ACTION_PLANES = 139`, 139·81 nhãn.
**Policy head** (`network/policy_value_resnet.py:146–164`): conv 1×1 → 27 plane, flatten, cộng **bias riêng cho từng nhãn** (`Bias(MOVE_LABELS_NUM)`) — không FC. Khi dùng: chỉ lấy logit của nước hợp lệ rồi softmax có nhiệt độ (`mcts_player.py:592–611`).

**CLP:** đề xuất nhãn = `(plane, ô đích)` với
- plane đi: (hướng di chuyển D) × (hướng quân sau nước 4) — nếu nước đi kèm đổi hướng; số D tùy tập nước của 8 loại quân CLP (gom nhóm như dlshogi: trượt cùng hướng một plane);
- plane `team` (đi cả ngăn xếp?) nếu khác `single` — theo rule.md: `single`/`team`;
- plane xoay tại chỗ: 4 (hướng mới) hoặc 3 (quay trái/phải/180);
- plane thả: (loại 8) × (hướng 4) × (kho Reserve/Prisoners nếu luật phân biệt) = 32–64.
Tổng cỡ ~100–150 plane × 81 ≈ 8k–12k nhãn — vẫn nhỏ. **Ưu tiên B** (cần cho policy net/teacher).

### 2.3 Value head và đầu ra
`policy_value_resnet.py:149–171`: conv 1×1 → 27 kênh → BN → ReLU → FC 256 → FC 1 (logit); train bằng `BCEWithLogits` với kết quả ván {0, 0.5, 1}; khi chơi `sigmoid` ⇒ xác suất thắng. dlshogi-zero: value `tanh`, loss MSE với z ∈ {−1,0,1}. Đổi win-rate → cp: `cp = −600·ln(1/p − 1)` (`mcts_player.py:507–511`).
**CLP:** value = P(thắng) (không có hòa ⇒ nhãn nhị phân sạch, BCE là đúng nhất). Hệ số 600 cũng là thang để quy đổi eval Kijin ↔ win-rate khi trộn target (xem 2.6). **Ưu tiên B**.

### 2.4 MCTS / PUCT
**python-dlshogi2** `player/mcts_player.py`:
- Chọn: `ucb = q + c_puct · sqrt(N)/(1+n) · p`, `c_puct = 1.0`, `u = 1` khi `N == 0`, nút chưa thăm `q = 0` (`:480–490`).
- Virtual loss = 1, batch 32 lá, đánh giá GPU theo lô; quỹ đạo bị "DISCARDED" khi trúng lá đang chờ, nếu > batch/2 bị bỏ thì đánh giá sớm (`:329–397`).
- Lá mới: kiểm tra lặp (`board.is_draw()` → hòa 0.5 / thắng–thua chiếu dai / ưu thế–liệt thế), **mate 3 nước** (`board.mate_move(3)`) và tuyên bố nhập ngọc ⇒ gán thắng ngay; không nước ⇒ thua (`:417–451`).
- Tái sử dụng cây giữa các nước (`uct_node.py:53–91`, `release_children_except_one`).
- Root: trước khi search, nếu biết thắng thì tìm mate 3; nếu không bị chiếu tìm mate 1 (`:257–267`).
- Thời gian: `time_limit = remaining/(14 + max(0, 30 − move)) + inc`, byoyomi là sàn; dừng sớm khi `first − second > playout_dự_kiến_còn_lại`; **kéo dài ×2 một lần** nếu sau nước 20, còn thời gian > 2×limit, và (nước nhiều visit nhất < 1.5× nước nhì hoặc win-rate của nước nhì cao hơn) (`:536–581`).
**dlshogi-zero** `agent/selfplay_agent.py`: AlphaZero `c = ln((N + 19652 + 1)/19652) + 1.25`, Dirichlet `α = 0.15, ε = 0.25` ở root, nút chưa thăm `q = −1` (FPU bi quan) (`:20–24, 432–448`).
**python-dlshogi v1** `uct/uct_node.py`: UCT trên **bảng băm nút** (khóa Zobrist + màu + số nước) — tương tự TT cho MCTS.

**CLP (alpha-beta):** MCTS không thay alpha-beta của Kijin (CPU 10 luồng, GTX 1060). Dùng được: (1) **mate-check tại lá/nút nông** — với game thả quân, một mate-1/mate-3 nhanh ở nút (YaneuraOu `mate1ply`) + df-pn ở root/luồng riêng là chuẩn của shogi (B); (2) **luật dừng sớm** "nước tốt nhất không thể bị vượt" ↔ alpha-beta: dừng khi PV ổn định và lề điểm lớn (đã có dạng `bestMoveInstability`) (C); (3) **kéo dài thời gian khi 2 nước đầu sát nhau** — với byoyomi 0.4 s thì chỉ áp dụng cho kho 6 s (C).

### 2.5 Sinh dữ liệu self-play (dlshogi-zero)
`selfplay_agent.py`: 800 playout/nước; **30 nước đầu chọn theo phân phối visit** (đa dạng khai cuộc), sau đó argmax (`:326–335`); ván > 512 nước = hòa; ngưỡng resign `1.0` (tắt); lưu mỗi thế: 8 thế lịch sử + **số lần lặp**, danh sách nước hợp lệ + **số visit** (soft target), số nước, kết quả ván gán cho toàn ván (`:240–266, 396–410`); cửa sổ train = **1,000,000 ván gần nhất** trong SQLite, lấy mẫu ngẫu nhiên theo rowid (`database.py`).
`python-dlshogi2/utils/csa_to_hcpe.py`: chuyển kỳ phổ engine: chỉ giữ ván kết thúc bằng đầu hàng/sennichite/tuyên bố, ≥ 50 nước, **rating cả hai ≥ 3500**; mỗi thế lưu `hcp` (32 byte Huffman), `eval` của bên đi (clip int16), `bestMove16`, `gameResult` — định dạng **hcpe 38 byte**. Tách train/test **theo ván** (không theo thế) để tránh rò rỉ.
**CLP:** (A) tách train/validation theo **ván**; (A) lưu cả `eval` (search score) và `kết quả ván` cho mỗi thế (để trộn λ); (B) ngẫu nhiên hóa các nước đầu (Kijin: chọn trong MultiPV với nhiệt độ ở 16–30 ply đầu) để đa dạng; (B) lưu số lần lặp và "nước tốt nhất" để có thể train policy sau này. Hạn chế: không dùng thế do Homei sinh/chấm (CLAUDE.md).

### 2.6 Huấn luyện: loss, trộn kết quả và eval
**python-dlshogi2** `train.py:34–113`: SGD momentum 0.9, weight decay 1e-4, lr 0.01, batch 1024; `loss = CE(policy, nước_thật) + BCEWithLogits(value, kết_quả)`; dlshogi v1 `train_policy_value_resnet.py:129` giống vậy (Chainer).
**DeepLearningShogi `dlshogi/train.py`** (web): mặc định `resnet10_swish`, SGD Nesterov, `clip_grad_max_norm = 10`, và
- `loss = loss_policy + (1 − λ)·BCE(value, result) + λ·BCE(value, value_target)` với **`val_lambda = 0.333`** (tùy chọn giảm dần `val_lambda_decay_epoch`);
- `value_target` = win-rate từ eval: `1/(1 + exp(−eval/a))`; `use_evalfix` **fit `a` theo từng file** bằng `curve_fit(score_to_value, eval, result, p0=[300])` (`data_loader.py`). (Hằng số `a ≈ 756` hay được nhắc cho dlshogi **chưa xác minh** được; gist của tác giả, ví dụ https://gist.github.com/TadaoYamaoka/07c5ca2f067741b2f01613dfcada4895, cho thấy `a` được **fit bằng `curve_fit`** trên dữ liệu ván, khởi đầu 600, bỏ thế có điểm mate/0 — tức là `a` là số đo từ dữ liệu, không phải hằng số chọn tay.)
- policy soft target từ **visit các ứng viên** (định dạng hcpe3) với `temperature`, `use_average` (gộp thế trùng);
- `--beta`: **entropy regularization** cho policy; `--use_critic`: trọng số policy theo `z = result − value + 0.5` (advantage);
- SWA dạng EMA (`swa_freq 250`, `swa_n_avr 10`), AMP fp16/bf16.
- Không thấy **label smoothing** trong các file đã đọc.
**dlshogi-zero** `train.py:228–246`: policy CE với phân phối visit (soft), value MSE, L2 1e-4, momentum 0.9.

**CLP / NNUE:**
- (A) **Trộn λ giữa kết quả ván và eval** là đúng thứ nnue-pytorch gọi `lambda`; dlshogi dùng 1/3 trọng số cho eval, 2/3 cho kết quả (ngược với chess NNUE thường λ≈0.7–1.0 cho eval). Với dữ liệu Kijin tự chơi, eval search độ sâu thấp nhiều nhiễu ⇒ thử λ ∈ {0.3, 0.5, 0.7} qua SPRT. CLP không có hòa ⇒ kết quả nhị phân, rất hợp BCE.
- (A) **Fit hệ số `a` (eval → win-rate) từ dữ liệu** thay vì đặt tay (như `use_evalfix`): giữ thang eval của Kijin nhất quán giữa các thế hệ net.
- (B) Gộp thế trùng (`use_average`): khai cuộc CLP lặp nhiều — trung bình nhãn của thế trùng giảm nhiễu và giảm thiên lệch.
- (B) EMA/SWA trọng số khi train NNUE — rẻ, thường +vài Elo.
- (C) Entropy/critic chỉ cho policy net.

### 2.7 Mẹo khởi tạo/bootstrapping
- `python-dlshogi/utils/transfer_policy_to_value.py`: khởi tạo value net bằng **trọng số thân của policy net** đã train (chuyển giao). CLP: nếu train policy từ kỳ phổ trước (HvH, self-play), dùng làm khởi tạo cho value/teacher (C).
- `player/search1_player.py`: "search 1 ply bằng value net" — duyệt mọi nước hợp lệ, batch GPU, chọn nước có value tốt nhất. Là baseline cực rẻ để kiểm tra chất lượng teacher (C).
- dlshogi ban đầu học có giám sát từ **kỳ phổ engine mạnh (rating ≥ 3500)** trước khi tự chơi. CLP: ván người thật `CLP_dataset\LPGF\HvH` + self-play Kijin (không dùng Homei/Ryuugin).

### 2.8 Ý tưởng dlshogi dùng được trong engine alpha-beta (Kijin)
1. **Value-net teacher để chấm dữ liệu NNUE** (đúng con đường Pikafish đi với px0). Mạng ResNet nhỏ (6–10 block, 64–128 kênh, 81 ô) trên GTX 1060: ước lượng vài nghìn thế/giây (fp16 không có tensor core trên Pascal ⇒ dùng fp32) ⇒ ~10⁸ thế/ngày làm việc. Teacher train từ (kết quả ván + eval Kijin) rồi chấm lại thế; trộn nhãn teacher với kết quả ván. Rủi ro: teacher yếu hơn search Kijin ⇒ chỉ có lợi khi teacher đã vượt eval tĩnh của Kijin ở cùng thế; đo bằng loss kết quả ván trên tập validation. **B**.
2. **Policy net nhỏ để sắp xếp nước** — giá trị lớn nhất ở CLP vì branching 1000–2000 (LMP/LMR sống chết nhờ thứ tự). Không thể gọi CNN ở mọi nút; khả thi:
   - chỉ ở root và nút PV độ sâu lớn (vài nghìn lần/nước), qua GPU theo lô hoặc CPU int8;
   - **"policy head trên accumulator NNUE"**: score(m) = ⟨acc, W[nhãn(m)]⟩ — nhưng 2000 nước × 1024 MAC = 2M MAC/nút ⇒ chỉ dùng ở nút độ sâu ≥ ~6;
   - chưng cất policy thành bảng tĩnh rẻ (ví dụ prior theo (loại, hướng, vùng đích, có chiếu, có ăn)) để khởi tạo history.
   **B/C** — làm sau NNUE.
3. **Mate search chuyên biệt**: dlshogi gọi mate-3 ở mỗi lá mới và mate-1 ở root; DeepLearningShogi có df-pn (`usi/dfpn.cpp`, hash 2048 MB mặc định, xử lý thả quân bằng proof/disproof hand). CLP có thả quân ⇒ chuỗi chiếu thả dài; mate-1 nhanh trong search + df-pn ở root (một luồng trong 4) là chuẩn của shogi. Nhớ: **nước mate tạo lặp lần 3 là thua** (rule.md). **B**.
4. **Plane/đặc trưng số lần lặp** (dlshogi-zero) → trong alpha-beta tương đương khóa TT theo occurrence (1.3). **A** (qua 1.3).
5. **Soft target từ visit** — không áp dụng trực tiếp cho NNUE (một đầu ra), chỉ cho policy net. **C**.

---

## Phần 3. Bài học "chuyển Stockfish sang CLP"

1. **Chuyển khung, không chuyển hằng số.** Pikafish giữ toàn bộ search SF và tune lại mọi số. Kijin đã có PVS/TT/NMP/LMR/LMP/futility; nên bám sát cấu trúc SF hiện đại (correction history nhiều khóa, continuation history 1/2/3/4/6 ply với `CMHCMultipliers`, statScore, singular/double/triple extension, `cutoffCnt`, hindsight depth adjust) rồi để SPSA định số.
2. **Luật kết thúc ván là một phần của search, không phải của GUI.** Pikafish đưa chiếu dai/đuổi dai/luật 60 vào mọi nút, với bloom filter + khóa TT phụ thuộc lịch sử + so sánh trạng thái đầy đủ. CLP: lặp lần 3 = thua cho bên tạo ra, xét trước chiếu hết; PAT = thua; không hòa.
3. **Đừng mang những giả định của cờ vua:** "ăn quân = không đảo ngược" (sai với game thả quân), "zugzwang khi chỉ còn tốt" (CLP: kho quân ⇒ hầu như không zugzwang), "stalemate = hòa" (CLP: thua), `upcoming_repetition` (cuckoo dựa trên nước đảo ngược được — CLP có thả/xoay, không port mù quáng), `value_draw`.
4. **Bảng theo số nước phải đủ lớn:** `MAX_MOVES`, `reductions[]`, các danh sách searched, `ValueList` dung lượng — Pika đổi `reductions` sang `MAX_PLY+10` vì `MAX_MOVES` = 128; CLP phải ngược lại: ≥ 2048–4096.
5. **NNUE đặc thù trò chơi:** nén theo ô hợp lệ, bucket theo vùng vua + vật chất, gương chuẩn tắc, fallback bucket. Thêm kho/hướng/chồng quân cho CLP.
6. **Sức mạnh dài hạn = dữ liệu.** Pikafish +20…+60 Elo mỗi bản chủ yếu nhờ net mới; bản 2026-09 nhờ "rescore bằng net zero mạnh". Với tài nguyên Kijin: vòng lặp self-play → train → SPRT, sau đó teacher value-net nhỏ kiểu dlshogi.
7. **Hạ tầng test trước, tune sau:** PikaFishtest/SPRT/SPSA là thứ làm ra mọi con số. Kijin: cổng SPRT (`/kijin-gate`) + SPSA trong khung giờ cho phép.

## Phần 4. Danh sách việc ưu tiên

**A — làm ngay (đúng luật & nền tảng):**
- [ ] A1. Lặp lần 3 trong `search`/`qsearch`: bên vừa đi thua, xét trước chiếu hết/PAT; mate-check loại nước tạo lặp 3. (1.1)
- [ ] A2. Bloom filter đếm trạng thái trên đường đi + quét lịch sử chỉ khi `filter[key] ≥ 1`; cửa sổ lặp **không reset khi ăn**. (1.2, 1.1.4)
- [ ] A3. Xác minh va chạm bằng so sánh trạng thái đầy đủ (bàn, ngăn xếp, hướng, Reserve, Prisoners, lượt). (1.1.5)
- [ ] A4. Khóa TT XOR `min(occurrence, 2)`; không dùng mate từ TT khi occurrence ≥ 1. (1.3, 1.14)
- [ ] A5. Helper thread nhận đủ lịch sử + bloom của root. (1.13)
- [ ] A6. PAT = thua trong search/qsearch; shortcut "có quân trong kho + ô trống ⇒ có nước". (1.4)
- [ ] A7. Chỉ 1 nước hợp lệ ⇒ đi ngay. (1.12)
- [ ] A8. Bảng `MAX_MOVES`/`reductions` đủ dài cho 2000+ nước; NMP guard = "có quân mạnh trên bàn hoặc trong kho". (1.5, 1.8)
- [ ] A9. SEE xử lý ăn cả ngăn xếp, top mới lộ ra, giá trị quân vào kho. (1.7)
- [ ] A10. Movepick: threatByLesser theo giá trị CLP, check-squares theo (loại, hướng), thưởng nước xoay tạo chiếu. (1.9)
- [ ] A11. Dữ liệu NNUE: lưu eval + kết quả ván mỗi thế, tách train/val theo ván, trộn λ (thử 0.3/0.5/0.7), fit `a` eval→win-rate từ dữ liệu. (2.5, 2.6)
- [ ] A12. Feature set NNUE v1: (vua-bucket, loại, chủ, hướng, ô, top/không) chỉ trên ô hợp lệ + đặc trưng kho kiểu nhiệt kế; gương nếu luật đối xứng. (1.11, 2.1)

**B — sau khi có NNUE/hạ tầng SPSA:**
- [ ] B1. SPRT phương án lặp lần 2 trong cây: (a) chuẩn / (b) "lần 2 sau root = thua cho bên vừa đi" / (c) siết cửa sổ kiểu Pika. (1.1.2)
- [ ] B2. SPSA toàn bộ hằng search (bảng 1.8 là danh sách tham số cần tune).
- [ ] B3. Layer stack/bucket theo vật chất gồm kho, với cơ chế fallback bucket. (1.11)
- [ ] B4. Correction history theo khóa kho. (1.14)
- [ ] B5. Mô hình WDL theo vật chất (bàn + kho) từ self-play; scale eval theo vật chất tổng. (1.10)
- [ ] B6. Mate-1 nhanh trong search + df-pn ở root/luồng phụ (nhớ luật lặp 3). (2.4, 2.8)
- [ ] B7. TM cho 6 s + 0.4 s byoyomi: chi tiêu kho theo ply, byoyomi làm sàn; tune fallingEval/instability. (1.12, 2.4)
- [ ] B8. Sinh legal trực tiếp cho phần lớn nước (đánh dấu "chắc hợp lệ" khi không chạm tia vua). (1.6)
- [ ] B9. Value-net teacher ResNet nhỏ trên GTX 1060 để chấm lại thế cho NNUE; gộp thế trùng; EMA trọng số. (2.6, 2.8)
- [ ] B10. Mã hóa nhãn nước CLP (đi×hướng mới, xoay, thả loại×hướng) để chuẩn bị policy. (2.2)

**C — thử nghiệm:**
- [ ] C1. Threat features (kiểu FullThreats) cho CLP. (1.11)
- [ ] C2. Policy net nhỏ cho sắp xếp nước ở root/nút sâu; hoặc chưng cất thành bảng prior. (2.8)
- [ ] C3. Kéo dài thời gian khi 2 nước đầu sát nhau (kho 6 s). (2.4)
- [ ] C4. Entropy/critic/soft-visit target cho policy net; khởi tạo value từ policy. (2.6, 2.7)

---

## Nguồn web
- Pikafish README/wiki: https://github.com/official-pikafish/Pikafish , https://github.com/official-pikafish/Pikafish/wiki , https://github-wiki-see.page/m/official-pikafish/Pikafish/wiki/Advanced-topics
- Release notes: https://github.com/official-pikafish/Pikafish/releases
- Tổ chức GitHub (px0, pxzero-training, lczero-client, Networks): https://github.com/official-pikafish
- Dữ liệu px0 (ODbL): https://www.kaggle.com/datasets/pikacat/px0data
- Fairy-Stockfish variant NNUE: https://github.com/fairy-stockfish/variant-nnue-pytorch/wiki , https://github.com/fairy-stockfish/Fairy-Stockfish/wiki/NNUE
- DeepLearningShogi: https://github.com/TadaoYamaoka/DeepLearningShogi (`dlshogi/train.py`, `dlshogi/data_loader.py`, `cppshogi/cppshogi.cpp`, `usi/dfpn.cpp`)
