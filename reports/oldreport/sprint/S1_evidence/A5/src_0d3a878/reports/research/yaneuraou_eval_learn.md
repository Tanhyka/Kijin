# YaneuraOu: Đánh giá, Học, Sách khai cuộc, Tìm chiếu hết. Kỹ thuật thu hoạch được cho Kijin (CLP)

Nguồn đọc (chỉ đọc): `E:\all-code\Code1\Docs\all reference sources\Shogi engine\YaneuraOu-master\source\`.
Viết tắt đường dẫn: `src/` = thư mục `source` ở trên. Số dòng ghi theo bản đang có trên đĩa.

> **Lưu ý quan trọng về phạm vi.** Bản YaneuraOu trong thư mục tham khảo **không còn thư mục `learn/`**. Cả `gensfen` lẫn `learn` đã bị gỡ khỏi cây mã. Grep `gensfen|PackedSfenValue|EVAL_LEARN` không ra mã học nào, chỉ còn vài chú thích. Vì vậy:
> * Phần **học** (mục 6) dựa trên **mã thật của Apery** (`apery-master/src/usi.cpp`, là anh em cùng dòng: elmo được làm trên nền learner kiểu này), cộng với `python-dlshogi2/train.py`.
> * Các tham số của learner/gensfen YaneuraOu cũ (bản 4.x đến 7.x, nodchip) được đánh dấu **[mem]**. Chúng lấy từ trí nhớ về mã công khai, **không** kiểm chứng được trong cây này. Cần đối chiếu lại trước khi dựa vào.
> * Mọi thứ khác (eval, nnue, book, mate, cách search dùng eval/mate) đều đọc trực tiếp từ mã.

Bối cảnh Kijin dùng khi đánh giá mức hợp: 9x9; quân V, T, S, K, X, L, P, B. T/S/K/X/B có 4 hướng và xoay được. Quân **chồng** lên nhau (tối đa 38), quân trên đỉnh quyết định nước đi. Bắt quân là ăn **cả chồng** vào tay. Thả quân ở **mọi** ô trống hoặc ô của mình, với mọi hướng. Có giai đoạn mở đầu (prelude) thả L và P. Lần lặp thứ 3 thì **người tạo ra nó thua**, và không có hòa. Hết nước đi (stalemate) là thua. Hệ số nhánh 1000–2000. Dữ liệu hiện có: **669.988 thế cờ gen0** dạng `lppn|score|result`.

Thang ưu tiên: **A** = làm ngay, lợi lớn hoặc rẻ. **B** = nên làm sau khi có A. **C** = để sau hoặc chỉ dùng khi cần.

---

## 1. Hằng số đánh giá, kẹp giá trị (clamp), giá trị hòa

| Kỹ thuật | Ở đâu | Chi tiết |
|---|---|---|
| Thang giá trị | `src/types.h:492-526` | `VALUE_DRAW=0`, `VALUE_MATE=32000`, `VALUE_INFINITE=32001`, `MAX_PLY=246` (`config.h:337`). `VALUE_MATE_IN_MAX_PLY = 32000-246`. `VALUE_TB_WIN_IN_MAX_PLY = 32000-246`. `VALUE_SUPERIOR = VALUE_MAX_EVAL = TB_WIN_IN_MAX_PLY-1 = 31753`. `VALUE_NOT_EVALUATED = INT32_MAX`. |
| Kẹp đầu ra NNUE | `src/nnue/network.cpp:817-827` | `score = output[0]/FV_SCALE`, sau đó `clamp(score, -VALUE_MAX_EVAL, VALUE_MAX_EVAL)`. Chú thích giải thích lý do: nếu eval vượt `VALUE_MAX_EVAL` thì aspiration fail-high mãi, và khi sinh dữ liệu với depth cố định thì search **không trả về**. `FV_SCALE = 16` mặc định (`network.cpp:100`), có engine option; Suisho5 dùng 24. |
| Kẹp eval đã hiệu chỉnh | `yaneuraou-search.cpp:787-789` | `to_corrected_static_eval(v,cv) = clamp(v + cv/131072, TB_LOSS_IN_MAX_PLY+1, TB_WIN_IN_MAX_PLY-1)`. Eval tĩnh không bao giờ được rơi vào vùng điểm chiếu hết. |
| Giá trị hòa bất đối xứng | `yaneuraou-search.cpp:213-214, 1059-1067` | `DrawValueBlack/White = -2` (đơn vị: 1/100 tốt). `drawValueTable[DRAW][me]=+dv`, `[~me]=-dv`, để đối thủ nhìn hòa ngược dấu với mình, giữ cho search đối xứng. |
| Nhiễu cho thế hòa | `yaneuraou-search.cpp:828` | `value_draw(nodes) = VALUE_DRAW - 1 + (nodes & 2)`, tức ±1, để tránh "mù lặp 3 lần" (3-fold blindness). |

**Áp dụng cho CLP.** Kijin không có hòa, nên bỏ draw value. Cần **kẹp eval tĩnh** vào ±(MATE−MAX_PLY−1) **ngay trong `evaluate()`**: rẻ, và bắt buộc trước khi chạy gensfen với depth cố định. Lặp lần 3 là **thua thật cho người đi**. Nên trả về `mated_in(ply)`-kiểu (hoặc một hằng `VALUE_REP_LOSS` nằm ngoài khoảng eval) và **không** dùng nhiễu ±1. Ưu tiên **A** (rẻ, tránh lỗi treo khi sinh dữ liệu).

---

## 2. `eval/material/evaluate_material.cpp`: chuỗi HCE "Lv1 đến Lv9" (mỏ vàng cho HCE của Kijin)

Đây là loạt bài "評価関数を作ってみよう" có kèm Elo đo được cho từng bước. Mỗi cấp là một `MATERIAL_LEVEL`.

| Lv | Dòng | Nội dung | Elo tác giả đo |
|---|---|---|---|
| 1 | 25-36 | Chỉ vật chất. Bảng giá trị theo Apery WCSC26 (`evaluate.h:107-122`): P90, L315, N405, S495, G540, B855, R990, quân phong cấp (tokin…) 540, Horse 945, Dragon 1395, King 15000. Đã ~R2300 trên 3990X. | gốc |
| 2 | 38-65 | Mỗi quân **trên bàn** bị trừ `value*104/1024` (≈10%). Hệ quả: **quân trong tay đáng hơn quân trên bàn khoảng 11%**. | +R50 |
| 3 | 67-125 | Giá trị "kiểm soát" (利き) của từng ô, tỉ lệ nghịch với khoảng cách Chebyshev `d` đến **mỗi vua**: `our = 68*1024/(d+1)`, `their = 96*1024/(d+1)`. Optimizer đã fit được `our = {1024,496,297,272,184,166,146,116,117}` và `their = {1024,504,357,320,220,194,160,136,130}`, khớp với dạng `1/(d+1)`. | +R200 |
| 4 | 127-191 | Nhiều quân cùng kiểm soát một ô thì **giảm dần theo hàm mũ**: `multi[m] = 6365 - 0.8525^(m-1)*5341` (`multi[1]=1024`, tức 1.0). Optimizer cho `{0,1024,1800,2300,2900,3500,3900,4300,4650,5000,5300}`. Hệ số đổi thành `85/98`. | +R30 |
| 5 | 193-281 | Gộp hết vào **một bảng** `effect_table[Kb][Kw][sq][m1][m2]` (int16, 128MB), m1/m2 là số kiểm soát 0..10. | +R70 (do nhanh hơn) |
| 6 | 283-373 | **KKPEE9**: `KKPEE[Kb][Kw][sq][min(e_b,2)][min(e_w,2)][piece]` (306MB). Số kiểm soát cắt ở 2, nên có 3×3=9 trạng thái. Bản thân eval chỉ còn "7 dòng". | — |
| 7 | 375-505 | Quân có quân nhà bảo vệ: `+value*{0,33,43}/4096` theo số bảo vệ 0/1/2+. Quân bị đối phương tấn công: `-value*{0,113,122}/4096`. Bảng lưu ×`FV_SCALE=32`. | +R10 và +R15 |
| 8 | 507-682 | An toàn quanh vua: với 8 ô quanh vua, nếu **chỉ có kiểm soát của chính vua** (`effect_us<=1`): ô trống/quân địch thì −11, quân nhà thì **+20**. Nếu có thêm quân nhà kiểm soát: quân nhà +11. Thêm bảng vị trí vua 81 ô `king_pos_bonus` (875…70; hàng 5 thấp ≈220–375, góc nhà cao). | +R15, +R20, +R30 |
| 9 | 684-901 | Giá trị kiểm soát **theo hướng** nhìn từ vua (10 hướng, đối xứng gương trái/phải, `direction_of()` dòng 714-740). `our_rate = {1120,1872,112,760,744,880,1320,600,904,1024}`, `their_rate = {1056,1714,1688,1208,248,240,496,816,928,1024}` (/1024). Hướng 1 ("trên-trên-phải", tức kiểu nhảy của mã) cực mạnh. | +R50 ở thời gian dài |

Chi tiết nhỏ quan trọng:
* Số kiểm soát trong `board_effect` **tính cả vua** của bên đó. Vì vậy ở Lv8, `effect_us<=1` nghĩa là "không có ai bảo vệ ngoài vua". Lớp hạ tầng cập nhật số kiểm soát theo từng nước là `extra/long_effect.*`.
* Giá trị bảng được tính trong vòng lặp `pc` ở ngoài cùng, tính cả `NO_PIECE` (ô trống). Vua được loại khỏi phần "giá trị quân ×%" vì giá trị vua quá lớn sẽ làm phân kỳ.

**Áp dụng cho CLP (HCE).** Đây là **kế hoạch HCE trực tiếp** cho Kijin. Ưu tiên **A**:
1. Vật chất tách hai bảng **trên bàn** và **trong tay**. Trong tay nên đáng hơn trên bàn (shogi ≈ +11%; Kijin đang dùng ×1.12, khớp). Nên fit theo **từng quân thứ n trong tay** (xem mục 3, mã hóa "nhiệt kế").
2. Số kiểm soát mỗi ô, tách theo khoảng cách đến từng vua, `1/(d+1)`, với đường cong giảm dần `multi[m]` cắt ở 2 hoặc 3. Với CLP, "kiểm soát" là tập ô mà **quân đỉnh** của chồng đánh tới, **phụ thuộc hướng**. Quân K nhảy qua quân khác, X quét một tia.
3. Thưởng/phạt khi quân có/không được bảo vệ, tỉ lệ với **giá trị của cả chồng** (vì bị bắt là mất cả chồng). Đây là điểm CLP khác shogi: phần mất mát ×(tổng chồng).
4. Vòng 8 ô quanh vua theo đúng logic Lv8, cộng bảng vị trí vua 81 ô (fit được).
5. Trọng số theo hướng (Lv9). Ở CLP, hướng tấn công còn phụ thuộc **facing** của quân, nên nên tham số hóa theo (hướng so với vua × loại quân).
* Chi phí: bảng `KKPEE` đầy đủ (81·81·81·9·P) quá lớn với CLP vì số trạng thái quân lớn (P ≈ 46+). Nên giữ dạng **tách nhân tử**: tổng `T1[K][sq][e]` + `T2[sq][e][pc]`… rồi fit bằng Texel/elmo. Lợi ích kỳ vọng: +150–300 Elo so với HCE "vật chất + mobility" (ngoại suy từ thang Elo ở trên).

---

## 3. KPPT / KPP_KKPT: BonaPiece, mã hóa quân trong tay, thành phần lượt đi, cập nhật tăng dần

### 3.1 BonaPiece và mã hóa quân trong tay "nhiệt kế" (`src/evaluate.h:150-243`, `evaluate.cpp:124-145, 200-262`)
* Chỉ số quân trong tay: `f_hand_pawn=1`, `e_hand_pawn=20`, `f_hand_lance=39`, … `fe_hand_end=90`. Mỗi loại có một **khối** chỗ: tốt 19, hương/mã/ngân/kim 5, tượng/xe 3 (thừa 1 chỗ cho "0 quân").
* **Có k quân loại X trong tay thì bật k feature `base+0 … base+k-1`** (`collect_bona_pieces` dòng 242-254). Đây là mã hóa **nhiệt kế/tích lũy**: mỗi feature biểu diễn giá trị **biên** của quân thứ i. Ở dlshogi CNN cũng y hệt: có `MAX_PIECES_IN_HAND` mặt phẳng cho mỗi loại, tốt cắt ở 8, các loại khác 4, tượng/xe 2, và cũng tô đầy theo kiểu nhiệt kế (`eval/deep/nn_types.h:38-64`, `nn_types.cpp:203-220`).
* Quân trên bàn: `f_pawn = fe_hand_end + 81*k`… (quân thường và quân đã phong của kim được gộp: `kpp_board_index` dòng 74-87; tùy chọn `DISTINGUISH_GOLDS` tách ra). Hai vua nằm ở `f_king=fe_end`, `e_king=f_king+81`.
* `ExtBonaPiece{fb,fw}`: cùng một quân nhìn từ phía Đen và phía Trắng (ô bị đảo `Inv(sq)`, màu bị đổi).
* Danh sách luôn dài **38 + 2 vua**. Thiếu quân (chấp quân) thì đệm bằng `BONA_PIECE_ZERO` (`evaluate.cpp:255-256`).

**CLP:** đây là cách đúng để mã hóa **tay** cho cả HCE và NNUE: `hand[color][type][i]` với i = 0..cap−1 (cap kiểu dlshogi, ví dụ B 8, các loại khác 4, L/P 2 tùy số quân thật của CLP). Facing **không** áp dụng cho quân trong tay (thả được với hướng bất kỳ). Ưu tiên **A**.

### 3.2 Thành phần lượt đi kiểu NDF (`nnue/nnue_accumulator.h:317-342`, `eval/kppt/evaluate_kppt.h:19-26`)
* Mỗi tham số là cặp `[board, turn]`. Đen đi: `[0]+[1]`; Đen không đi: `[0]-[1]`. Tổng: `scoreBoard = ΣBKPP − ΣWKPP + ΣKK/KKP`, `scoreTurn = Σ[1]`, `eval = (stm==BLACK ? board : −board) + turn`.
* KPP_KKPT: KPP **không** có thành phần lượt; chỉ KK/KKP có (`kpp_kkpt.h:25`). Thí nghiệm của tác giả (`evaluate_kppt.cpp:156-193`) cho thấy phần lượt trong KPP "không có mấy ý nghĩa".
* Apery dùng tốc độ học phần lượt = **1/8** phần bàn (`apery usi.cpp: params = {30, 30/8}`).

**CLP:** thêm vào HCE một thành phần "**tempo theo đặc trưng**" (mỗi tham số có cặp `[w_board, w_turn]`) chỉ cho các đặc trưng thô (vật chất, an toàn vua). Ưu tiên **B**, lợi nhỏ, chi phí rất thấp.

### 3.3 Cập nhật tăng dần KPP (`evaluate_kppt.cpp:509-812`)
* Một nước đổi tối đa **2 quân** (quân đi, quân bị bắt chuyển vào tay). `DirtyPiece{pc, after, captured, from, to, handSlot}` (`evaluate.h:303-322`).
* `handSlot`: khi **thả** thì bằng `count_before − 1` (bỏ feature quân trên cùng của "nhiệt kế"). Khi **bắt** thì bằng `count_before` (thêm feature tiếp theo) (`position.cpp:1881-1882`).
* Vua đi: tính lại toàn bộ phía của vua đó, phía kia vẫn cập nhật tăng dần. Hai quân cùng đổi: trừ phần đếm trùng `kpp[k][new0][new1]`, cộng lại `kpp[k][old0][old1]` (dòng 784-798).
* Mẹo bộ nhớ: chỉnh **tạm** danh sách quân rồi tính `do_a_pc(old)` để khỏi phải giữ danh sách của node trước (dòng 655-663).
* `AccumulatorStack` riêng cho mỗi worker; `evaluated()` khi `p[0][0] != VALUE_NOT_EVALUATED`. Null move dùng lại accumulator (`nnue_accumulator.h:449`).
* Checksum tham số dùng để nhận diện file eval (`evaluate.cpp:308-356`).

**CLP:** một nước ở CLP có thể đổi **nhiều hơn 2** đơn vị đặc trưng: đi cả chồng, bắt cả chồng (k loại quân cùng vào tay), xoay (đổi facing), thả lên chồng của mình. Vì vậy `DirtyPiece` phải là **danh sách có độ dài thay đổi** (ví dụ tối đa 16 cặp remove/add), và **tính lại toàn bộ khi danh sách dài hơn ngưỡng** (xem quy tắc ≥40 ở mục 4.4). Ưu tiên **A** khi bắt đầu NNUE.

### 3.4 Đối xứng gương khi học (Apery `evaluate.hpp:258-300`, `sumMirror`)
Gradient của các cặp đối xứng trái-phải (và cặp đảo i,j) được **cộng dồn vào chỉ số nhỏ nhất** rồi mới update ("次元下げ", giảm chiều). **CLP:** nếu luật CLP đối xứng trái-phải thì gương ô **và đổi facing trái↔phải**. Ràng buộc chung tham số (weight tying) giúp HCE hội tụ nhanh hơn khoảng 2 lần trên dữ liệu ít (670k). Ưu tiên **A** cho HCE.

---

## 4. NNUE / SFNN của YaneuraOu

### 4.1 Họ đặc trưng (`nnue/architectures/README.md:269-358`, `nnue/features/*.cpp`)
Các hằng: `FE_END=1548`, `E_KING=1629`, `FE_END2=1710`.

| Tên | Số chiều | Chỉ số | Kích hoạt lại toàn bộ khi | Ghi chú |
|---|---|---|---|---|
| `halfkp` | 81·1548 | `ksq*FE_END + bp` | vua mình đi | NNUE chuẩn; quân trong tay nằm trong `bp<90` |
| `kp` | 81·2+1548 | K và P cộng riêng | — | nhẹ nhất |
| `ka2` | 81·2+1629 | K + A2 | — | A2 = mọi quân kể cả vua; vua địch được **gộp vào mặt phẳng vua mình** (`bp>=e_king ? bp-81`) |
| `halfka2` | 81·1629 | `ksq*E_KING + a2` | vua mình đi | nền của SFNN |
| `halfkahm2` | 5·9·1629 | gương nếu vua ở cột 6–9 (`sq>=SQ_61`), **không gương quân trong tay** (`half_ka_hm2.cpp:16-31`) | vua mình đi | bảng nhỏ đi ~1.8 lần |
| `halfkpe9` | 81·1548·**9** | `(ksq*FE+bp) + FE*81*(e1*3+e2)` | vua đi, hoặc số kiểm soát trên ô đó đổi | `e1,e2 = min(count,2)` của mình/địch; quân trong tay e=0 (`half_kpe9.cpp:15-54`) |
| `pe9` | 1548·9 | như trên, không K | — | |
| `halfkpvm` | 5·9·1548 | HalfKP có gương | | |
| `half_relative_kp` | quân × (dx,dy) tương đối so với vua | chỉ quân trên bàn | | `half_relative_kp.cpp:16-25` |

Chi tiết then chốt khi cài đặt:
* **Đệm cho đủ 40**: `HalfKA_hm2::append_active_indices` đẩy `indices.zero()` (= `kingOffset + 0`) cho các chỗ còn thiếu (`half_ka_hm2.cpp:61-62`). Nhờ vậy số feature bật luôn là hằng số, và bias của "quân vắng mặt" học được.
* Thay đổi khi **thả quân**: remove `hand(c,pt,handSlot)`, add `board(after,to)`. Khi **bắt**: thêm remove `board(captured,to)`, add `hand(c, raw(captured), handSlot)` (`half_ka_hm2.cpp:67-84`).
* `HalfKPE9` cập nhật tăng dần bằng cách so `board_effect_prev` với `board_effect` cho **mọi** quân không bị "dirty" (`half_kpe9.cpp:118-136`). Đắt, nhưng đây là cách đưa "kiểm soát" vào NNUE.

### 4.2 Kiến trúc
**NNUE thường** (`architectures/halfkp_256x2-32-32.h`): `FT(→256) ×2 phía (stm trước) → 512 → AffineSparse 32 → CReLU → 32 → CReLU → 1`.
* FT: weight và bias **int16**; đầu ra `clamp(sum, 0, 127)` thành u8 (`nnue_feature_transformer.h:601-607`).
* Lớp ẩn: weight int8, `WeightScaleBits = 6` (chia 64), CReLU `clamp(x>>6, 0, 127)`.
* Đầu ra `/FV_SCALE(16)`.

**SFNN** (`architectures/sfnn_network.h`, `README.md:88-134`):
* FT 1024–3072, rồi **nhân từng phần tử theo cặp** (EWM): với mỗi phía, nửa đầu `a = clamp(acc[j],0,254)`, nửa sau `b = clamp(acc[j+H/2],0,254)`, `out = (a<<7)*b >> 16`, rồi kẹp 0..255 (`nnue_feature_transformer.h:464-477`). Đầu ra có kích thước **FT** (không phải 2·FT). Weight FT được **×2 khi nạp** (`scale_weights`, dòng 673-684) và được nén LEB128 (`COMPRESSED_LEB128`, dòng 1461).
* `fc_0: FT → H1(+1)`. Nếu `H1 = 8n−1` thì có thêm 1 đầu ra **shortcut**, cộng thẳng vào kết quả.
* Hai kích hoạt song song `[SqrCReLU(x) = min(127, x²>>19) ; CReLU(x) = clamp(x>>6,0,127)]`, ghép lại thành 2·H1.
* `fc_1: 2·H1 → H2` → CReLU → `fc_2: H2 → 1`. Ví dụ điển hình: `SFNN_halfka2_1024_7_64_k3k3`.
* **Layer stack** (`network.cpp:481-778`): chỉ số = `hand_bucket*K + king_bucket`, rồi `*P + progress_bucket`.
  * Bucket vua: `k3k3` = (hàng vua mình/3)·3 + hàng vua địch/3; `k3k3z`, `k9k9`, `k9k9z`, `k13k13z`, `k21k21`, `k29k29` (vùng nhà chia nhỏ hơn).
  * Bucket tay (bên đi ở bit cao): `hand4` = có tượng hay không; `hand16`; `hand64`; `hand64z` = `score = P + 2(L+N) + 3(S+G) + 5(B+R)`, `bucket = min((score+3)/4, 7)`; `hand256`; `hand1024`.
  * Chú thích của tác giả: nhiều bucket thì "mật độ dữ liệu mỗi bucket giảm, dễ quá khớp".
* **Progress** (`network.cpp:102-262`, `tools/memo/progress-format.md`): hồi quy logistic trên đặc trưng **KP**. `weights_q16[81][1548]` (double, lưu riêng trong `progress.bin`, 1.003.104 byte), cho cả vua Đen (`sq_bk`) và vua Trắng (`Inv(sq_wk)`). `sum` là log-odds dạng Q16. Ngưỡng bucket `round(65536·ln(i/(N−i)))`; với progress8 là `±127527, ±71999, ±33477, 0`. Tổng progress cũng được cập nhật tăng dần, và **lấp ngược** cho node cha.

### 4.3 Accumulator stack, lazy eval, cập nhật ngược (`nnue_accumulator.h:115-187`, `nnue_feature_transformer.h:176-380`)
* Mỗi node có `AccumulatorState{accumulation[2][..], computed, DirtyPiece, previous}`, nằm ở **worker**, không nằm trong `StateInfo` (để copy khi `do_move` rẻ).
* `update_from_computed_ancestor`: lùi tối đa `USE_LAZY_EVALUATE` ply để tìm tổ tiên đã tính. Các feature remove/add **triệt tiêu nhau trong không gian FT** (dòng 238-254). Phía có vua đi thì refresh riêng phía đó.
* `backward_update_incremental`: khi con đã refresh, đi ngược để **lấp các cha chưa tính** (dòng 315-359). Rất có lợi khi eval chỉ được gọi ở một số node.

### 4.4 Bảng Finny (cache refresh theo ô vua) (`nnue_accumulator.h:31-110`, `nnue_feature_transformer.h:1180-1296`)
* Cache theo `[perspective][king_square]`, lưu accumulator **và** ảnh chụp bàn + tay + `pieceCount`.
* Khi refresh: so bàn hiện tại với ảnh chụp từng ô (dùng SIMD so 16 byte một lần). **Với tay**: `for n in [new,old) remove hand(c,pt,n)`, `for n in [old,new) add hand(c,pt,n)` (dòng 1210-1221). Chênh lệch `pieceCount` được bù bằng feature `zero`.
* `USE_FINNY_RESET`: nếu `removed+added >= 40` thì xây lại từ bias.
* Đo thật: ≈ **+19%** NPS (bản báo +94% trước đó đã bị **rút lại**, `tools/memo/README.md`).

### 4.5 Định dạng file và kiểm tra
* Header: `version (0x7AF32F16)`, `hash`, `len`, `arch string`, rồi FT, rồi từng layer stack (mỗi khối có hash 32 bit riêng) (`network.cpp:319-418`).
* Hash sai chỉ **cảnh báo**; byte thừa ở cuối file thì **lỗi**.
* `test nn test_accumulator` so cập nhật tăng dần, Finny và tính lại toàn bộ trên mọi phần tử, cả khi undo/redo (`README.md:796-797`).

### 4.6 Áp dụng NNUE cho CLP
* **Không gian đặc trưng.** "Trạng thái quân đỉnh" = (loại, facing, màu): V1 + L1 + P1 + (T,S,K,X,B)×4 = **23/màu, 46 tổng**. Bàn: 81×46 = 3726. Tay: `Σ cap[type]` mỗi màu, kiểu nhiệt kế. **Thân chồng** (các quân dưới đỉnh): với mỗi ô, `(type,color) × min(count, 2)` nhiệt kế, tức 2·8·2 = 32 feature mỗi ô, cộng thêm "độ cao chồng" `min(h,4)`. Khi đó số feature bật thay đổi theo thế cờ: đệm bằng feature `zero` như YaneuraOu, hoặc chấp nhận độ dài thay đổi.
* **Kiến trúc khởi đầu.** Chỉ có 670k thế cờ là **quá ít** cho HalfKA đầy đủ (81×~4000 ≈ 330k đặc trưng). Bắt đầu bằng **`ka2`-style (K + A)** hoặc **HalfKA theo vùng vua** (vua thường ở gần nhà: 9–16 vùng, kiểu `k13z`, có gương nếu luật cho phép), FT 256×2 → 32 → 32 → 1. Sau đó mới lên SFNN `512_7_32` với `k3k3` layer stack khi có ≥100M thế cờ.
* **Layer stack theo tay** rất hợp với CLP, vì thả quân ở mọi ô làm "tay" quyết định tính chất thế cờ. Bản `hand64z` (tổng điểm tay → 8 vùng) ít bucket và hợp với dữ liệu ít. Ưu tiên **B**.
* **Progress logistic** (KP → logit của `ply/game_len`): dùng ngay cho **pha (taper)** của HCE thay cho pha suy từ vật chất. Rẻ, học được từ 670k thế cờ. Ưu tiên **B**.
* **Đặc trưng kiểu PE9 ("kiểm soát" của quân 0/1/2+)** mạnh ở shogi nhưng đắt; để giai đoạn sau. Ưu tiên **C**.
* **Lượng tử hóa**: theo đúng sơ đồ YaneuraOu: FT int16 với scale 127, ẩn int8 với scale 64, `FV_SCALE ≈ 16`, kẹp đầu ra. Ưu tiên **A** khi làm NNUE.

---

## 5. Chuyển eval ↔ tỉ lệ thắng (thang sigmoid)

| Nơi | Công thức / hằng số |
|---|---|
| Apery learner | `σ(x) = 1/(1+exp(−x/600))`; chú thích: "600 hình như là hệ số Ponanza dùng". |
| dlshogi `cp_to_value` | `1/(1+exp(−cp/eval_coef))`; `Eval_Coef` mặc định **285** (`SearchOptions.h:62`). `value_to_cp` kẹp ±29900; tỉ lệ thắng 1.0/0.0 thì ±30000 (`nn_types.cpp:753-779`). |
| Policy book | eval→value dùng **300** một cách cố ý, để value lệch khỏi 0.5 nhiều hơn. Chú thích ghi "phần mềm ngày nay ≈ 550" (`policybook.cpp:89-107`). |

**Cách chọn thang:** hệ số phải khớp với **thang eval của chính engine**. Làm như sau: lấy (score, result) của dữ liệu, tìm K làm cực tiểu `BCE(σ(score/K), result)` (tìm 1 chiều kiểu golden-section). **Fit K trước, cố định K, rồi mới fit tham số eval.** Với CLP: làm ngay trên 670k gen0. Nếu K quá nhỏ (≲150) thì eval đang "quá tự tin". Ưu tiên **A**.

---

## 6. Học tham số (learn): elmo, Apery, dlshogi

### 6.1 Sinh dữ liệu (Apery `make_teacher`, `apery-master/src/usi.cpp:305-460`)
* Thế cờ gốc lấy từ ván kỳ phổ, sau đó **`randomMove`** (dòng 305-362):
  * 50%: vua đi ngẫu nhiên một bước, rồi 50% đối phương đáp một nước ngẫu nhiên.
  * 50%: cả hai bên mỗi bên một nước hợp lệ ngẫu nhiên.
  * Rồi đọc lại qua SFEN để xóa lịch sử.
* Search depth 4. Nếu `|score| > 4000` thì **bỏ** thế cờ gốc.
* Tự đấu depth 8, tối đa 400 nước. Thế cờ lặp lại lần 2 thì xử **hòa**. `|score| > 10000` thì xử thua. Không còn nước (tuyên bố thắng) thì thắng.
* **Điểm dạy (teacher eval) = eval tĩnh ở lá của PV**, không phải điểm search (dòng 446-457). Ghi `hcp + eval + bestMove16 + endPly + gameResult`; 1 triệu thế cờ khoảng 42MB.
* [mem] Tham số gensfen của YaneuraOu cũ: `depth 3..`, `loop N`, `eval_limit 3000` (vượt ngưỡng thì kết thúc ván), `random_move_minply 1`, `random_move_maxply 24`, `random_move_count 5`, `random_move_like_apery 0/1`, `random_multi_pv` và `random_multi_pv_diff`, `write_minply 16` (không ghi 16 ply đầu), `write_maxply 400`, có phát hiện hòa. Bản ghi `PackedSfenValue` 40 byte: `sfen[32] + s16 score + u16 move + u16 gamePly + s8 game_result + pad`.

### 6.2 Hàm mất mát elmo (Apery `use_teacher`, `usi.cpp:895-907`)
```
p  = σ(eval_leaf / 600)        // eval của học trò, ở lá qsearch-PV, nhìn từ bên đi ở gốc
q  = σ(teacher_eval / 600)     // điểm dạy
t  = 1 (thắng) / 0 (thua) / 0.5 (hòa)
dL/dp ∝ (1−λ)(p − t) + λ(p − q),   λ = 1/3   ("cùng tỉ lệ với elmo")
```
* Ở **cả** lúc tính `eval_leaf` lẫn lúc cộng gradient, thế cờ được đưa tới **lá của PV qsearch** (`qsearch<false>` rồi `extractPVFromTT`), tức là "**rescore bằng qsearch**". Gradient cộng vào đặc trưng **của lá**. Nếu bên đi ở lá khác bên đi ở gốc thì đổi dấu phần lượt (dòng 906).
* Tối ưu: "**gần như AdaGrad**": `ms += g²; w += 30·g/sqrt(ms+1e-6)`. Phần lượt dùng hệ số 30/8 (dòng 656-680). Mỗi lần update dùng **30 triệu** thế cờ (`NodesPerIteration`, dòng 715). Sau mỗi lần update phải **xóa cache eval** (`g_evalTable.clear()`).
* [mem] Learner YaneuraOu và nodchip NNUE: `lambda 0.33`, `lambda2`, `lambda_limit` (|eval| vượt ngưỡng thì dùng lambda2), `eta` (với lịch eta1/eta2/eta3 theo epoch), `batchsize 1M`, `newbob_decay 0.5` và `newbob_num_trials` (lỗi validation không giảm thì giảm LR), `eval_limit 32000` để lọc, `use_draw_in_training 0`, `mirror_percentage`, `shuffle` theo buffer lớn trước khi học, `skip_duplicated_positions`, `reduction_gameply` (ply nhỏ thì ít được lấy mẫu).

### 6.3 Mạng dlshogi (`python-dlshogi2/pydlshogi2/train.py`)
* SGD với momentum 0.9, `lr=0.01`, `weight_decay=1e-4`, batch 1024.
* Mất mát = `CE(policy) + BCEWithLogits(value, result)`.
* Đầu vào: vị trí quân (14 loại) + **kiểm soát theo loại quân** (14) + **số kiểm soát 1..3** (`MAX_ATTACK_NUM=3`) cho mỗi màu. Tay là mặt phẳng nhiệt kế. Có thêm 1 mặt phẳng "đang bị chiếu".

### 6.4 Áp dụng việc học cho CLP
* Mục tiêu **elmo** với λ≈0.33–0.5, thang K đã fit, **rescore ở lá qsearch** (nếu chưa làm được thì ít nhất lọc thế cờ "không yên tĩnh": đang bị chiếu, hoặc bestmove là bắt quân). Ưu tiên **A**.
* CLP **không có hòa**: `t ∈ {0,1}`. Ván chạm giới hạn ply thì **bỏ** hoặc xử theo dấu eval, **không** gán 0.5. Lặp lần 3 thì người tạo ra lặp **thua**, và đó là kết quả thật.
* Ngẫu nhiên ở khai cuộc: prelude (thả L/P) **đã** tạo đa dạng. Thêm `random_move_count≈5` trong `ply 1..24`, cộng **random MultiPV** với `diff ≤ 100cp` để không tạo thế cờ quá tệ. Bỏ ván nếu `|score|>3000` ngay sau đoạn ngẫu nhiên (theo Apery, ngưỡng 4000). Không ghi `ply < 16` (trừ khi cần dữ liệu prelude riêng).
* AdaGrad/Adam trên đặc trưng thưa. HCE chỉ vài nghìn tham số nên dùng Adam (lr 1e-3…1e-2) trên GPU là đủ. Ràng buộc gương; L2 nhỏ (Apery có `FVPenalty = 0.001/FVScale`).

### 6.5 PackedSfen: nén thế cờ (`src/extra/sfen_packer.cpp:81-257`)
* Mã Huffman: ô trống 1 bit; P `01`(+p,c); L/N/S 4 bit; G 5 bit; B/R 6 bit; mỗi quân thêm cờ phong và màu. Quân trong tay bỏ bit0 nên ít hơn 1 bit. Có "hộp quân" (piece box) cho chấp quân.
* Vì tổng số quân bảo toàn nên **cố định 256 bit**: lượt 1 + vua 7×2 + bàn + tay.
* **CLP:** do có chồng (tới 38) nên không nén cố định 256 bit được. Đề xuất bản ghi nhị phân cho Kijin: `[lượt 1B][81 ô: chiều cao 1B + chuỗi quân 1B/quân (type 3b, facing 2b, màu 1b)][tay 2×8 nibble][score i16][move u32][ply u16][result i8]`. Thế cờ điển hình ~70–110 byte, tối đa ≈ 81+40+…; nén zstd thì ~40 byte. **32 GB ≈ 300–400 triệu thế cờ.** Ưu tiên **A** (thay text `lppn` khi dữ liệu > 10M).

---

## 7. Sách khai cuộc (book)

### 7.1 Định dạng và tra cứu (`book/book.h`, `book.cpp:96-127, 209-216, 361-420`)
* Text `#YANEURAOU-DB2016 1.00`. Dòng `sfen … ply`, sau đó các dòng nước đi `move ponder value depth count` (từ `value` trở đi là tùy chọn).
* `.ybb` nhị phân: magic `YANE-BINBOOK-V1`, header 32B, mục index 44B (`PackedSfen 32 + offset u64 + ply u16 + count u16`), **sắp xếp theo PackedSfen rồi tìm nhị phân**. Mỗi nước 6B (`move16, value16, depth16`).
* `FlippedBook=true`: chỉ lưu một phía; tra thế cờ đã đảo màu rồi đảo nước đi (`book.cpp:923, 1226-1285`). `IgnoreBookPly`: khóa tra bỏ phần số ply. Có nhiều sách ưu tiên (`user_book1-000.db`, …), tra theo thứ tự (`book.cpp:1441-1468`).

### 7.2 Chọn nước từ sách (`book.cpp:1305-1837`)
* Option mặc định: `BookMoves 16` (v2: 200), `BookIgnoreRate 0`, `BookEvalDiff 30` (v2 tách Black/White, mặc định 0), `BookEvalBlackLimit 0`, **`BookEvalWhiteLimit −140`**, `BookDepthLimit 16` (v2: Black 0, **White 5**), `ConsiderBookMoveCount false`, `NarrowBook false` (bỏ nước có tần suất < 10%), `BookPvMoves 8`.
* Lọc: bỏ nước không hợp lệ. Nếu `depth` của nước **tốt nhất** < giới hạn thì **bỏ cả thế cờ** (không lọc từng nước, để không mất nước cùng điểm). Giữ các nước có `value ≥ max(best − diff, limit[stm])`.
* Chọn **đều ngẫu nhiên** trong tập còn lại, hoặc theo tần suất bằng thuật toán **chọn mẫu tỉ lệ 1 lượt (reservoir)**: `sum += c_i; if rand(sum) < c_i: chọn i`. Nếu mọi count = 0 thì coi tất cả là 1 (dòng 1792-1805).
* Không có ponder trong sách thì đi thử nước rồi lấy nước sách đầu tiên của thế cờ tiếp theo.

### 7.3 Peta-shock: minimax và giải ngược trên đồ thị sách (`book/makebook2025.cpp`, `book/peta_shock_solver.h`)
* Bước "hội tụ": với **mọi nước hợp lệ** từ mỗi thế cờ trong sách, nếu nước đó dẫn tới một thế cờ **đã có trong sách** thì thêm cạnh, kể cả khi sách gốc không ghi nước đó (đếm `converged_moves`). Chạy song song theo lô 65536 (`makebook2025.cpp:987-1092`). Các nước không dẫn vào sách là **lá** mang giá trị gốc.
* Giải: mỗi thế cờ đã chuẩn hóa có 2 trạng thái (ai đi). Với ngưỡng `level` giảm dần từ `Mate`, xác định các node mà người chơi p **bảo đảm được ≥ level**, lan truyền theo cạnh ngược (OR ở lượt mình, AND với đếm `left` ở lượt đối phương). Chu trình **chiếu liên tục** được xử lý trong các "lõi" thành phần liên thông mạnh (SCC) tính bằng Kosaraju không đệ quy. Chu trình thường = 0. Node không ai bảo đảm dương thì bằng 0 (`peta_shock_solver.h:220-263, 444-471`).
* Kiểm chứng (`certify`): nước đã chọn phải giữ đúng giá trị, và không được còn chu trình nào (do mình chiếu liên tục mà thua, hoặc một chu trình "dương" mà đối phương thoát về 0 được). Ưu tiên nước theo **độ sâu có dấu**: thắng thì chọn đường ra **ngắn nhất**, thua thì chọn đường **dài nhất** (`prefer_signed_depth`). Chu trình thì depth = **9999**.
* Khi ghi ra: các nước cùng giá trị nhưng không được chọn (không qua kiểm chứng) bị **trừ 1** điểm, để chắc nước đã kiểm chứng đứng đầu (`makebook2025.cpp:1215-1229`). `BOOK_VALUE_NONE = −32768` nghĩa là "có nước nhưng chưa biết giá trị".

### 7.4 Policy book (`book/policybook.*`, `dlshogi-engine/UctSearch.cpp:1066-1123`)
* Mỗi thế cờ lưu ≤3 nước kèm tần suất, cộng `value` tùy chọn. Đưa vào MCTS bằng cách trộn prior: `ratio = 0.7 + 0.1·clamp(log10(total),0,3)`, rồi `prior = (1−ratio)·NN + ratio·freq/total`. Thế cờ có `value` thì trả thẳng giá trị đó, không gọi NN (`UctSearch.cpp:592-595`).

### 7.5 Áp dụng sách cho CLP
* **Sách prelude** (A, rẻ): mỗi bên thả L và P lên hàng 2 của mình, tức 9·8 = 72 cách mỗi bên, khoảng 72×72 tổ hợp. Search sâu sẵn **mọi** tổ hợp, rồi lưu sách nhỏ dạng `.ybb`-like. Lợi: không mất thời gian và không mắc sai lầm ở prelude.
* Chọn nước: dùng ngưỡng `best − diff` cộng **giới hạn bất đối xứng theo màu** (học từ `BookEvalWhiteLimit=−140`), chọn ngẫu nhiên đều để đa dạng (khi tự đấu hoặc sinh dữ liệu). Khi đấu thì dùng `diff = 0–10`.
* Peta-shock cho CLP: vì "**lặp lần 3 thì người tạo ra thua**" và không có hòa, chu trình **không** có giá trị 0. Cách đơn giản: cạnh nào **đóng chu trình** (quay về thế cờ đã có trên đường đi từ gốc) thì xem là lá với giá trị **thua cho người đi**. Sau đó minimax trên đồ thị gần như DAG; đánh dấu node có giá trị phụ thuộc đường đi (`repeated`) để không tái dùng. Ưu tiên **C** (chỉ khi sách lớn).
* Thêm **mọi nước hợp lệ dẫn vào sách** (bước hội tụ) giúp sách nhỏ thành "dày". Ưu tiên **B** khi có sách.

---

## 8. Tìm chiếu hết (mate)

### 8.1 `mate_1ply` (`mate/mate1ply_without_effect.cpp:722-…`; bản có dùng bảng kiểm soát: `mate1ply_with_effect.cpp`)
* Chỉ xét **chiếu áp sát** (quân đứng cạnh vua) mà **có quân nhà bảo vệ ô đó**. Đây là lớp chiếu hết phổ biến nhất và rẻ nhất. Có chủ ý không đầy đủ ("判定に漏れがある", có bỏ sót).
* Thả quân theo thứ tự **xe ngắn (cạnh trên/dưới/trái/phải) → hương ngắn → tượng ngắn (chéo) → kim → ngân → mã**. Có **cắt tỉa trội**: đã có xe thì kim chỉ xét ô không phải cạnh dọc/ngang; có kim và tượng thì bỏ qua ngân hoàn toàn (dòng 816-870).
* Mỗi ứng viên: `can_king_escape(to, bb_attacks)` (xét cả quân ghim từ phía sau, coi như không có vua) và `can_piece_capture(to, pinned)`. Bảng dựng sẵn `CHECK_CAND_BB[ksq][type][color]` (ô xuất phát có thể chiếu bằng một nước đi) và `CHECK_AROUND_BB`.
* Nước đi thường: kiểm tra chiếu mở (`dcCandidates`), ghim mới sau khi quân rời ô (`pinned_pieces(from)`), nước có hợp lệ không (`discovered`).
* Không gọi khi đang bị chiếu.

**Dùng trong search** (`yaneuraou-search.cpp:3017-3068, 5010-5041`):
* Ở mọi node không phải gốc, `!ttHit`, `!excludedMove`, `!inCheck`: gọi `mate_1ply`. Nếu thấy thì trả `mate_in(ply+1)` và ghi TT với **depth = min(MAX_PLY−1, depth+6)**. Chú thích giải thích: không dùng MAX_PLY vì entry khó bị thay thế; cũng không dùng DEPTH_NONE vì mất khả năng cắt. Kết quả đo: depth+6 là tốt nhất.
* Trong **qsearch** cũng gọi, và có đo: +R37 (b1000), +R35 (b6000). SPSA 2025 xác nhận nên ghi TT với `DEPTH_QS`.

**CLP:** viết `mate_1ply` riêng cho CLP. Ứng viên là **thả** (mọi loại quân trong tay × **4 facing** × ô cạnh vua, kể cả thả lên **chồng của mình**) và **đi/xoay** tới ô cạnh vua. Cắt tỉa trội **theo facing**: một facing của T bao trùm tập hướng tấn công nào thì không cần thử quân/facing có tập con của nó. Phải xét quân K nhảy (không chặn được) và X quét tia. Nhớ rằng bắt quân là bắt cả chồng, nên "quân chiếu có bị bắt được không" chỉ cần kiểm tra quân đỉnh của chồng. CLP **không có luật cấm thả tốt chiếu hết**, nên đơn giản hơn shogi. Lợi kỳ vọng ở CLP lớn hơn shogi, vì thả ở mọi ô khiến chiếu hết bằng thả rất thường gặp: **+30–80 Elo**, chi phí 2–4 ngày. Ưu tiên **A**.

### 8.2 `weak_mate_3ply` (`mate/mate.cpp:28-119`)
* Chỉ thử các nước chiếu áp sát vào ô có quân nhà bảo vệ và vua địch không có người bảo vệ (`effect_them<=1`). Với mỗi nước tránh chiếu: nếu nó lại chiếu ngược thì coi là **không chiếu hết được**. Nếu không thì gọi đệ quy `mate_1ply`. Rẻ, có thể dùng ở node PV hoặc khi depth còn lớn. **CLP B.**

### 8.3 `MateSolver` N ply lẻ (`mate/mate_solver.cpp`, chuyển từ dlshogi)
* Nút OR: tất cả nước chiếu (`MovePicker<or=true>`). Nút AND: tất cả nước tránh chiếu.
* Ở lá 3 ply: thử từng nước tránh chiếu. Nếu nó **chiếu ngược** thì coi là "không chiếu hết" (vì không có `mate_1ply` dùng được khi đang bị chiếu). Nếu không thì gọi `mate_1ply`.
* Mỗi node gọi `mate_repetition(..., MAX_REPETITION_PLY=16)`. dlshogi dùng nó cho PV và gốc.

### 8.4 df-pn kiểu tìm kiếm ưu tiên tốt nhất (`mate/mate_dfpn.hpp`)
* **Không dùng bảng băm cho cây chính.** Cây nằm trong một bộ nhớ tuyến tính (`NodeManager`, không thu gom rác). Node 16B (bản 32 bit): `children index, pn, dn, lastMove 23b, repeated 1b, child_num 8b`. Lợi: **không bao giờ nhầm** kết quả do va chạm băm, và nhanh vì nước đi đã sinh được giữ lại.
* Điểm chiếu hết mã hóa trong ∞: `DNPN_MATE = MAX−2000`, chiếu hết sau N ply là `MAX − N`. Khi gộp lên cha, giá trị ∞ **giảm 1 mỗi ply**. Nút OR lấy `dn = max` của các ∞ (chọn đường chiếu hết **ngắn nhất**). Nút AND lấy `pn = max` của các ∞ (`SummarizeNode`, dòng 854-957).
* **Ngưỡng theo con tốt thứ hai** (kiểu MID, dòng 705-851): đi xuống con tốt nhất với `second_pn = min(pn của con thứ 2, ngưỡng của cha)` và `second_dn = ngưỡng − Σdn các con khác`, có xử lý tràn số không dấu. Dừng khi `pn > second_pn` hoặc `dn > second_dn`.
* Khởi tạo có thứ tự (`MoveOrdering`): `pn = −v + 30000`, `dn = v + 30000`. Trong đó `v` = vật chất sau nước đi (bắt quân +2×giá trị, phong cấp +chênh lệch), **trừ** (giá trị + giá trị gốc) nếu ô đến bị địch kiểm soát nhiều hơn ta, `−dist(ksq,to)` cho nút OR, **cộng thưởng theo hàng của vua bị chiếu** `{−600,−300,−200,0,…,50,100}` (vua ở hàng cuối dễ chiếu hết hơn) (`mate_move_picker.h:54-194`). Thử thưởng thêm theo số quân trong tay thì **tệ hơn**, đã bỏ.
* Cắt tỉa theo số node: dừng nếu số node còn lại < pn hiện tại (vì không thể chứng minh được nữa), giúp +3% nps (dòng 718-723).
* Ở nút OR: kiểm tra `mate_1ply` trước khi sinh nước. Nếu chiếu hết thì treo đúng 1 con (dòng 1163-1188).
* Bảng băm phụ **chỉ ghi kết quả đã chứng minh** và **không phụ thuộc lặp** (`!repeated`): `MateHashEntry` 16B có `board_key 48b`, `root_color`, `is_mate`, `ply 11b`, `move`, **`hand`**.
* Tra băm dùng **ưu thế quân trong tay** (dòng 1031-1086):
  * Đã chiếu hết, mà bên tấn công có tay **≥** tay đã lưu → vẫn chiếu hết.
  * Không chiếu hết được, mà bên tấn công có tay **≤** tay đã lưu → vẫn không chiếu hết.
  * Bên phòng thủ thì ngược lại.
* Lặp ở nút OR: hòa, thua, hoặc "thế cờ kém hơn" (cùng bàn, ít quân trong tay hơn) đều tính là **không chiếu hết**. "Thế cờ hơn" thì tính là chiếu hết. Khi so với lịch sử **trước gốc**, thế cờ kém hơn **không** được kết luận (vì có thể cố ý thí quân rồi chiếu hết sau) (`mate.cpp:125-185`). Cờ `repeated` lan lên cha, và kết quả có `repeated` **không** được ghi băm.
* Giới hạn `max_game_ply`: vượt giới hạn thì là không chiếu hết, nhưng ở nút AND chỉ khi bên phòng thủ còn nước.

**Dùng ở MCTS (dlshogi/Fukaura):** luồng `PvMateSearcher` chạy df-pn trên các node **dọc PV** chưa kiểm tra. `LeafDfpnNodesLimit = 40` cho df-pn nhỏ ở lá (`SearchOptions.h:103-104`).

### 8.5 Áp dụng tìm chiếu hết cho CLP
* **Ưu thế quân trong tay** vẫn đúng ở CLP (thả là tùy chọn, nên thêm quân trong tay không bao giờ làm hại bên tấn công). Có thể dùng y nguyên cho băm chiếu hết. Ưu tiên **B**.
* **Lặp ở CLP khác shogi:** người **tạo ra** lần lặp thứ 3 thua.
  * Nút OR (bên tấn công tạo lặp lần 3): bên tấn công **thua**, tức "không chiếu hết".
  * Nút AND (bên phòng thủ bị ép lặp lần 3): bên phòng thủ **thua**, tức **chiếu hết**. Shogi không có trường hợp này.
  * Chỉ kết luận khi lần thứ 3 thật sự xảy ra, tính cả lịch sử **trước gốc**. Đánh dấu `repeated` và không ghi băm.
* Thứ tự khởi tạo pn/dn: dùng **vật chất (tính cả chồng)**, ô đến có bị kiểm soát nhiều hơn không, khoảng cách tới vua, hàng của vua. Ưu tiên **B**.
* Số nước chiếu ở CLP có thể > 100 (vì thả × 4 facing × chồng). `MaxCheckMoves = 100` của shogi **không đủ**; dùng mảng động hoặc ≥1024.
* Một **df-pn chạy song song ở gốc** (1 luồng, 50–200k node mỗi nước) khi thế cờ có nhiều nước chiếu: **A/B**, lợi lớn ở tàn cuộc.

---

## 9. Ghép eval với search: correction history (bài học về eval)

`yaneuraou-search.cpp:765-814, 4003-4013`:
* `cv = 13806·pawn + 9512·minor + 11615·(nonpawnW + nonpawnB) + continuation` (continuation: 7885·(ss−2 + ss−4) + 6307·(ss−6), hoặc hằng 80695 nếu không có nước trước).
* `eval' = eval + cv/131072`.
* Update khi fail-high mà `value > staticEval`: `bonus = clamp((value − staticEval)·664/1024, ±LIMIT/4)`, với trọng số minor 150/128, nonpawn 186/128, cont 130/70/35 /128.
* Khóa băm shogi: `pawnKey` = tốt trên bàn; `minorPieceKey` = loại ≤ BISHOP; `nonPawnKey[color]` (`position.cpp:157-166, 370-384`).

**CLP:** HCE luôn có sai số hệ thống, và correction history sửa được một phần mà không cần học lại. Khóa gợi ý cho CLP: (a) **cấu trúc B** (tốt), (b) **tay của hai bên** (CLP-đặc thù và rất quan trọng!), (c) vua và vòng 8 ô quanh vua, (d) nonB theo màu. Ưu tiên **A** (có thể đã nằm trong báo cáo search; ở đây nhấn mạnh **khóa tay**).

---

## 10. Bảng tổng hợp ưu tiên

| # | Kỹ thuật | Lợi ước tính | Chi phí | Ưu tiên |
|---|---|---|---|---|
| 1 | Kẹp eval tĩnh + xử lý lặp lần 3 = thua thật | tránh treo, đúng luật | <1 ngày | A |
| 2 | Fit thang K của sigmoid trên 670k gen0 | điều kiện cho mọi bước học | giờ | A |
| 3 | Mục tiêu elmo λ≈0.33–0.5 + rescore qsearch-leaf | +50–100 Elo so với Texel chỉ dùng kết quả | 2–3 ngày | A |
| 4 | HCE kiểu Lv2–Lv9: tay>bàn, kiểm soát theo khoảng cách vua, đường cong `multi[m]`, được bảo vệ/bị tấn công ×giá trị chồng, vòng 8 ô quanh vua, bảng vua | +150–300 | 1–2 tuần | A |
| 5 | Mã hóa tay kiểu nhiệt kế (giá trị biên quân thứ n) | +20–40 (HCE), bắt buộc với NNUE | 1 ngày | A |
| 6 | Ràng buộc gương (kèm đổi facing) khi fit | hội tụ nhanh ×2 | 1 ngày | A |
| 7 | `mate_1ply` riêng cho CLP trong search + qsearch, TT depth+6 | +30–80 | 2–4 ngày | A |
| 8 | Sách prelude (72×72) đã search sẵn | +10–30, không lỗi khai cuộc | 1–2 ngày CPU | A |
| 9 | Định dạng dữ liệu nhị phân + loại trùng + xáo trộn (shuffle) | cho phép ≥100M | 2 ngày | A |
| 10 | Correction history có khóa tay | +10–30 | 1 ngày | A |
| 11 | Progress logistic → taper HCE | +10–20 | 1–2 ngày | B |
| 12 | Thành phần lượt `[board,turn]` cho đặc trưng HCE | +5–10 | <1 ngày | B |
| 13 | NNUE K+A / HalfKA theo vùng vua 256×2-32-32, DirtyPiece độ dài thay đổi, Finny cache có diff tay | +200–400 so với HCE tốt (khi đủ ≥100M thế cờ) | 3–5 tuần | B (sau HCE) |
| 14 | SFNN (EWM + SqrCReLU + layer stack k3k3/hand64z) | +30–80 so với NNUE thường | 2 tuần | C |
| 15 | df-pn ưu tiên tốt nhất (+ băm có ưu thế tay, xử lý lặp CLP) ở gốc / PV | +20–60 tàn cuộc | 1–2 tuần | B |
| 16 | `weak_mate_3ply` | +5–15 | 1 ngày | B |
| 17 | Peta-shock cho sách (chu trình = thua cho người tạo lặp) | phụ thuộc sách | 1 tuần | C |
| 18 | Đặc trưng kiểu PE9 trong NNUE | +? (đắt) | 2 tuần | C |

---

## 11. Quy trình huấn luyện đề xuất cho Kijin (1× GTX 1060 6GB, 10 luồng CPU, ≤32 GB dữ liệu)

### 11.1 Giai đoạn HCE (bắt đầu ngay với 669.988 thế cờ gen0)
1. **Làm sạch gen0.** Đọc `lppn|score|result`. Bỏ thế cờ có `|score| ≥ 3000` hoặc điểm chiếu hết, bỏ các thế cờ trùng (băm), bỏ ván không có kết quả. Nếu được thì đánh dấu "không yên tĩnh" (đang bị chiếu, bestmove là bắt quân) để bỏ hoặc rescore. Chia 95/5 train/val **theo ván** (không theo thế cờ, để tránh rò rỉ).
2. **Fit K**: cực tiểu `BCE(σ(score/K), result)` trên tập train (dự kiến K ≈ 200–600 theo đơn vị của Kijin). Cố định K.
3. **Dựng bộ đặc trưng HCE tuyến tính** (mục 2 và 3): vật chất bàn/tay (tay kiểu nhiệt kế), PST theo (loại, facing) có gương, kiểm soát ô × khoảng cách tới từng vua × số kiểm soát 0/1/2+, được bảo vệ/bị tấn công × giá trị chồng, vòng 8 ô quanh vua, bảng vua 81 ô, độ cao chồng, mobility, cặp tempo `[board,turn]`. Kijin xuất vector đặc trưng thưa ra file (lệnh `dumpfeatures`) để Python học.
4. **Fit elmo** trên GPU (PyTorch, `EmbeddingBag` thưa): `L = (1−λ)·BCE(σ(e/K), result) + λ·BCE(σ(e/K), σ(score/K))`, bắt đầu λ=0.5 (vì dữ liệu gen0 search nông nên tin kết quả nhiều hơn), Adam lr 3e-3, batch 16k, 10–30 epoch, L2 1e-6, dừng sớm theo val loss. Lượng tử hóa trọng số về int rồi kiểm tra parity C++ ↔ Python (sai lệch eval = 0).
5. **Cổng SPRT**: HCE mới vs HCE cũ.
6. **Sinh gen1 bằng HCE mới.** 10 luồng; mỗi nước `nodes 8k–20k` (hoặc depth cố định có kẹp). Ngẫu nhiên: 5 nước trong `ply 1..24`, cộng random MultiPV (diff ≤100). Bỏ ván nếu `|score|>3000` sau đoạn ngẫu nhiên. Kết thúc ván khi `|score| ≥ 3000` (adjudicate) hoặc khi có kết quả thật (chiếu hết, stalemate, lặp lần 3). Ván dài hơn 400 ply thì bỏ hoặc xử theo dấu eval. Không ghi `ply < 16` (ngoài một tập prelude riêng). Ghi nhị phân. Ước tính ~150–300 thế cờ/giây, tức **10–25M thế cờ mỗi ngày**.
7. **Lặp lại bước 3–6** với gen1 (5–20M thế cờ). Khi đã search sâu hơn thì giảm λ xuống 0.33. Mỗi thế hệ trộn khoảng 30% dữ liệu thế hệ trước.
8. **Rescore** (khi có thời gian CPU rảnh): chấm lại dữ liệu cũ bằng engine mới, ở **lá qsearch** (kiểu Apery), để nâng chất lượng nhãn mà không phải tự đấu lại.

### 11.2 Giai đoạn NNUE (khi HCE đã ổn định và có ≥50–100M thế cờ)
1. **Dữ liệu**: 100–300M thế cờ × ~64–100 B ≈ **10–25 GB** (≤32 GB). Xáo trộn toàn cục theo khối (chia 64 file nhỏ → xáo từng file → đọc xen kẽ). Loại trùng bằng băm 64 bit.
2. **Kiến trúc v1**: đặc trưng `K⊗vùng(13) × A_CLP` (quân đỉnh 46 trạng thái × 81 ô + thân chồng nhiệt kế + tay nhiệt kế), có gương nếu luật đối xứng. FT 256 ×2 phía → 32 → 32 → 1. Số feature bật mỗi phía ≈ 40–120.
3. **Huấn luyện trên GTX 1060**: PyTorch với sparse FT (`EmbeddingBag` sum hoặc kernel tự viết), batch 16384, Adam lr 1e-3 → giảm kiểu newbob/cosine, ~400M mẫu (khoảng 1–3 ngày GPU). Mất mát giống elmo (λ 0.3–0.5, K đã fit), đầu ra `σ(out·FV_SCALE_eff/K)`. Khi lượng tử hóa: kẹp weight FT vào int16 với scale 127 và weight ẩn vào int8 với scale 64 **ngay trong lúc học** (clipping) để không bị tràn.
4. **Suy luận C++**: accumulator stack theo worker, `DirtyPiece` độ dài thay đổi (đi chồng, bắt chồng, xoay, thả lên chồng). Nếu `removed+added ≥ ~40` thì refresh. Thêm Finny cache theo (perspective, vùng vua), có diff tay theo **đếm**. Kẹp đầu ra ±31753-kiểu. Viết test parity (giống `test_accumulator`) so tăng dần với tính lại toàn bộ, cả khi undo/redo.
5. **Vòng lặp**: net_k sinh dữ liệu gen_{k+1} (search sâu hơn vì NNUE). Học lại từ đầu hoặc tiếp tục trên dữ liệu mới + 30% cũ. Qua cổng SPRT. Sau 2–3 vòng, thử layer stack `hand64z`/`k3k3` (SFNN-lite: FT 512, EWM, H1=7 + shortcut, H2=32), chỉ khi dữ liệu ≥200M.
6. **Mate và sách song song**: `mate_1ply` CLP (A) phải có **trước** khi sinh dữ liệu NNUE, để nhãn tàn cuộc đúng. Sách prelude dùng ngay từ gen1 (với diff lớn để đa dạng khi sinh dữ liệu; diff nhỏ khi đấu).

---

### Phụ lục: các tệp đã đọc
`src/evaluate.h`, `src/evaluate.cpp`, `src/eval/material/evaluate_material.cpp`, `src/eval/kppt/*`, `src/eval/kpp_kkpt/*`, `src/nnue/architectures/README.md`, `halfkp_256x2-32-32.h`, `sfnn_network.h`, `src/nnue/network.cpp`, `nnue_common.h`, `nnue_accumulator.h`, `nnue_feature_transformer.h` (1–620, 673–684, 1180–1296, 1461), `src/nnue/features/*` (half_ka_hm2, half_kpe9, pe9, half_relative_kp, a2, half_ka2, half_kp_vm, k, p, features_common, index_list), `layers/sqr_clipped_relu.h` (grep), `src/book/book.h`, `book.cpp` (90–150, 195–235, 355–425, 1290–1871), `makebook.cpp`, `makebook2025.cpp` (1–240, 980–1520), `peta_shock_solver.h`, `policybook.*` (một phần), `src/mate/mate.h`, `mate.cpp` (20–185), `mate_solver.cpp`, `mate_dfpn.hpp` (1–1278), `mate_move_picker.h`, `mate1ply_without_effect.cpp` (1–130, 700–1040), `src/extra/sfen_packer.cpp` (1–260), `src/position.cpp` (1860–1900, grep khóa), `yaneuraou-search.cpp` (các đoạn mate1ply, draw, correction), `eval/deep/nn_types.*` (grep), `dlshogi-engine/UctSearch.cpp` (1060–1127), `PvMateSearch.h`, `SearchOptions.h` (grep), `tools/memo/*.md`. Đọc chéo: `apery-master/src/usi.cpp` (225–520, 640–715, 800–1010), `evaluate.hpp` (250–300), `python-dlshogi2/pydlshogi2/train.py` (grep).
