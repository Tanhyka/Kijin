# Nghiên cứu Gikou (技巧) và Bonanza: kỹ thuật áp dụng cho Kijin

Nguồn (chỉ đọc):
- `Docs/all reference sources/Shogi engine/Gikou-master/src/*` (Gikou 2, C++11, 2016–2017, hạng 2 WCSC26 và hạng 3 WCSC27)
- `Docs/all reference sources/Shogi engine/bonanza-master/*.c|h` (Bonanza "Feliz 0.0", C)

Ký hiệu: `G:` là `Gikou-master/src/`, `B:` là `bonanza-master/`. Số dòng lấy từ bản đã đọc.
Hằng số độ sâu: Gikou `kOnePly = 64` (types.h), nên "nửa ply" là 32. Bonanza `PLY_INC = 8` (shogi.h:89).
Đơn vị điểm: Gikou có 1 tốt = 100. Bonanza có tốt = 87 (param.h:1), `MT_CAP_DRAGON` = 2×955 = 1910 (giá trị trao đổi của long).

Bối cảnh Kijin: luật CLP có thả quân với hướng tùy ý, chồng quân (quân trên cùng điều khiển, ăn là lấy cả chồng), lặp lần 3 thì thua, hết nước thì thua, không có hòa, độ phân nhánh 1000–2000. Hiện Kijin thua nhiều ván vì **bị chiếu hết bằng thả quân mà không thấy trước**. Vì vậy phần 1 (an toàn chiến thuật rẻ) được đặt lên đầu.

---

## 0. Tóm tắt điều quan trọng nhất

1. **Cả hai engine đều không chạy df-pn trong search.** Họ dùng 3 tầng rẻ: (a) `mate1ply` ở **mọi nút qsearch không bị chiếu**, (b) `mate3` (chiếu → né → mate1) ở **mọi nút non-root của main search** và **ở cuối qsearch**, (c) cờ trong TT để không chạy lại mate3. Gikou: G:search.cc:634-650, 1099-1106, 1237-1253. Bonanza: B:search.c:193-213, B:quiesrch.c:70-86, 128-137.
2. **Qsearch của Gikou không sinh nước chiếu yên lặng.** `kDepthQsChecks = kDepthQsNoChecks = 0` (G:movepick.h:37-39), nên stage `kQuiecenceSearch0` (bắt quân + chiếu yên lặng) không bao giờ chạy. Việc phát hiện mate được giao hết cho mate1/mate3. Đây là lựa chọn có chủ ý: nhánh chiếu quá rộng khi có thả quân.
3. **Lọc nước ở root bằng qsearch (Bonanza, B:root.c:77-149).** Mỗi nước ở root được chấm bằng `-qsearch()`. Ở nút con, qsearch gọi mate1 cho đối thủ (và mate3 ở cuối). Nếu còn nước không thua thì **xóa khỏi danh sách root mọi nước có điểm < -score_max_eval** (tức là để đối thủ chiếu hết ngay). Cách này rẻ và chặn đúng lỗi "đi một nước rồi bị thả quân chiếu hết".
4. **Phát hiện đe dọa mate bằng null move (Bonanza, B:search.c:268-271).** Nếu null move trả về đúng `-(score_mate1ply - ply)`, tức là bỏ lượt thì bị chiếu hết, nút được gắn `node_mate_threat` và **tắt LMR cho mọi nước con** (B:search.c:370-371).
5. **Đặc trưng an toàn vua của Gikou** (G:evaluation.cc:270-345): bảng `king_safety[tập quân trong tay đối thủ][hướng][quân trên ô][số lượt khống chế của bên tấn công, tối đa 3][số lượt khống chế của bên phòng thủ trừ vua, tối đa 3]` trên 8 ô quanh vua. Số lượt khống chế (利き数) được **cập nhật tăng dần** bằng SIMD (ExtendedBoard). Với CLP đây là đặc trưng HCE quan trọng nhất cần thêm.

---

## 1. An toàn chiến thuật trước mate bằng thả quân (ưu tiên cao nhất)

### 1.1 Gikou `IsMateInOnePly` (G:mate1ply.cc)

**Vị trí:** toàn file. Hàm chính ở 437-488, bảng tra ở 124 và 506-543.

**Thuật toán** (bên tấn công `kColor`, vua thủ ở `ksq`):
1. Lấy số lượt khống chế ở 8 ô quanh vua cho cả hai bên trong một lệnh SIMD (`GetEightNeighborhoodControls`, G:extended_board.h:393-414):
   - `attack1` = ô bên tấn công khống chế ≥1, `attack2` = khống chế ≥2.
   - `defense` = ô bên thủ khống chế ≥2. Ngưỡng là >1 vì luôn tính cả vua.
   - `move_targets = on_board & attack2 & ~(defense|own_pieces)`: ô có thể **đi quân tới để chiếu sát** và vẫn được bảo vệ sau khi quân rời đi.
2. **Step 1, nước đi quân** (`FindMateMove`, 239-317), xét lần lượt từng loại quân. `adjacent_check_candidates_bb` cho biết ngay loại quân đó có quân nào chiếu sát được không. Nếu có, với mỗi ô đích gọi `TestMoveGivesMate` (137-227):
   - *Kiểm tra nhanh:* hợp tất cả ô mà bên tấn công có thể khống chế (`max_attacks` của quân ở ô đích, cộng `direction_bb(ksq, attack1)`, cộng toàn bộ tia xe/tượng nếu quân rời đi có thể mở đường dài). Nếu vua vẫn còn ô thoát ngoài tập này thì không phải mate.
   - Điều kiện 1: ô đích không bị quân trượt của bên thủ khống chế (với quân nhảy kiểu mã thì kiểm tra mọi quân khống chế).
   - Điều kiện 2: mọi ô thoát còn lại phải bị khống chế bởi `AttackersTo(king_to, new_occ)` **trừ quân ở ô xuất phát**.
   - Điều kiện 3: quân đi không bị ghim, hoặc đi dọc đường ghim.
3. **Step 2, thả quân.** Chỉ làm khi trong tay có quân khác tốt (tốt bị loại vì luật cấm thả tốt chiếu hết).
   - `drop_targets = on_board & attack1 & ~(defense|occ)`: ô trống quanh vua mà bên tấn công đã khống chế và bên thủ (trừ vua) không khống chế. Đó là **thả có hỗ trợ**: vua không ăn được, quân khác cũng không ăn được.
   - `evasions = on_board & ~attack1 & (~occ | own_pieces)`: các ô vua có thể chạy tới.
   - **Tra bảng `g_drop_candidates[color][drop_targets(8 bit)][evasions(8 bit)]`**, kết quả là `MateCandidates` (uint64, mỗi loại quân 8 bit hướng). Bit được bật khi thả loại quân đó ở hướng đó vừa chiếu vua vừa phủ hết `evasions`. Bảng dựng sẵn với vua đặt ở 5五 và tấn công trên bàn trống (`max_attacks_bb`), xem 506-543. Mã đặc biệt: chỉ mate khi `evasions` rỗng (520-525).
   - `FindMateDrop` (377-435): **cắt theo quan hệ trội giữa quân trong tay.** Có xe thì không thử hương. Có tượng và vàng thì không thử bạc. Có xe thì bỏ các ô thả vàng mà ô đó chính là ô tốt chiếu (thả xe ở đó tốt hơn). Có vàng thì bỏ ô thả bạc nằm trong vùng chung của bạc và vàng.
   - `TestDropGivesMate` (326-366): nếu quân thả **không chắn đường dài** của bên tấn công tới quanh vua (`long_controls(kColor,to).none()`) thì bảng đã đủ chứng minh, trả về true ngay. Nếu có chắn, mới tính lại ô thoát bằng `AttackersTo`.
4. Thứ tự thử: đi quân trước rồi mới thả. Lý do ghi trong comment là để "proof pieces" (quân cần trong tay) nhỏ nhất, phục vụ mate3. Mã thử cuối cùng.

**Vì sao hiệu quả:** phần lớn nút bị loại trong vài phép AND bit. Một lần tra bảng 64K mục cho ra ngay ô và loại quân thả có thể mate.

**Áp dụng cho CLP:**
- 8 hướng quanh vua vẫn dùng được, giữ `DirectionSet` 8 bit.
- Mỗi tổ hợp thả là (loại quân, hướng), tối đa khoảng 7 loại × 4 hướng = 28 tổ hợp, nên không nhét vừa uint64 8 bit/loại. Hai lựa chọn:
  - (a) bảng `uint8 cand[color][256][256][~28]` khoảng 3.6 MB, vẫn ổn;
  - (b) gọn hơn: `cover[combo][d]` là mask 8 bit các ô lân cận của vua mà quân `combo` thả ở hướng `d` phủ được (tính với vua ở tâm, tấn công trên bàn trống, có **tia xuyên qua vua** cho quân trượt). Khi đó: với mỗi `d` trong `drop_targets` và mỗi `combo` trong tay có `gives_check[combo][d]`, kiểm tra `(evasions & ~cover[combo][d] & ~bit(d)) == 0`. Tối đa 8×28 phép AND, vẫn rẻ.
- Quân kiểu hương có hướng xoay được: chỉ chiếu từ ô nằm trên tia ngược với hướng của nó. Với thả sát vua thì quân này giống "tốt có hướng" cộng tia xuyên qua vua.
- Quân nhảy kiểu mã CLP có các bước (-2,±1),(2,0),(2,±2), **không chặn được và không sát vua**, nên xử lý như mã Gikou: ô thả = `reverse_attacks[knight][facing?][ksq] & empty`, sau đó kiểm tra đủ (ô thả không bị bên thủ khống chế, mọi ô thoát đã bị khống chế).
- **Chồng quân:** quân thủ ở dưới một chồng không khống chế được ô nào, chỉ quân trên cùng tính. Khi quân rời một chồng, quân bên dưới lộ ra. Vì vậy Điều kiện 2 phải tính lại khống chế sau nước đi với "quân lộ ra từ chồng ở ô xuất phát". Kijin nên dùng mảng đếm khống chế (mục 3.1) và hàm `attackers_after(move)` chính xác thay vì công thức xấp xỉ.
- **Luật CLP đã đối chiếu (`ref/rule.md` §5, §6.4):**
  - Được thả lên **ô trống hoặc lên đỉnh Đội của mình** (không có Vương, size < 38). Cấm thả lên ô có quân địch. Vì vậy `drop_targets` = (ô trống ∪ ô có quân mình không phải Vương) ∩ ô quanh vua địch. Thả lên đỉnh quân mình **không** tự động có hỗ trợ (quân bên dưới bị che, không khống chế được gì). Vẫn phải đếm khống chế từ các quân khác. Lưu ý thêm: vua địch ăn quân vừa thả lên Đội thì lấy cả Đội, nên thả có hỗ trợ ở đây càng quan trọng.
  - **Không có luật cấm thả Binh chiếu hết hay hai Binh cùng cột** (§6.4, dòng 142), nên mate1 phải thử **cả Binh**, khác Gikou và Bonanza.
  - Đội chỉ gồm quân cùng màu. Đội đi nguyên khối theo vector của quân trên đỉnh và không được chồng lên quân mình (§5, dòng 130-131).
  - **Xoay tại chỗ là một nước đi** (`rotate`). Do đó **chiếu bằng xoay** (quân có hướng xoay để nhắm vào vua) là một loại chiếu không có trong shogi. Mate1 và mate3 phải sinh thêm "xoay cho chiếu", rồi kiểm tra như nước đi quân với `from == to`: không lộ ô, chỉ đổi tập tấn công.
- Hết nước thì thua: mate1 chỉ cần phát hiện "chiếu và không còn nước". Pat (không bị chiếu mà hết nước) quá hiếm ở độ sâu 1, có thể bỏ qua.

**Lợi ích / chi phí:** rất lớn. Thấy được mọi đòn thả quân chiếu hết 1 nước ở lá. Chi phí khoảng 0.1–0.5 µs mỗi lần gọi nếu có bảng và đếm khống chế. **Ưu tiên A.**

### 1.2 Bonanza `is_b_mate_in_1ply` (B:mate1ply.c)

**Vị trí:** thả quân ở 23-151, đi quân ở 153-~980 (viết tay cho từng loại quân), `can_w_king_escape` ở 2058-2104, `can_w_piece_capture` ở 1958-2005.

**Hành vi:**
- Chỉ xét **thả sát vua có hỗ trợ**: `if (!is_white_attacked(ptree,to)) continue;`, nghĩa là ô thả phải đã bị bên tấn công khống chế (37, 70, 97, 128).
- Lấy ô thả bằng giao bảng tấn công. Ví dụ ô xe thả chiếu sát là `w_gold_attacks[K] ∧ b_gold_attacks[K]`, đúng 4 ô dọc ngang (29-31). Ô tượng là `w_silver ∧ b_silver`, đúng 4 ô chéo (62-64).
- Cũng dùng quan hệ trội: có xe thì không thử hương. Có xe thì vàng chỉ thả ở ô xe không tới được (82-90). Có vàng và tượng thì bỏ qua bạc (108-121).
- `can_king_escape(to, bb_attacks)`: tạm gỡ vua (và tạm đặt quân thả) khỏi các bitboard occupancy rồi hỏi `is_attacked` cho từng ô thoát. Đây là cách xử lý **tia xuyên qua vua** đơn giản.
- `can_piece_capture(to)`: bên thủ có ăn được quân chiếu không, có kiểm tra ghim (`IsDiscoverWK(from,to)`: quân ăn bị ghim với vua thì bỏ).
- Khi đi quân: bỏ qua bên thủ ăn quân chiếu nếu đó là chiếu mở (`IsDiscoverWK`). Loại nước làm lộ vua phe mình (`IsDiscoverBK`, 188-190).

**Vì sao:** cách làm thô hơn Gikou nhưng dễ cài. Mẹo "tạm gỡ vua khỏi occupancy" là cách đúng để tính ô thoát khi quân trượt chiếu.

**Áp dụng CLP:** dùng làm **bản cài đặt đầu tiên** (dễ kiểm chứng): với mỗi (loại, hướng) trong tay, mỗi ô `to` trong `reverse_check_squares ∩ empty` và `to` có hỗ trợ (hoặc `to` không kề vua), gọi hai hàm `can_escape` và `can_capture`. Sau đó tối ưu dần theo cách bảng của Gikou. Quân nhảy kiểu mã CLP không cần hỗ trợ vì không sát vua. Lưu ý: Bonanza **bỏ qua thả chiếu từ xa** (xe hoặc tượng cách vua vài ô) trong mate1. Đó là phần mate3 và search phải bắt. Với CLP có thể thêm "thả xe/hương có hướng từ xa khi mọi ô chặn đều không có quân thủ khống chế và tay đối thủ trống", nhưng làm sau. **Ưu tiên A** (bản đơn giản).

### 1.3 Gikou `IsMateInThreePlies` (G:mate3.cc, G:mate3.h:43-56)

**Hành vi:**
- Chỉ sinh **chiếu sát/không chặn được** (`kAdjacentChecks`: chiếu từ 8 ô quanh vua, hoặc chiếu bằng mã), G:movegen.cc:1326-1360 (đi quân và thả). Comment trong mate3.h ghi rõ: "chỉ xét chiếu không thể chặn để tăng tốc" (tham khảo 岸本章宏, 『コンピュータ将棋の進歩6』).
- **Cắt trước** (74-92): nếu nước thả nằm sát vua và **không có hỗ trợ**, giả lập "thả + vua ăn lại" bằng một hàm hai ply rẻ (`MakeDropAndKingRecapture`). Nếu sau đó bên tấn công không có mate1 thì bỏ nước chiếu này.
- `IsMatedInTwoPlies` (119-162): sinh nước né bằng `EvasionPicker` **không có chặn**: vua ăn quân chiếu, quân khác ăn quân chiếu, vua ăn quân khác, vua chạy. Comment 61-62 ghi "không sinh nước chặn". **Nếu một nước né lại chiếu ngược thì coi như không mate** (134-137). Mọi nước né đều phải dẫn tới mate1.
- Kết quả gồm `mate_distance` và proof pieces.

**Gọi ở đâu:**
- Main search: mọi nút non-root sau static futility và trước null move, trừ khi TT có cờ `skip_mate3` (G:search.cc:634-650). Khi tìm thấy mate, lưu TT exact và trả `mate_in(ply+dist)`.
- QS: ở cuối nút không bị chiếu (1237-1253).
- TT: `Save(..., skip_mate3 = mate3_tried || score ≥ mate)` (1026-1030). Cờ này không bị xóa khi ghi đè cùng khóa (G:hash_table.cc:65-68).

**Áp dụng CLP:**
- Chiếu không chặn được trong CLP gồm chiếu sát (bước 1 ô của mọi quân) và chiếu bằng quân nhảy kiểu mã (5 hướng nhảy).
- Thả sát vua có hỗ trợ là nguồn chính của các đòn chiếu hết bằng thả quân mà Kijin đang thua. Mate3 ở mọi nút sẽ bắt được kiểu "thả chiếu, vua chạy, thả tiếp chiếu hết".
- Chi phí: mỗi chiếu sát kéo theo 1–8 nước né, mỗi nước né một mate1. Với độ phân nhánh CLP thì số chiếu sát nhỏ (≤ 8 ô × số loại trong tay × 4 hướng). Phải cắt mạnh: chỉ thử hướng nào thật sự cho chiếu, và áp dụng quan hệ trội giữa quân trong tay.
- **Nên làm phía phòng thủ trước:** ở nút của ta, chạy mate3 cho **đối thủ** (giả lập null move) như một phép phát hiện đe dọa (mục 1.6).

**Lợi ích / chi phí:** lớn. Theo Gikou thì mate3 rẻ nhờ bộ lọc. Phải đo % NPS (Gikou có biến đếm `g_mate3_tried/nodes`, 47-52). **Ưu tiên A.**

### 1.4 Bonanza `is_mate_in3ply` (B:mate3.c, B:genchk.c)

**Khác với Gikou:**
- Sinh **tất cả nước chiếu** (`GenCheck`), có cả chiếu từ xa và chiếu mở (B:mate3.c:46).
- **Mẹo bỏ theo tia (rất rẻ):** genchk gắn cờ `MOVE_CHK_CLEAR` cho thả sát (dist = 1) và `MOVE_CHK_SET` cho thả xe/hương/tượng ở xa (dist > min_dist, với min_dist = 2 hoặc 3 tùy vua ở mép), xem B:genchk.c:581-660. Trong mate3, nếu một nước có cờ SET thất bại và **nước trả lời không phải nước ăn ở ô thả** (tức là bị chặn hoặc vua chạy), thì bỏ các nước thả xa hơn trên cùng tia cho tới nước CLEAR kế tiếp (B:mate3.c:52-53, 69-73).
- `mate3_and` (80-118): các pha né là vua ăn quân chiếu, quân khác ăn quân chiếu, vua ăn quân khác, vua chạy, chặn bằng nước đi quân hoặc thả.
  - **"Chặn yếu"** (ô chặn không được bên thủ khống chế): kiểm tra thêm `mate_weak_or`, cho bên tấn công ăn quân chặn rồi đệ quy `mate3_and` (121-172). Thực chất là mate 5 ply cho đúng trường hợp này.
  - Giả định tạm (B:mate3.c:686-693, 770-780): "một quân chặn **có hỗ trợ** ở xa vua (dist > min_chuai) sau một đòn thả chiếu thì cứu được vua ít nhất 2 ply", nên dừng ngay và báo không mate. Đồng thời không đệ quy thả chặn ở ô không có hỗ trợ.
  - Pha `mate_intercept_drop_sup` thì trả 0 ngay (93-96).
- Gọi ở: main search khi không bị chiếu và cờ `node_do_mate` bật (B:search.c:193-213); QS ở cuối khi `qui_ply < 7` (B:quiesrch.c:128-137). TT xóa `node_do_mate` khi giá trị TT không phải mate (B:hash.c:376, 429).

**Áp dụng CLP:** quân trượt xe/tượng và quân kiểu hương có hướng cho các đòn thả chiếu xa. Mẹo bỏ theo tia giúp đưa chiếu xa vào mate3 mà không nổ chi phí. Nên làm theo hai bước: Gikou-style (chỉ chiếu không chặn được) trước, sau đó thêm thả xa có cờ SET/CLEAR. **Ưu tiên B** (bản mở rộng).

### 1.5 Mate1 trong qsearch và ở root

- Gikou QS: gọi `IsMateInOnePly` ngay khi vào nút không bị chiếu, **trước cả stand-pat** (G:search.cc:1099-1106). Tìm thấy thì trả `mate_in(ply+1)` và lưu TT.
- Bonanza QS: gọi mate1 khi `qui_ply == 1` (trừ nút root ply 2 đang bị chiếu) hoặc `1 < qui_ply < 7` và không bị chiếu. Mate1 đặt **sau** stand-pat cut (B:quiesrch.c:48-86). Cuối QS thì gọi mate3.
- Bonanza main search: trước TT có ràng buộc "điểm tệ nhất là bị mate, điểm tốt nhất là mate trong 1" (B:search.c:126-144). Đây là bản mate-distance pruning sớm.
- **Lọc root của Bonanza** (B:root.c:77-149): mỗi nước root được chấm bằng `-search_quies(...)`. Bỏ chiếu liên hoàn (perpetual). Nếu nước tốt nhất ≥ -score_max_eval thì **cắt khỏi danh sách mọi nước bị chấm là bị mate**. Đây cũng là thứ tự sắp xếp root ban đầu.

**Áp dụng CLP:** làm đúng như Bonanza ở root cho Kijin. Chi phí chỉ khoảng 1–2 nghìn qsearch mỗi nước đi thật, không đáng kể. Bên trong QS thì đặt mate1 trước stand-pat như Gikou, vì "stand pat" không có nghĩa khi đối phương có mate1. Chú ý: mate1 ở QS là mate **của bên đang đi**. Để phòng thủ (đối phương có mate1 nếu ta đi nước yên lặng), xem 1.6. **Ưu tiên A.**

### 1.6 Phát hiện đe dọa (threat detection)

1. **Null-move mate threat (Bonanza, B:search.c:268-271):** nếu `value == -(score_mate1ply - ply)` sau null move thì bật `node_mate_threat`. Cờ này **tắt LMR** (B:search.c:370-371) và được lưu trong TT (`state_node_hash = utemp & node_mate_threat`, B:hash.c:307, 374). Áp dụng cho Kijin: trong NMP, nếu `null_score <= mated_in(ply+2)` thì đánh dấu `threat = true`: không LMR, không LMP/futility cho nước yên lặng, và có thể +1 extension cho nước phòng thủ. **Ưu tiên A.**
2. **Gikou không trả điểm mate từ null move:** `if (null_score >= kScoreMateInMaxPly) null_score = beta;` (G:search.cc:676-682). Gikou cũng không dùng NMP khi bị chiếu hoặc khi `|beta|` là điểm mate. **Ưu tiên A** (sửa nhỏ).
3. **"Có thể chiếu hiệu quả bằng thả" (Gikou, G:move_feature.cc:1938-1958):** tập ô `opponent_effective_drop_checks`, tức ô ta *không* khống chế (trừ vua), đối thủ khống chế, trống, và từ đó một quân trong tay đối thủ chiếu được vua ta. Mã thì xét mọi ô có đối thủ khống chế. Gikou dùng nó làm feature trong move probability. Với Kijin, có thể dùng trực tiếp:
   - (a) trong eval: phạt `k × popcount(effective_drop_checks)` theo loại quân trong tay đối thủ;
   - (b) trong pruning: nếu tập này khác rỗng thì không áp dụng futility/LMP mạnh cho các nước phòng thủ (thả chặn, thêm khống chế);
   - (c) trong move ordering: thưởng cho nước làm tập này nhỏ lại.
   **Ưu tiên A** (chi phí thấp nếu có đếm khống chế).
4. **Ô nguy hiểm quanh vua (Gikou, 1926-1936):** `dangerous_king_neighborhood_squares` là ô trong 8 ô quanh vua mà đối thủ khống chế nhiều hơn ta (không tính vua). Gikou thưởng nước thả quân thêm khống chế vào các ô này (`kReinforcementOfOurCastle`, 1084-1088) và nước thả chặn tia dài vào khu vua (`kBlockOfLongAttacksToOwnCastle`, 1078-1082).
5. **"Tạo lỗ hổng trong trận địa mình" (Gikou, 1184-1196):** đếm số ô ở 3 hàng cuối phía ta mà đối thủ thả được quân, ta không khống chế và không chiếm. Nếu nước đi làm số này tăng thì đó là feature xấu. Áp dụng CLP: dùng như một penalty trong move ordering hoặc LMR ("nước làm tăng số ô thả an toàn cho đối thủ gần vua ta thì giảm nhiều hơn"). **Ưu tiên B.**

### 1.7 Gia hạn khi chiếu, khi chỉ có một nước trả lời, khi ăn lại

- Gikou: chiếu không thua theo SEE được +1 ply, chiếu thua SEE được +½ ply, và **chỉ khi nước đó chưa thuộc diện move-count pruning** (G:search.cc:787-794).
- Bonanza:
  - `EXT_CHECK` = 1 ply;
  - `EXT_ONEREP` = ½ ply khi bị chiếu mà chỉ có 1 nước né (`move_last[ply]-move_last[ply-1]==1`);
  - `EXT_RECAP1` = ¼ ply, `EXT_RECAP2` = ½ ply khi ăn lại ở cùng ô bằng nước bắt quân tốt nhất (hoặc nước thứ hai nếu chênh < 1 tốt) sau một nước ăn hoặc phong cấp (B:search.c:329-363, shogi.h:113-116).
- **Giới hạn gia hạn theo ply** (B:shogi.h:232-236): khi `ply > 2×iteration_depth` thì extension giảm tuyến tính và về 0 ở `4×iteration_depth`. Chống nổ cây khi có chuỗi chiếu bằng thả.
- **Đếm chiếu liên tiếp** `nsuc_check[ply+1] = nsuc_check[ply-1]+1` dùng cho phát hiện chiếu liên hoàn (B:search.c:333-334).

Áp dụng CLP: chiếu bằng thả quân rất nhiều. Nên dùng: check-ext đầy đủ chỉ khi SEE ≥ 0 (Gikou), ½ ply khi né duy nhất, và giới hạn kiểu Bonanza. **Ưu tiên A** (giới hạn extension và SEE gating), **B** (ăn lại, né duy nhất).

---

## 2. Search (Gikou dựa trên Stockfish 7; Bonanza tự thiết kế)

### 2.1 Gikou: các hằng số pruning (G:search.cc)

| Kỹ thuật | Dòng | Công thức |
|---|---|---|
| Razoring | 79-81, 607-623 | `!PV && d<4 && eval+512+32d ≤ α && !ttMove`. Nếu `d≤1` và `eval+razor(3)≤α` thì vào QS luôn. Nếu không thì QS ở `α-margin`. |
| Static futility (RFP) | 87-91, 625-632 | `d<7`, margin = `(120 + 80·progress)·d`. **Margin lớn dần về cuối ván** (theo 進行度). |
| Null move | 652-683 | `!PV && d≥2 && eval≥β`, `R = 3 + d/4 + (eval-β)/200` (đơn vị ply), không trả điểm mate. |
| ProbCut | 685-717 | `d≥5`, `rβ = β+200`, `rdepth = d-4`, chỉ thử nước bắt quân có SEE > `rβ - static`. |
| IID | 719-731 | `d≥6`, không có ttMove, PV hoặc `static+256≥β`, độ sâu `d·3/4-2`. |
| Singular ext | 744-749, 796-815 | `d≥8`, TT lower, `ttDepth ≥ d-3`, `rβ = ttScore - 3·d(ply)`, tìm ở `d/3`. |
| Move-count pruning | 83-85, 829-833 | `d<16`, `mc ≥ (PV?8:6)·d`, và **chỉ khi gain<0 và history<0**. |
| Futility nước con | 838-846 | `predicted_depth<7`: `static + margin(pd) + 128 + gain[move] ≤ α` thì bỏ. |
| SEE pruning | 848-851 | `d<4` và SEE<0 thì bỏ (nước yên lặng). |
| LMR | 121-143, 911-918 | `pv: ln d·ln mc/3`, `nonpv: 0.33 + ln d·ln mc/2.25`. Non-improving nonPV +1 (nếu >2) hoặc +½. cut_node +1, history<0 +½. countermove -1. |
| LMR re-search | 929-933 | Nếu reduction ≥ 4 ply và fail-high thì tìm lại ở độ sâu trung gian `new_depth-2`, sau đó mới full. |
| Aspiration | 345-391 | Từ iteration ≥ 5, half window 64, nhân ×1.5 mỗi lần. Fail-low thì `β=(α+β)/2` và **bật panic mode** (kéo dài thời gian). |

**Gains (評価値ゲイン)** (G:search.cc:598-605, G:stats.h:126-161): bảng theo `move.PerfectHash()` lưu trung bình `-(prev static) - static` của nước yên lặng (sum/count, chia đôi khi count ≥ 256). Dùng trong futility (`+gains_[move]`) và move-count pruning. Áp dụng CLP: key = (loại quân, hướng, to, drop?). Nó cho một "futility margin riêng cho từng nước", hữu ích khi một nước thả có tác động lớn khác thường. **Ưu tiên B.**

**Không pruning khi best_score còn là mate-loss** (`best_score > kScoreMatedInMaxPly`, 826): bảo đảm luôn tìm ít nhất một lối thoát trước khi cắt. **Ưu tiên A** (Kijin nên kiểm tra mình đã có điều kiện này chưa).

**Futility theo progress:** cuối ván margin lớn hơn, vì eval dao động mạnh khi có thả quân sát vua. Áp dụng CLP: `margin = (120 + 80·phase)·d`, với phase tính từ số quân trong tay và số quân gần vua. **Ưu tiên B.**

### 2.2 Gikou: realization probability (実現確率) thay LMR ở độ sâu lớn

- G:search.cc:888-918, G:movepick.cc:326-344, G:move_probability.h:130 (`kAppliedDepth = 8 ply`).
- Khi `depth ≥ 8 ply`, MovePicker sinh **tất cả** nước hợp lệ, tính xác suất softmax từ mô hình tuyến tính trên đặc trưng nước đi (G:move_feature.cc:55-299, có cache) rồi sắp theo xác suất.
- Reduction = `min(-log2(p)·(PV?0.75:1) - 1, PV?4.5:6)` ply. Nếu < 1 thì không giảm.
- Áp dụng cho cả nước bắt quân khi depth ≥ 8.
- Học (G:move_probability.cc:304-347): cross-entropy softmax, teacher là nước trong kỳ phổ, kèm history/gain thu được từ một search 7 ply ở 2 ply trước; AdaDelta+momentum, L2 = 5, bỏ 24 ply đầu.
- Áp dụng CLP: tốn kém. Có thể dùng **policy của Ryuugin/NNUE** hoặc một mô hình tuyến tính học từ self-play để thay. Ý tưởng "reduction = -log2 p" đáng thử khi đã có policy. **Ưu tiên C.**

### 2.3 Gikou: move ordering (G:movepick.cc, G:stats.h)

- Thứ tự stage: hash → captures (MVV-LVA, bỏ SEE<0 vào cuối) → killers (2) + countermoves (2) + followup moves (2) → quiet có score>0 (sắp xếp) → quiet còn lại (**chỉ sắp khi depth ≥ 3**) → bad captures.
- History: `table[to][piece]`, cộng/trừ `d²` (d tính bằng ply), bão hòa ±250 (G:stats.h:56-81). Có countermove history `[prev.to][prev.piece][to][piece]`. Quiet score = `history + cmh` hoặc `history + fmh`.
- Followup move chỉ cập nhật khi nước trước đó là hash move (G:search.cc:1302-1305).
- Evasion: SEE<0 xếp cuối, bắt quân xếp đầu (MVV-LVA + kMax), còn lại theo history.
- **Giá trị trao đổi = 2× giá trị quân** (G:material.cc:49-66). Ăn được quân thì đối thủ mất quân và ta có thêm quân trong tay. Quân đã phong cấp: `value + value(gốc)`. **CLP: giá trị trao đổi của một chồng = tổng giá trị trao đổi của cả chồng**, vì ăn là lấy cả chồng. MVV phải dùng tổng chồng. **Ưu tiên A.**
- Sinh nước thả (G:movegen.cc:296-378): gom loại quân trong tay vào mảng rồi sinh "tối đa 6 nước mỗi ô" bằng template theo số loại. Áp dụng: duyệt ô ở vòng ngoài, (loại, hướng) ở vòng trong, giúp tận dụng cache. Đồng thời **bỏ các hướng tương đương** cho quân đối xứng (ví dụ vàng/bạc có hướng nếu luật cho xoay). Nếu hai hướng cho cùng tập tấn công thì chỉ sinh một. **Ưu tiên B.**
- Nước chiếu bằng thả: `attackers_to<color,pt>(ksq, occ) & empty`, tức tấn công ngược từ vua (G:movegen.cc:452-472). CLP: bảng `reverse_attack[pt][facing][ksq]` cho quân bước và quân nhảy; quân trượt thì dùng tia từ vua theo hướng ngược. **Ưu tiên A** (dùng cho cả mate1/mate3 lẫn check gen).

### 2.4 Bonanza: search (B:search.c)

- **Vào QS khi depth < 1 ply và không bị chiếu** (28-31). Khi bị chiếu thì main search tiếp tục kể cả depth ≤ 0, nhờ check-ext.
- **LMR theo tỉ lệ history good/tried** (369-399): `good=hist_good+1`, `triedx8=(hist_tried+2)·8`. Với PV, ngưỡng (62,46,34,19) cho reduction (2, 1.5, 1, 0.5) ply. Với null-window, ngưỡng (62,46,30,12). Không giảm nước bắt quân, nước phong cấp (trừ bạc), hash move, killer, khi bị chiếu, khi `mate_threat`.
- **History good/tried** (1283-1411): `hist_tried[key] += depth` cho mọi nước yên lặng đã thử, `hist_good += depth` cho nước cắt. Chia đôi khi ≥ 0x1000. Chia 256 sau mỗi lần tìm (B:iterate.c:559-564). Key là perfect hash của nước đi (B:phash.c). Thứ tự quiet: chọn lần lượt 2 nước có `good·8192/tried` lớn nhất, phần còn lại theo thứ tự sinh (B:next.c:157-244). Áp dụng CLP: tỉ lệ thành công ổn định hơn history cộng dồn khi độ phân nhánh lớn. **Ưu tiên B.**
- **Killer có "giá trị"** (B:next.c:46-85, B:search.c:1283-1372): killer được chèn vào giữa danh sách bắt quân theo một giá trị học được, so với `value_cap1` (SEE tốt nhất). Killer không còn cố định "sau captures". **Ưu tiên C.**
- **Futility hai lớp** (401-447):
  - (a) *trước khi đi*: `eval_max_score(move, stand_pat, diff)`, trong đó `diff = estimate_score_diff` là thay đổi KPP xấp xỉ chỉ qua cặp (vua, quân). So với `α - EFUTIL_MG1/2` (= MT_CAP_DRAGON·2/8 ≈ 477) khi `new_depth < 3 ply`.
  - (b) *sau khi đi*: `-stand_pat[ply+1] ≤ α - margin` theo 3 mức độ sâu.
- **Futility margin học online** (B:evaldiff.c:4-67, B:iterate.c:750-768): sau mỗi nước làm tăng α ở lá, `check_futile_score_quies` ghi nhận sai số lớn nhất `new_val - old_val - estimate_diff` theo 6 nhóm (misc, cap, drop, misc_king, cap_king, mt). Đầu mỗi lần tìm: `fmg = max(FMG_MIN, fmg - FMG_MG/2)` (giảm dần). `eval_max_score = min(material + fmg_mt + FMG_MG_MT, stand_pat + diff + fmg_nhóm + FMG_MG)`. **Đây chính là "futility margin học được".** Áp dụng CLP: tách nhóm *thả* (fmg_drop), *đi vua*, *bắt quân*, *khác*. Kijin có HCE với các thành phần có thể tính diff nhanh, nên áp dụng được ngay (chỉ cần theo dõi max sai số). **Ưu tiên B.**
- **NullDepth** (shogi.h:228-230): `d < 6.5 ply` thì `d-3`, `d ≤ 7.5` thì `3.5`, ngược lại `d-4`. Không làm NMP ở nút PV (`beta == alpha_old+1`) hoặc khi bị chiếu. NMP con tắt null (`node_do_mate|node_do_recap|node_do_futile`). Nếu null fail-high với `null_depth < 1 ply` thì lưu TT lower.
- **IID ở PV** (275-299): khi không có hash move, `d≥3`, ở nút PV gốc, tìm ở `d-2`.
- **Mate-distance bound sớm** (126-144).
- **TT "futility cut"** (B:hash.c:361-372): nếu entry là lower/exact, không bị chiếu ở 2 ply, và `β + EFUTIL_MG ≤ ttValue` ở `d < 2 hoặc 3 ply` thì cắt ngay với β **kể cả khi depth TT không đủ**. **Ưu tiên B.**
- **TT tắt null move** khi entry upper/exact có `value < β` và `depth_hash ≥ null_depth` (B:hash.c:378-383). **Ưu tiên B.**
- **TT tắt mate3** khi giá trị TT không phải mate (B:hash.c:376). Tương đương cờ `skip_mate3` của Gikou. **Ưu tiên A** (đi kèm mate3).

### 2.5 Lặp, thế trội/kém, "棄却" (rejection)

- **Thế trội/kém (優越局面) (Gikou G:node.cc:49-92; Bonanza B:search.c:1240-1267):** cùng bàn cờ (board key) với một thế trước đó ở 4, 6, ... ply trước. Nếu tay bên đi **trội** (≥ mọi loại) thì `kScoreSuperior` (Gikou 30500). Nếu **kém** thì `-kScoreSuperior`. Chỉ xét trong 32 ply (`kMaxDetectionPly`, `REP_MAX_PLY`). Lý do: đi vòng về cùng thế mà mất quân trong tay là tệ hơn hẳn.
  - **CLP (lặp lần 3 thì thua, không hòa):** có hai việc. (a) Phát hiện chính xác bên nào gây lần lặp thứ 3 rồi trả `mated` hoặc `mate` thay vì 0. (b) Thêm phép so trội/kém vì nó tổng quát và rẻ: cùng board key, tay ta ⊇ tay cũ thì coi như thắng thế lớn. Với CLP có "reserve prelude" thì phải đưa reserve vào phép so trội. **Ưu tiên A** (lặp lần 3 đúng luật), **B** (trội/kém).
- **TT superior/inferior hit (B:hash.c:385-447, 827-860):** khi khóa bàn cờ khớp nhưng tay khác nhau. Nếu tay hiện tại trội hơn thì entry lower bound của entry cũ vẫn là lower bound cho thế hiện tại, có thể cắt. Nếu tay kém hơn thì entry upper bound vẫn dùng được. Điều kiện là zobrist **tách phần tay** (Bonanza lưu `hand_hash` 21 bit riêng). Đổi bên đi thì lật dấu (với điều kiện có null move). Áp dụng CLP: khóa TT = khóa bàn cờ, cộng thêm hand-signature lưu trong entry. Đây là kỹ thuật tốt cho trò chơi có thả quân, nhưng cần thiết kế lại TT. **Ưu tiên C.**
- **Rejections (棄却, B:hash.c:893-1107, B:search.c:113-123, 190):** ở các nút `d ≥ 5 ply`, ghi khóa của **mọi thế con** vào bảng `hash_rejections[sibling]`. Ở ply sâu hơn, nếu thế hiện tại trùng (bàn cờ) với một thế con của tổ tiên cách ≥ 2 ply và tay **không trội hơn**, thì đường hiện tại là đường vòng mất tempo, trả `score_inferior`. Áp dụng CLP: hữu ích khi có nhiều nước hoán vị (nhiều thả quân), nhưng chi phí sinh nước lớn (B=1000+). **Ưu tiên C.**
- **Chiếu liên hoàn:** Bonanza tính `ncheck·2-2 ≥ n-i` cho bên chiếu (thua) và `nchecked·2 ≥ n-i` cho bên bị chiếu (B:search.c:1259-1261). Gikou dùng `continuous_checks` (G:node.cc:67-75, 150-155). CLP không có luật chiếu liên hoàn riêng (lặp lần 3 thua), nhưng biến đếm chiếu liên tiếp vẫn có ích cho giới hạn extension. **Ưu tiên C.**

### 2.6 Qsearch

**Gikou (G:search.cc:1036-1261):**
- TT probe ở `hash_depth = 0`. Bị chiếu thì sinh mọi nước né.
- Không bị chiếu: mate1 → stand-pat (thay bằng TT score nếu bound phù hợp) → `futility_base = best + 128`.
- Futility: `futility_base + exchange_value(captured) + promotion < β` thì bỏ. `futility_base < β && !Swap::IsWinning` thì bỏ.
- Bỏ SEE<0 (trừ hash move). Khi bị chiếu, nếu đã có `best > mated` thì bỏ các nước né **không bắt quân** có SEE<0 (`evasion_prunable`).
- Ở độ sâu QS `< -5 ply` chỉ còn ăn lại (`kRecaptures`). Trong khoảng 0..-5 là captures + phong cấp (không có chiếu yên lặng).
- Cuối nút: mate3. Bị chiếu mà hết nước thì mated.

**Bonanza (B:quiesrch.c):**
- Stand-pat trước, mate1 sau.
- Chỉ sinh captures. Mỗi nước phải qua `eval_max_score > α` và `swap(move, -1, MT_CAP_SILVER) > -1`. Sắp theo `swap + diff`.
- Ở `qui_ply ≥ 7`: chỉ còn bắt quân không phải tốt (hoặc tốt có phong cấp).
- Cuối nút: mate3 khi `qui_ply < 7`.
- Gikou `Swap::IsLosing` có lối tắt rẻ (G:swap.cc:273-282): nếu `value(bị ăn) ≥ value(quân đi)` và đối thủ không phong cấp được ở ô đó thì không thua, khỏi tính SEE.

**Áp dụng CLP:** Kijin "qsearch chỉ bắt quân" là đúng hướng, giống cả hai. Cái Kijin thiếu là **mate1 ở đầu và mate3 ở cuối QS**. Thêm giới hạn độ sâu QS sau ~6–7 ply (chỉ ăn lại hoặc bắt quân lớn). **Ưu tiên A.**

### 2.7 Root, PV, iterative deepening

- Bonanza sắp các nước root (trừ nước đầu) **theo số node đã dùng** sau mỗi iteration (B:iterate.c:520-541). Lượt đầu sắp theo điểm qsearch (B:root.c:118-134). **Ưu tiên B.**
- Bonanza dùng độ sâu lẻ nửa ply `iteration_depth·PLY_INC + PLY_INC/2` (B:iterate.c:382) để thêm độ "mịn" cho các extension phân số.
- Cả hai **ghi lại PV vào TT sau mỗi iteration** (G:search.cc:362-365 `InsertMoves`; B:iterate.c:340-369 `hash_store_pv`) để PV không bị ghi đè mất. **Ưu tiên A** (rẻ).
- Gikou Lazy-SMP-like: thread phụ bỏ iteration theo mẫu "half density" (G:search.cc:56-77, 325-331), để các luồng tìm ở độ sâu khác nhau. Kijin đã có Lazy SMP, nên kiểm tra xem đã có depth skipping chưa. **Ưu tiên B.**
- TT Gikou: bucket 16 byte/entry, key 32 bit, thay thế theo `(age hiện tại || exact) - ... - (depth nhỏ)` (G:hash_table.cc:76-80). Bonanza: một slot `prefer` (theo độ sâu) và hai slot `always`, tăng age khi bảng đầy hơn 9% entry của age hiện tại (B:iterate.c:667).
- **Eval hash** (Bonanza, B:evaluate.c:141-186): bảng 4M phần tử 64 bit chứa `key ^ (hand << 16)` ở 48 bit cao và `score + 32768` ở 16 bit thấp. Ghi và đọc lock-free bằng một lần ghi 64 bit. Áp dụng: hữu ích nếu HCE của Kijin đắt (có đếm khống chế, an toàn vua). **Ưu tiên B.**
- Gikou **lazy eval có diff** (G:node.cc:94-110): eval chỉ được cập nhật khi gọi, dùng diff từ nút cha. Null move tái dùng eval của cha (188-191).

### 2.8 Quản lý thời gian

**Gikou (G:time_control.cc, G:time_manager.cc):**
- `base = remaining/35 + inc_or_byoyomi`. Ở 20 ply đầu nhân với `(ply+1)/20`.
- `max = min(5·base, remaining) - margin`, `min = max(base/3, MinThinkingTime)`.
- `target = base × max(1, total_nodes/nodes_under_best_move)`. Đây là "search insufficiency": nước tốt nhất chiếm ít node thì nghĩ lâu hơn.
- Ponder thì +25%.
- Một nước hợp lệ thì dừng sau 2 iteration.
- **Panic mode** khi fail-low ở root: không dừng theo `target`.
- Dự đoán iteration kế tiếp bằng EBF (trung bình nhân của 4 iteration gần nhất). **Lưu ý:** `EnoughTimeIsAvailableForNextIteration()` trả về `estimated_time > target_time` (G:time_manager.cc:144), trái với comment 143 ("không kịp thì dừng"). Có vẻ là bug đảo điều kiện. Kijin đừng chép nguyên.

**Bonanza (B:time.c:11-118, B:search.c:897-999):**
- `u0 = left/37`. Nếu `u0 == 2` thì đổi thành 3 khi có byoyomi, hoặc 1 khi không có (lý do: "2.8s gần như 1.8s").
- `u0 ≥ 1.5×byoyomi`, max = 5×u0.
- Dừng sớm khi "stable" (không fail-low, hoặc fail-high mà không tụt quá MT_CAP_DRAGON/8) và đã dùng ≥ 3/5 max.
- **Easy move** (B:root.c:160-200): nếu nước root tốt nhất hơn nước thứ hai `> MT_CAP_DRAGON·3/8` (khoảng 716) theo qsearch thì dừng ở 1/5 `tlimit`, với điều kiện điểm ổn định trong `[easy_min, easy_max]`.
- Nút tiếp theo kiểm tra thời gian được tính theo NPS (`node_per_second/4` hoặc `/32` khi sắp hết giờ).

**Áp dụng cho trận 150 ms / 6s+0.4s / 1s:**
- Panic mode khi fail-low: **ưu tiên A**.
- Search insufficiency: **ưu tiên B**.
- Easy move bằng chênh qsearch ở root: **ưu tiên B**.
- Giảm thời gian ở khai cuộc: **ưu tiên C**.

---

## 3. Lượng giá (Evaluation)

### 3.1 ExtendedBoard: đếm khống chế tăng dần (G:extended_board.h)

- Mỗi ô lưu `Control{uint8 number; uint8 direction}`: số quân khống chế ô và tập hướng của **quân trượt** đang chiếu tia qua ô (630-641).
- Thêm/bớt quân bước dùng mẫu 15 ô (5×3) bằng 3 thanh ghi XMM (577-602). Quân trượt dùng vòng lặp theo hướng (607-625). Đặt quân thì cắt các tia dài đi qua ô (`CutLongControls`), bỏ quân thì nối lại (`ExtendLongControls`).
- `GetEightNeighborhoodControls`: một phép shuffle cho 8 ô quanh vua (393-414).
- Dùng cho mate1 (attack1/attack2/defense), king safety, `PsqControlIndex` (eval), SEE toàn cục, và feature nước đi.
- **Áp dụng CLP:** quân nhảy kiểu mã có bước ±2 hàng, vẫn nằm trong mẫu 5×3 nếu cột ±1. Riêng (2,±2) là ±2 cột nên cần mẫu **5×5**. Chồng quân: chỉ quân trên cùng khống chế. Khi quân trên rời đi thì phải `RemoveControls(top)` rồi `AddControls(quân lộ ra)`. Quân có hướng: mẫu tấn công lấy theo (loại, hướng, màu). Đây là **hạ tầng nền** cho mate1, an toàn vua và phát hiện đe dọa. **Ưu tiên A** (có thể cài vô hướng, không SIMD, trước).

### 3.2 Hàm lượng giá Gikou (G:evaluation.h, G:evaluation.cc)

Các thành phần:
1. **Material** (bảng học được, khởi tạo từ Bonanza ×100/88; G:learning.cc:128-147).
2. **KP** `king_piece[sq_king][PsqIndex]` (đối xứng hai bên bằng xoay 180°). **PP** `two_pieces[PsqIndex][PsqIndex]` không có vua (tức là KKP và KPP của Bonanza được rút gọn thành KP+PP).
3. **Controls (利き)** `controls[vua nào][sq_king][PsqControlIndex]`, với index = (ô, quân trên ô, số khống chế đen 0..3, số khống chế trắng 0..3) (G:psq.h:299-362). Tức là mỗi ô được chấm theo vị trí vua, quân đứng ở ô và mức tranh chấp. Ý tưởng lấy từ 習甦 (G:evaluation.cc:199-251). Diff chỉ cập nhật các ô có index thay đổi (`ComputeDifference`, bitset 128).
4. **King safety** (270-345): với mỗi vua và mỗi hướng trong 8 hướng, tra `king_safety[HandSet đối thủ][dir][piece][min(attack,3)][min(defense-1,3)]`.
   - `HandSet` là bitset "đối thủ có loại quân X trong tay" (7 bit). Bit 0 được dùng lậu để đánh dấu **穴熊 (vua ở góc 9九/1九)** (282-283).
   - Vua ở nửa phải thì lật trái phải, nên bảng học theo "mép hay trung tâm" thay vì "trái hay phải" (330-339).
5. **Sliders** (354-432): với mỗi xe/tượng/hương, lấy các ô ở đầu tia (ô bị chặn, hoặc ô mép):
   - `rook_control[vua nào][sq_king][from][to]`;
   - `rook_threat[sq vua địch][to][quân bị nhắm]`;
   - tương tự cho tượng và hương.
6. **Tempo.**
7. **Pha (進行度) và nội suy** (30-86): `PackedScore` có 4 thành phần int32.
   - KP: [khai cuộc, trung cuộc, tàn cuộc, trọng số progress].
   - Thành phần khác: [khai cuộc, tempo khai cuộc, tàn cuộc, tempo tàn cuộc].
   - `progress = sigmoid(Σ trọng số progress của KP)` được tính **cùng lúc** với eval.
   - KP nội suy 3 điểm theo từng đoạn tuyến tính. Thành phần khác nội suy 2 điểm. Phần tempo cộng hoặc trừ `/10` tùy bên đi. Toàn bộ dùng fixed-point `kFvScale = 2^16`.

**Áp dụng CLP cho HCE của Kijin (theo thứ tự lợi ích):**
- (A) **King safety 8 ô quanh vua** với chiều [có/không có từng loại quân trong tay đối thủ][hướng][quân trên ô (kể cả quân trên cùng của chồng)][attack 0..3][defense 0..3]. Lúc đầu có thể chưa học: điền tay theo công thức `w_dir × f(attack - defense) × g(số loại trong tay đối thủ)`, với ô phía trước vua nặng hơn (comment 256-260: "quân shogi phần lớn đi về phía trước, nên khống chế phía trên vua nguy hiểm hơn"). Với CLP, quân có hướng xoay được nên "phía trước" kém quan trọng hơn. Hãy để trọng số hướng cho việc học quyết định.
- (A) **Ô thả nguy hiểm** (effective drop checks, mục 1.6) làm term riêng.
- (B) **Controls index** (ô, quân, attack 0..3, defense 0..3) với vị trí vua. Lớn (81×81×quân×16), cần học bằng self-play hoặc Texel.
- (B) **Phase / progress học được** (G:progress.cc:40-49, 100-275): `sigmoid(Σ w[sq_king][psq])` hồi quy theo nhãn `ply/len(game)`. Kijin có thể dùng phase thủ công (tổng giá trị quân trong tay cộng quân gần vua) để nội suy eval và margin.
- (B) **Sliders threat**: xe/tượng/hương có hướng nhắm vào quân nào ở đầu tia, có tính vị trí vua địch.
- (C) KP/PP đầy đủ: thay bằng NNUE sau này.

### 3.3 Hàm lượng giá Bonanza (B:evaluate.c)

- `score = MATERIAL + (Σ KKP + Σ KPP)/FV_SCALE(32)`.
- KPP là **tam giác** `pc_on_sq[k][i(i+1)/2 + j]` với j ≤ i (B:shogi.h:240-241). Tính hai lần, từ góc vua đen và từ góc vua trắng (xoay 180°), rồi trừ nhau (100-113).
- **Quân trong tay là một feature theo số lượng**: `f_hand_pawn + count` (204-232). KKP cũng có mục cho quân trong tay theo số lượng (234-248). Gikou thì mỗi quân trong tay là một phần tử riêng theo thứ tự (quân thứ 1, thứ 2, ...).
- Đối xứng trái phải (`fv_sym`, B:learn2.c:167) ép tham số đối xứng để giảm số chiều.
- Giá trị quân (param.h): P 87, L 235, N 254, S 371, G 447, B 571, R 647, +P 530, +L 482, +N 500, +S 489, H 832, D 955. Giá trị trao đổi ghi trong comment là ≈ 2× (ví dụ 174, 470, ...).
- **Áp dụng CLP:** "feature quân trong tay theo số lượng, có kèm vị trí hai vua" (KK-hand) rất quan trọng trong trò chơi thả quân. Số quân trong tay ảnh hưởng đến an toàn vua phi tuyến. Nếu Kijin đi theo NNUE thì đây là input feature tự nhiên. Trong HCE: thêm bảng `hand_value[pt][count]` (giá trị biên giảm dần) nhân với hệ số "vua địch yếu". **Ưu tiên B.**

---

## 4. Học (Learning)

### 4.1 Bonanza method (B:learn1.c, B:learn2.c)

- Với mỗi thế trong kỳ phổ chuyên gia, mọi nước hợp lệ được tìm ở `SEARCH_DEPTH = 2` (+½) ply (B:learn1.c:16, 457).
  - Nước của kỳ phổ tìm với cửa sổ đầy. Các nước khác tìm trong `[record_value - 256, record_value + 256]` (`FV_WINDOW = 256`, B:learn1.c:488-500). Nếu nước kỳ phổ fail thì bỏ thế.
  - PV của từng nước được lưu lại (550-556).
- Hàm mục tiêu: `J = Σ_moves≠record T(v(m) - v(record))`, với `T(x) = sigmoid(x/(256/7))` cắt trong ±256 (947-977).
- Gradient: với mỗi nước sai, `dT` được cộng vào tham số theo **lá của PV** của nước đó (âm), và tổng `Σ dT` được cộng vào lá PV của nước kỳ phổ (dương) (853-944).
- Cập nhật (B:learn2.c:819-836): trừ L1 penalty `FV_PENALTY = 0.2/32`, sau đó **chỉ dùng dấu của gradient**, bước nguyên ngẫu nhiên 0..2 (`brand()+brand()`). Material được cập nhật theo **hạng** (-2..+2) (254-319). Đối xứng trái phải sau mỗi bước.
- Lặp: parse1 (search, lưu PV), rồi parse2 (nhiều bước gradient trên PV cố định).

**Áp dụng CLP:** không có kỳ phổ chuyên gia, nhưng có thể dùng **nước của engine mạnh** (Ryuugin hoặc Homei self-play ở độ sâu cao) làm teacher. Mục tiêu "nước teacher phải có điểm cao hơn các nước khác qua search nông" phù hợp để **chỉnh HCE của Kijin**, nhất là các term an toàn vua. Chi phí: B = 1000–2000 nước mỗi thế × search 2 ply là rất đắt. Có thể lấy mẫu 64 nước. **Ưu tiên C.**

### 4.2 Gikou: hàm mất mát 3 thành phần + RootStrap (G:learning.cc)

1. **Disagreement có margin** (perceptron có margin, theo 激指) (190-244, 543-554): `margin = 10 + 256·progress`. Mỗi nước có `score + margin ≥ score_teacher` bị đẩy xuống. Search ở độ sâu ngẫu nhiên 1..2 ply (theo Apery) (486-490). Nếu thấy mate thì bỏ thế (510-519).
2. **Log-likelihood thắng thua** (theo 習甦) (249-281): `sigmoid(eval/600)` so với kết quả ván. Hệ số `100 × clamp(progress, 0.25, 0.75)`, tức tàn cuộc được trọng số lớn hơn.
3. **Oscillation** (286-339): giảm chênh lệch giữa search nông và search sâu (PV ≥ 2), để eval không bị nhảy giữa các độ sâu.
4. **RootStrap** (344-382): hồi quy qsearch(position) về điểm search sâu đã lưu, với `c = 2000`. Logistic regression trên kết quả self-play (`c = 25`, 391-413).

- Tối ưu: RMSprop (step 5 điểm, decay 0.9975) + averaged SGD (0.9995) + L1 có FOBOS (G:learning.cc:66-75, 681-686).
- Thứ tự huấn luyện trong README: progress → eval → move probability → book → RootStrap + regression lặp lại.

**Áp dụng CLP:** RootStrap + logistic regression thực chất là tiền thân của cách học NNUE hiện đại (score của search sâu + WDL). Với HCE của Kijin, dùng **Texel-style**: hồi quy qsearch về `λ·sigmoid(deep_score) + (1-λ)·result` với hệ số tàn cuộc lớn hơn. **Ưu tiên B** (khi chỉnh tham số HCE).

### 4.3 Hash learning chống lặp lại thất bại (B:hash.c:753-824)

Khi điểm ở root rơi mạnh so với 2 ply trước (`pre_value ≥ value + MT_CAP_DRAGON/8`, và chưa quá tệ), thế đó được lưu vào một file TT bền vững. Lần sau gặp thế đó thì nạp vào TT (`all_hash_learn_store`, khi `time_limit ≥ 150 ms`). **Ưu tiên C** (match 500 ván có thể lợi một chút nếu khai cuộc lặp lại).

---

## 5. Book và các phần khác

- Gikou book (G:book.cc): chọn ngẫu nhiên theo trọng số. Có các bộ lọc: ngưỡng điểm, NarrowBook (loại nước tần suất thấp hoặc tỉ lệ thắng thấp), TinyBook. Dựng theo từng chiến pháp (戦型). Ít liên quan với CLP. **C.**
- Bonanza: bỏ book nếu thế gây lặp (B:iterate.c:15-28). Sau khi đi theo book thì chia history cho 256. **C.**
- Gikou "合議" (consultation, cluster): nhiều engine bỏ phiếu, `target /= agreement_rate`. **C.**

---

## 6. Những chi tiết nhỏ đáng giá

1. Gikou: QS chỉ sinh captures, việc phát hiện mate giao cho mate1 ở đầu và mate3 ở cuối (G:movepick.h:37-39).
2. Gikou: khi mate3 tìm thấy mate thì lưu TT exact với depth hiện tại và `skip_mate3 = true`. Cờ được giữ khi ghi đè (G:hash_table.cc:65-68).
3. Gikou: NMP không bao giờ trả điểm mate (G:search.cc:677-680).
4. Gikou: check extension = ½ ply nếu SEE<0, và không có extension khi nước đó đã thuộc move-count pruning (787-794).
5. Gikou: move-count pruning cần **cả** `gain<0` và `history<0` (829-833). Nước có lịch sử tốt không bị cắt mù.
6. Gikou: LMR giảm ít hơn 1 ply cho countermove (920-923). Re-search ở độ sâu trung gian khi reduction ≥ 4 ply (929-933).
7. Gikou: stand-pat thay bằng TT score nếu bound phù hợp (1112-1116). Main search cũng làm vậy cho `eval` (586-591).
8. Gikou: chỉ sắp quiet ở `depth ≥ 3`. Nông hơn thì giữ thứ tự sinh, sau khi tách quiet có history > 0 lên trước (G:movepick.cc:383-397).
9. Gikou: SEE với giá trị trao đổi 2× và giả định luôn phong cấp nếu được (G:swap.cc:228-232). Với CLP: thay đổi hướng không cần, nhưng phải tính "lộ quân dưới chồng" trong chuỗi ăn qua lại (x-ray khi quân trên cùng rời ô thì quân dưới chồng hiện ra). Đây là chỗ SEE của CLP khác shogi.
10. Gikou: Global SEE (G:swap.cc:284-353) là mô phỏng "ăn quân giá trị cao nhất bằng quân rẻ nhất" trên **toàn bàn**, dùng làm feature. Kijin có thể dùng nó để phát hiện "nước để lại quân không được bảo vệ".
11. Bonanza: thả sát vua phải có hỗ trợ mới thử mate1 (B:mate1ply.c:37). Thả không hỗ trợ thì vua ăn được nên không cần thử, đây là bộ lọc 1 dòng rất mạnh.
12. Bonanza: bỏ thả xa theo tia khi nước trả lời là chặn (MOVE_CHK_SET/CLEAR).
13. Bonanza: chặn có hỗ trợ ở xa vua sau một đòn thả chiếu được coi là "cứu được", để giới hạn chi phí mate3.
14. Bonanza: extension giảm dần khi `ply > 2·iteration_depth` (shogi.h:232-236).
15. Bonanza: chia history cho 256 sau mỗi lần tìm, để history tồn tại qua các nước nhưng mờ dần (B:iterate.c:559-564).
16. Bonanza: futility margin tự học online, có giảm dần đầu mỗi lần tìm (B:iterate.c:750-768).
17. Bonanza: bỏ nước root thua theo qsearch (B:root.c:136-149). Ở root cũng loại chiếu liên hoàn.
18. Bonanza: `u0 == 2` giây thì làm tròn (B:time.c:72, 101).
19. Bonanza: eval hash 64 bit, ghi và đọc lock-free (B:evaluate.c:147-186).
20. Gikou: thread phụ bỏ iteration theo mẫu half density.
21. Gikou: feature "lỗ hổng trong trận địa mình" và "ô thả chiếu hiệu quả của đối thủ" là ý tưởng tốt để chuyển thành **term HCE** cho CLP.
22. Gikou: đầu mỗi lần tìm thì xóa history, countermove, gain (G:search.cc:164-179). Bonanza thì chỉ chia 256. Nên thử cả hai.

---

## 7. Checklist ưu tiên cho Kijin

### Ưu tiên A: an toàn trước thả quân chiếu hết (làm ngay, theo thứ tự)

1. [ ] **Bảng tấn công ngược** `reverse_attack[pt][facing][color][ksq]` cho quân bước và quân nhảy. Hàm "ô thả chiếu" cho quân trượt hoặc hương có hướng bằng tia từ vua (mục 2.3). Dùng chung cho gen chiếu, mate1 và mate3.
2. [ ] **Đếm khống chế tăng dần** mỗi ô theo màu, chỉ tính quân trên cùng của chồng, khi rời chồng thì quân dưới lộ ra. Thêm `eight_neighborhood_controls(color, ksq)` (mục 3.1). Bản vô hướng trước.
3. [ ] **mate1ply** gồm cả thả Binh (CLP không cấm), thả lên đỉnh Đội mình, và **xoay tại chỗ cho chiếu**. Bản Bonanza đơn giản trước (thả sát vua có hỗ trợ, thả mã, đi quân chiếu sát; `can_escape` có gỡ vua khỏi occupancy; `can_capture` có kiểm tra ghim). Sau đó tối ưu theo bảng cover 8×8 của Gikou và quan hệ trội giữa quân trong tay (mục 1.1, 1.2). Unit test bằng các thế "thả quân chiếu hết" từ ván Kijin thua.
4. [ ] **mate1 ở đầu QS không bị chiếu (trước stand-pat)**, và **mate1 ở main search** trước NMP (mục 1.5).
5. [ ] **Lọc root bằng qsearch**: chấm mọi nước root bằng `-qsearch`, xóa nước dẫn tới bị mate nếu còn nước khác, và dùng điểm đó để sắp root ban đầu (mục 1.5).
6. [ ] **mate3 kiểu Gikou** (chỉ chiếu không chặn được: chiếu sát + mã; né không có chặn; né mà chiếu ngược thì coi như không mate). Cắt thả không hỗ trợ bằng "thả + vua ăn lại rồi mate1?". Gọi ở mọi nút non-root (không bị chiếu) và ở cuối QS. Thêm cờ `skip_mate3` trong TT (mục 1.3).
7. [ ] **Null-move mate threat**: nếu `null_score ≤ mated_in(ply+2)` thì tắt LMR, LMP và futility cho các nước con (mục 1.6). NMP không trả điểm mate.
8. [ ] **Không prune khi `best_score` vẫn là bị mate**. Check extension chỉ đầy đủ khi SEE ≥ 0. Giới hạn extension theo `ply > 2·iteration_depth` (mục 1.7).
9. [ ] **King safety HCE**: 8 ô quanh vua × (attack 0..3, defense 0..3) × quân trên ô × có hay không từng loại quân trong tay đối thủ. Thêm term **số ô thả chiếu hiệu quả của đối thủ** (mục 3.2, 1.6).
10. [ ] **MVV và SEE theo tổng chồng, với giá trị trao đổi = 2× giá trị.** SEE có lộ quân dưới chồng (mục 2.3, 6.9).
11. [ ] **Lặp lần 3 đúng luật CLP** (người gây lặp thua) trong search. Ghi PV vào lại TT sau mỗi iteration. Panic mode khi fail-low ở root (mục 2.5, 2.7, 2.8).

### Ưu tiên B: tinh chỉnh search và eval

12. [ ] mate3 mở rộng kiểu Bonanza: thả xa có cờ SET/CLEAR, chặn yếu kiểm tra 5 ply, giả định chặn có hỗ trợ ở xa là cứu được (mục 1.4).
13. [ ] Futility margin theo phase `(120 + 80·phase)·d`, và **futility margin học online** theo nhóm (thả, vua, bắt quân, khác) kiểu Bonanza `fmg_*` (mục 2.1, 2.4).
14. [ ] Bảng gains (trung bình thay đổi eval của từng nước yên lặng) cho futility và move-count pruning. Move-count pruning chỉ khi gain < 0 và history < 0 (mục 2.1).
15. [ ] Ăn lại +¼ đến ½ ply. Né duy nhất +½ ply (mục 1.7).
16. [ ] LMR: thử history theo tỉ lệ good/tried (Bonanza), countermove -1, re-search độ sâu trung gian (mục 2.4, 2.1).
17. [ ] TT: cắt "futility" bằng lower bound đủ lớn ở độ sâu < 3. Tắt NMP khi upper bound < β đủ sâu (mục 2.4).
18. [ ] Thế trội/kém theo tay (kể cả reserve prelude) (mục 2.5).
19. [ ] Sắp root theo số node. Easy move theo chênh qsearch ở root. Hệ số "search insufficiency" cho thời gian (mục 2.7, 2.8).
20. [ ] Eval hash lock-free 64 bit (mục 2.7).
21. [ ] Controls index HCE (ô, quân, attack, defense) theo vị trí vua. Feature quân trong tay theo số lượng. Term "lỗ hổng trong trận địa mình". Tinh chỉnh bằng Texel/RootStrap (mục 3.2, 3.3, 4.2).
22. [ ] Sinh nước thả: duyệt ô ở vòng ngoài, (loại, hướng) ở vòng trong, và bỏ các hướng có tập tấn công trùng nhau (mục 2.3).

### Ưu tiên C: thử nghiệm sau

23. [ ] Realization probability: `reduction = -log2(policy) - 1` ở độ sâu ≥ 8 (mục 2.2).
24. [ ] TT superior/inferior hit (tách khóa tay khỏi khóa bàn cờ) (mục 2.5).
25. [ ] Rejections (棄却) cho đường vòng (mục 2.5).
26. [ ] Bonanza method / disagreement có margin với teacher là engine mạnh (mục 4.1, 4.2).
27. [ ] Hash learning qua các ván (mục 4.3). Killer có giá trị chèn giữa captures (mục 2.4).

---

*Ghi chú: Gikou không có df-pn trong search. Nếu Kijin muốn mate search sâu hơn mate3 thì đó là ý tưởng từ engine khác (YaneuraOu hoặc Apery), không thuộc báo cáo này.*
