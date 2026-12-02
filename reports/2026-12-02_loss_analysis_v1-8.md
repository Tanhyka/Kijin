# Phân tích 31 ván thua: Kijin_v1-8 gặp Homei_v4-9 (150 ms/nước, 4 luồng)

Ngày: 2026-12-02. Trận: `games/base40_v1-8_vs_v4-9_150` (40 ván, thắng 9, thua 31, cả 31 ván thua đều bị chiếu hết, không có ván nào hết giờ hay đi sai luật).
Mẫu phụ (chỉ dùng cho phần khai cuộc): `games/meas_Kijin_v1-6_vs_v4-9_150` (32 ván), `meas_Kijin_v1-7_vs_v4-9_150` (20 ván), `meas_v1-9b_vs_v4-9_150` (30 ván).
Homei được coi là hộp đen, chỉ dùng kỳ phổ. Mọi phân tích bằng engine đều dùng chính Kijin_v1-8 với **1 luồng**, tổng CPU khoảng 9,5 phút.

## Phương pháp

| Bước | Công cụ (trong `tools/`) | Nội dung |
|---|---|---|
| Đọc kỳ phổ | `loss_parse.py` | LPGF → mỗi ply một bản ghi (LPPN trước nước đi, ai đi, bộ nước theo định dạng tuple). LPGF **không lưu eval** của engine, nên phải chấm lại. |
| Đường eval | `loss_engine.py traj` | Chạy dev `search 200` (1 luồng) ở 1282 thế mà Kijin phải đi trong 31 ván thua. Điểm tính theo phía Kijin. |
| Điểm mất thế | (inline) | Định nghĩa: ply đầu tiên mà điểm ≤ -300 và từ đó về sau luôn ≤ -150. |
| Tìm kiếm sâu | `loss_engine.py list` | `search 3000` (thực tế dừng ở khoảng 1,5–3 s) tại (A) thế trước nước đi ở điểm mất thế và (B) thế ngay sau nước Kijin đi. Thêm 6 ván sụp đổ đột ngột. Tổng 78 thế. |
| Dò đòn chiếu hết | `loss_engine.py list` | `search 300` ở 860 thế ngay sau nước của Kijin (Homei đi), chỉ lấy những thế mà điểm của Kijin trước nước đi > -1500. |
| Đặc trưng CLP | `loss_patterns.py` | Loại nước (đi đơn / Đội / xoay / thả), thả từ dự bị hay từ tù binh, ăn quân (ăn cả chồng), chiếu, thả cách Vương đối phương ≤ 2 ô, áp lực lên vùng Vương, vật chất (theo trọng số HCE). |
| Chạy lại qua giao thức | `loss_replay.py`, `loss_threatcheck.py` | Đưa thế cờ kèm lịch sử ván qua giao thức clp-ep 1 (Threads 1) để xem Kijin chọn nước gì, dùng bao nhiêu thời gian, có `DfpnPct` hay không. |

Lưu ý về thang điểm: một quân trong HCE đáng khoảng 400–1000 (ví dụ Xa trên bàn 524, trong tay 463). Mức -300 tương đương chưa tới một quân nhẹ.

## 1. Kijin mất thế ở giai đoạn nào? Tụt dần hay sụp đột ngột?

**Mất thế sớm, chủ yếu ở trung cuộc sớm.** 29/31 ván có điểm mất thế (ván 0025 và 0036 là sụp đổ hẳn, không có giai đoạn tụt dần).

| Ply mất thế (tính từ thế xuất phát; các thế HvH vốn đã ở khoảng ply 8–16 của ván thật) | Số ván |
|---|---|
| ≤ 20 | 10 |
| 21–40 | 14 |
| > 40 | 5 |
| Trung vị | **ply 28** (ván thua dài trung bình 83 ply) |

Về vật chất: ply đầu tiên mà vật chất ≤ -400 và không gỡ lại được có trung vị khoảng ply 38. Đến ply 40, 21/31 ván Kijin đã thiếu ≥ 400. Như vậy đa số ván thua theo trình tự: **thiếu vật chất trước, sau đó mới bị tấn công Vương bằng quân thả**. Cuối ván, Homei kết thúc bằng một chuỗi thả quân chiếu liên tiếp (xem mục 4).

Ba kiểu thua:

| Kiểu | Số ván | Mô tả |
|---|---|---|
| A. Mất đòn ở trung cuộc: tụt ≥ 400 trong một cặp nước | 14 (gồm 0011 và 0030) | 0002, 0005, 0008, 0010, 0011, 0014, 0018, 0020, 0022, 0023, 0027, 0029, 0030, 0031. Thường là Homei thả quân không chiếu nhưng bắt đôi, hoặc ăn cả một chồng. |
| B. Tụt dần (mỗi bước < 400) | 15 | Điểm 200 ms dao động từ -100 đến -300 trong 10–20 ply, rồi trượt xuống. |
| C. Sụp đột ngột vì bị chiếu hết khi điểm vẫn > -600 | 6 (0011, 0020, 0025, 0029, 0030, 0036; có giao với A) | Mạng chiếu hết bằng thả quân dài 7–10 ply. |

**"Lạc quan nông".** Tại 26 điểm mất thế (bỏ các thế đặc biệt), điểm ở 200 ms cao hơn điểm khi tìm sâu 3 s trung bình +138 (trung vị +80), và 11/26 thế lệch ≥ 100. Ví dụ ván 0018 ply 19: -110 so với -482; ván 0020 ply 30: -196 so với -760; ván 0033 ply 50: -118 so với -494. Nghĩa là Kijin không thấy mối đe dọa cho tới khi đã quá muộn.

**Độ sâu đạt được rất thấp.** Ở thời gian 200 ms 1 luồng, độ sâu trung vị chỉ là 5 khi tổng số quân trong tay hai bên ≤ 2, và 4 khi ≥ 3 (khoảng 60 nghìn node). Thế có nhiều quân trong tay thì nhánh rất rộng. Thêm vào đó, với `movetime 150` Kijin chỉ dùng trung bình **103 ms** (trung vị 121 ms); 13/33 thế mẫu dùng < 100 ms (đo qua giao thức). Nguyên nhân: luật "chỉ bắt đầu vòng lặp mới nếu chạy kịp" vẫn áp dụng ngay cả khi `movetime` cố định, nên khoảng 30% thời gian bị bỏ phí.

## 2. Bỏ sót chiếu hết: lỗi chân trời/an toàn Vương hay lỗi lượng giá?

**a) Kijin bị chiếu hết khi điểm của chính nó còn > -600: 6/31 ván (19%).**

| Ván, ply | Nước đã đi | Điểm 200 ms | Tìm sâu 3 s, 1 luồng | Kết luận |
|---|---|---|---|---|
| 0036, 187 | Li2 | **+1747** | Sau Li2, Homei có **chiếu hết sau 7 ply**. Thế A sâu chọn `team 7,3→7,6` (+207). | Chân trời. Homei có 9 quân trong tay (TTTSSKPPB), Vương Kijin có Katt=0 (không ô nào bị tấn công), Kesc=3 (3 ô thoát). Eval hoàn toàn không thấy nguy hiểm. |
| 0030, 55 | Ba9˄ (ăn quân) | -189 | Sau nước đi: chiếu hết sau 7 ply. Thế A sâu chọn Tuong `8,5→7,6` (-52). | Chân trời: tham ăn quân trong khi Homei có TKK trong tay. |
| 0025, 46/50 | Vi2 / Vi1 | -484 / +136 | Tìm sâu thấy chiếu hết sau 10 ply ngay tại ply 46 (nước ép). | Lỗi nằm sớm hơn (ply 42–44): Vương bị thả quân chiếu liên tục mà eval vẫn khoảng -400. |
| 0020, 84 | Va7 | -471 | Sau nước đi: chiếu hết sau 7 ply (thế A sâu ở độ sâu 5 vẫn chưa nhận ra). | Ván đã xấu (-1400 ở ply 78), mạng chiếu hết nằm ngoài tầm. |
| 0029, 61 | Vi2 | -37 | Tìm sâu: -1551, rồi -1650 ngay sau đó. | Chân trời (thế gần như ép buộc). |
| **0011, 34** | **Sh4<** | **M+7 (Kijin chiếu hết được)** | Kijin 1 luồng tìm ra chiếu hết sau 7 ply bằng `single 0,3 0,5 LONG` (chạy qua giao thức 150 ms: 3/3 lần đều chọn nước này, 2/3 lần báo mate 7). Sau Sh4<, Homei có chiếu hết sau 9 ply. | **Trong ván, với 4 luồng, Kijin chọn nước khác nước của chính nó khi chạy 1 luồng.** Nghi do cách chọn nước tốt nhất trong SMP / vòng lặp dở dang (chưa kiểm chứng ở 4 luồng vì giới hạn CPU). |

Dò rộng 860 thế ngay sau nước của Kijin bằng `search 300` cho phía Homei: chỉ 13 thế (7 ván) cho thấy Homei có chiếu hết. Tất cả đều là nước Vương bị ép ở cuối ván, chiếu hết trong 1–5 nước. Như vậy **các mạng chiếu hết dài 7–10 ply không lộ ra ở 300 ms**, chỉ thấy được khi tìm 1,5–3 s.

`DfpnPct=100` (500 ms) cũng **không** chứng minh được chiếu hết của Homei ở 0036@187, 0030@55, 0020@84. Lý do: lần dò df-pn ở gốc chỉ có 2000 node, còn lần dò lớn chỉ chạy khi đạt độ sâu 6 và điểm ≥ 50. Hơn nữa df-pn chỉ dò chiếu hết cho phía mình, không dò mối đe dọa chiếu hết của đối phương.

**b) Tại điểm mất thế của 26 ván (không tính các thế đặc biệt):** tìm sâu chọn nước khác ở 19/26 thế, và trong **14/26 thế nước đã đi kém nước tìm sâu chọn ≥ 100**. Bảy thế còn lại, tìm sâu cũng chọn đúng nước đã đi; ở đó lỗi nằm sớm hơn hoặc thuộc về lượng giá.

**Kết luận câu 2:** phần lớn là **chân trời cộng an toàn Vương**, không phải lỗi giá trị vật chất. Chỉ cần sâu hơn khoảng 1–2 ply là tránh được khoảng 55% lỗi ở điểm mất thế và 3–4 trong 6 vụ sụp đổ. Tuy vậy, lượng giá an toàn Vương góp phần trực tiếp vào việc phải tìm sâu mới thấy: eval cho +1747 khi đối phương cầm 9 quân. Mục 4 phân tích chi tiết.

## 3. Khai cuộc

- Thế xuất phát: 36/40 ván là thế HvH (ply 8–16, dự bị đã thả hết, tức `-/-`), 4 ván là thế ban đầu. Mỗi thế được chơi 2 ván đổi màu. **13/20 cặp Kijin thua cả hai màu**, 5 cặp hòa 1–1, 2 cặp thắng cả hai. Thua là do sức cờ, không phải do thế khai cuộc lệch về một màu. Theo màu: Kijin cầm Cam thắng 5/20, cầm Xanh thắng 4/20.
- Thế ban đầu: base40 thắng 3/4. Gộp cả 4 trận gặp v4-9 thì thắng **3/10**, tức không tốt hơn thế HvH (gộp: 39/120). Các thế HvH tệ nhất qua cả 4 trận (theo thứ tự xáo trộn của `ladder.txt` với seed 1): chỉ số 13 (0/6), 14 (0/6), 15 (0/4), 16, 17, 18 (0/2 mỗi thế), 10 và 11 (1/6). Ở 7/31 ván thua, điểm của Kijin tại nước đầu tiên đã ≤ -100 (0005, 0008, 0011, 0012, 0019, 0031, 0037); đây là các thế HvH mà Kijin vào thế xấu ngay.
- **Homei hầu như không lặp lại nước đi.** Với các thế xuất hiện ≥ 2 lần trong 30 ply đầu của 4 trận, Homei đi cùng một nước ở 25/61 thế (41%). Cùng chỉ số ván, trận khác thường rẽ nhánh ngay ply 0–2, và nhiều lần chính Homei rẽ trước. Với 4 luồng, Homei không tất định. Một dấu hiệu sách nhỏ: khi cầm Cam từ thế ban đầu, Homei đi `L*b6 L*h5 P*b5 P*h3 Pc6 Lg5 Sb4 Bf4>` giống hệt nhau ở trận v1-6 và v1-7; khi cầm Xanh, Homei đáp `P*h5` 3/5 lần. Mẫu quá nhỏ để xây sách chống Homei. Hơn nữa thế ban đầu chỉ chiếm 10% số ván trong bộ đo, nên **sách khai cuộc không phải là đòn bẩy chính.**

## 4. Mẫu riêng của CLP mà Kijin đánh giá sai

Thống kê nước đi trong 31 ván thua, so với 9 ván thắng:

| Chỉ số (% số nước của bên đó) | Kijin khi thua | Homei khi Kijin thua | Kijin khi thắng | Homei khi Kijin thắng |
|---|---|---|---|---|
| Chiếu | 12.2 | **22.2** | 26.7 | 12.3 |
| Thả quân (từ tù binh) | 21.8 | **31.4** | 27.5 | 22.7 |
| Thả quân chiếu | 7.1 | **14.1** | 16.4 | 8.6 |
| Thả quân cách Vương địch ≤ 2 ô | 8.9 | **16.5** | 18.3 | 10.2 |
| Ăn cả chồng (≥ 2 quân) | 1.1 | 1.6 | 1.9 | 2.4 |
| Đi Đội (team) | 4.5 | 4.4 | 3.4 | 5.6 |
| Xoay (riêng nước xoay / xoay sau khi đi) | 2.8 / 25.5 | 1.6 / 20.4 | 2.6 / 28.8 | 0.8 / 17.4 |

Quy luật rất rõ: **bên nào giành được thế tấn công bằng thả quân vào vùng Vương thì thắng.** Trong ván thua, Homei thả quân chiếu nhiều gấp đôi Kijin. Số quân trong tay trung bình (ply 11–60): Kijin 1,77, Homei 2,22.

Các mẫu cụ thể:

1. **Mạng chiếu hết bằng chuỗi thả quân chiếu kèm thí quân.** Ở cả 6 vụ sụp đổ, chuỗi kết thúc có dạng: thả quân, chiếu → Kijin ăn quân vừa thả (vật chất của Kijin *tăng*, eval tăng) → lại thả quân chiếu → ... → hết. Ví dụ 0036 ply 188–194: K\*c4˅, P\*a2, T\*c4˄, P\*b6, tất cả đều là thả quân chiếu. 0020 ply 79–91 và 0030 ply 56–62 giống hệt. Qsearch của Kijin chỉ xét nước ăn quân (khi bị chiếu thì xét nước tránh chiếu), **không xét thả quân chiếu**. Mỗi nước thí lại trông như được thêm vật chất.
2. **Lượng giá an toàn Vương quá yếu khi đối phương cầm nhiều quân.** Vùng Vương chỉ là 3×3. Các hạng mục nguy hiểm đều tuyến tính và nhỏ (`hand×drop_holes` -22 với số quân trong tay bị chặn ở 6; `few escapes×hand` -14). Ở 0036@187, Homei cầm 9 quân, Vương Kijin có 3 ô thoát và không ô nào bị tấn công, eval vẫn cho +1747. Thực tế đối phương thả quân từ xa (Long, Xa, Phượng) để chiếu, nên vùng 3×3 với "ô bị tấn công" không đo đúng mức nguy hiểm.
3. **Quân thả không chiếu nhưng bắt đôi, và ăn cả chồng.** Ở 8/26 điểm mất thế, nước quyết định của Homei là thả quân không chiếu để tạo đe dọa kép: 0002 B\*e6, 0005 T\*i2, 0010 S\*d7 (rồi Sc7 ăn chồng 2 quân), 0013 B\*g2 (rồi ăn chồng 2 quân), 0018 X\*b9, 0026 S\*f3, 0027 S\*d3, 0031 S\*i3. Ở 4/26 điểm có cảnh Homei ăn chồng 2 quân (0010, 0013, 0022 Bc1, 0028 Xc7). Trong cây tìm kiếm của Kijin, ở các nút độ sâu ≤ 5 (gần như mọi nút trong, vì độ sâu tổng chỉ 4–5), **nhánh "thả quân không chiếu" bị bỏ qua hoặc cắt bằng LMP/futility**. Vì vậy những nước thả bắt đôi của đối phương nằm đúng ở chỗ Kijin không nhìn tới.
4. **Kijin thả Binh hoặc Phượng vào ô bị kiểm soát.** Ở các điểm mất thế, Kijin thả B/P và bị ăn ngay: 0009 B\*f5 bị Lf5 ăn, 0017 B\*e5 bị Le5 ăn, 0034 B\*e5, 0026 P\*e2, 0002 P\*d6. Đây là các nước "chặn hoặc đe dọa" được chấm trên chân trời nông.
5. **Xoay:** Kijin dùng nhiều nước xoay thuần (2,8% so với 1,6%), nhưng tỷ lệ này cũng giống khi Kijin thắng, nên không phải nguyên nhân chính. **Dự bị L/P:** 36/40 thế đã thả hết dự bị, 4 ván thế ban đầu không đủ dữ liệu. **Chồng:** Kijin bị ăn chồng nhiều hơn một chút (21 so với 14 lần), là yếu tố phụ.

## 5. Top 3 sửa đổi search/eval, xếp theo Elo kỳ vọng

**#1 (ước tính +40 đến +70 Elo): Tìm kiếm có nhận biết đe dọa từ quân thả.**

- (a) Không bỏ qua hoặc cắt LMP/futility đối với nước thả quân không chiếu nếu nước đó **tấn công ≥ 2 quân địch, hoặc tấn công một chồng, hoặc rơi vào vùng bán kính 2 quanh Vương địch**. Áp dụng ở cả bước "skip generating quiet drops" (search.cpp, nhánh `!board_phase ... continue`) lẫn LMP.
- (b) Qsearch: ở ply qsearch đầu tiên (qd == 0), thêm **các nước thả quân chiếu** và nước đi chiếu, có giới hạn số nước và lọc bằng SEE ≥ 0 hoặc ô thả an toàn.
- (c) **Kiểm tra đe dọa chiếu hết ở gốc:** trước khi trả về bestmove (và khi điểm > -MATE_BOUND), chạy df-pn cho **phía đối phương** ở thế sau nước tốt nhất, khoảng 5–10% thời gian (10–30 nghìn node). Nếu chứng minh được chiếu hết thì loại nước đó và lấy nước kế tiếp trong danh sách gốc. Nhắm trực tiếp vào 6/31 vụ sụp đổ cộng một phần kiểu A.
- Bộ test: T1, T3, T5, T10 bên dưới.

**#2 (ước tính +30 đến +50 Elo): Lượng giá an toàn Vương theo quân trong tay, phi tuyến.**

- Mở rộng vùng Vương lên bán kính 2. Thêm đặc trưng "**số ô mà đối phương thả quân chiếu được mà không bị mình bảo vệ**" cho từng loại quân trong tay (có thể tận dụng hạ tầng `may_give_check` và mate1). Thay các hạng mục tuyến tính bằng bảng attack-units bậc 2 (kiểu danger^2/k), tính theo tổng giá trị quân trong tay của đối phương thay vì chặn ở 6.
- Tune lại bằng `tools/tune_hce.py` trên dữ liệu self-play cộng các thế trích từ kỳ phổ đã có (nhãn là kết quả ván và điểm của chính Kijin, không dùng Homei chấm). Mục tiêu: T1 (0036@187) phải cho điểm âm hoặc gần 0 ngay ở độ sâu nông.

**#3 (ước tính +15 đến +30 Elo): Dùng hết thời gian và sửa chọn nước khi chạy SMP.**

- Khi `movetime` cố định, không áp dụng luật "vòng lặp sau có chạy kịp không". Hiện Kijin chỉ dùng trung bình 103/150 ms, nên khoảng 30% thời gian bị bỏ phí. Vòng lặp dở dang vẫn trả về nước hợp lệ (comment trong code đã ghi điều này).
- T2 (0011@34): 1 luồng tìm ra M+7, nhưng trong ván 4 luồng lại chọn Sh4< và thua sau 9 ply. Cần kiểm tra việc chọn `root_best` khi dừng giữa vòng lặp, và việc luồng phụ không góp nước hay độ sâu (nên lấy nước của luồng có độ sâu hoàn thành cao nhất, hoặc ưu tiên điểm mate). Việc này cần chạy thử 4 luồng trong một batch được duyệt.

(Ngoài top 3) Sách khai cuộc chống Homei có giá trị thấp: Homei không tất định, và thế ban đầu chỉ chiếm 10% bộ đo.

## Thế cờ tiêu biểu (bộ test; LPPN là thế trước nước Kijin đi, Kijin là bên đi)

- **T1** 0036@187. Kijin đi Li2 (+1747), sau đó bị chiếu hết sau 7 ply. Mong muốn: không đi Li2 (tìm sâu chọn `team 7,3 7,6 LONG`).
  `lppn1 2s12T2S2V21/8X2/B2b0B2B21b1B2B2B2/4B14/2K33v02/7L21/b04x32b0/3[B2L2]5/x05B0k1x0 c -/- KBBBB/TTTSSKPPB 186`
- **T2** 0011@34. Kijin đi Sh4< trong khi đang có M+7. Mong muốn: `single 0,3 0,5 LONG`, chiếu hết sau 7 ply.
  `lppn1 3l01T2V2K2X2/2l01T22S21/B22B2B2B2B2B2[B2X2]/3B25/5K23/9/b0b0B2T1b0b0b0b0b0/6v0s01/x01s01s03x0 x -/- TKPBB/KP 33`
- **T3** 0030@55. Kijin đi Ba9˄ (ăn quân), sau đó bị chiếu hết sau 7 ply. Mong muốn: `single 8,5 7,6 TUONG - 3`.
  `lppn1 x1B32V2L2S21b2/1p01S22T22/[B2X2]B21B3B2B2B2B2B2/9/5B23/4k21b02/b04b01b0b3/2v0p0T3s1l01x0/x01s02T01k01 c -/- BB/TKK 54`
- **T4** 0025@46. Kijin đi Vi2; tìm sâu thấy chiếu hết sau 10 ply. Mong muốn: eval nhận ra thế đã thua (để kiểm tra eval ở các ply 42–44).
  `lppn1 X22T2V2T21k21/3S2S24/B1B2[B2K3]B2B2B2B2B2[B2X2]/9/6b12/1[b0l0]2b0[L2K3]3/b02b0b01b0b0b0/4p01t01v0/x01s0t02s31X0 x -/- P/K 45`
- **T5** 0020@84. Kijin đi Va7, sau đó bị chiếu hết sau 7 ply. Mong muốn: thấy được mạng chiếu hết.
  `lppn1 X22V21B31x3t0/1k12T1X23/B2B2B21B21[b0p0]b0B2/3B25/1K23b03/4L24/b0K01b01l0b0T31/1v07/x0s0s01B3B33 c -/- TSB/SKPBB 83`
- **T6** 0008@11. Kijin đi Pf9 (tìm sâu: -570 sau nước đi). Mong muốn: `rotate 2,6 - KI - 1` (-106).
  `lppn1 X21S2T21T2S21X2/2V24L21/[B2K3]B2B2B2B21[B2K2]B2B2/5B23/9/2b01[b0p0]4/[b0k3]P2b01b0b0[b0k0]b0b0/3l05/x01s0t0v0t0s01x0 c -/- -/- 10`
- **T7** 0031@2. Kijin đi Sh2 (tìm sâu: -666 sau nước đi). Mong muốn: `single 7,8 6,8 XA - 3` (-157).
  `lppn1 X2K22V21S21X2/2T2S21L2T22/B2B2[B2P2]B2B2B2B2B2B2/9/5K33/4b01b02/b0b0b0b01b01b0b0/2t0p0t01l01x0/x0k0s01v01s0k01 x -/- -/- 1`
- **T8** 0022@31. Kijin đi Xc1< (tìm sâu: -741 sau nước đi), sau đó bị Bc1 ăn chồng. Mong muốn: `single 0,6 1,7 SI - 3` (-477).
  `lppn1 X2K2S2T22S21b2/3V2T23X2/B2B2B2B2B22B2B2/5B22L2/2B21L24/7p01/b0b0b3[b0p0]1b0b0b0b0/3s0k2s03/x0k01t0v0t01k0x0 c -/- -/- 30`
- **T9** 0037@16. Kijin đi [K]g1> (tìm sâu: -557 sau nước đi). Mong muốn: `single 8,8 4,8 XA - 3` (-265).
  `lppn1 X21S2T22S2K2X2/2V21T2L23/B2B21b3B2B2B21B2/3b05/4K3[B2P2][b0k0]2/2K06/b0b01b0b0b0b0b01/1s0p02l03/x01v0t01t0s01x0 x -/- -/B 15`
- **T10** 0010@13. Kijin đi Kb2 (+117); Homei đáp S\*d7˄ bắt đôi rồi ăn chồng 2 quân, điểm còn -625. Mong muốn: nhận ra đòn thả quân bắt đôi. Tìm sâu 3 s vẫn chọn Kb2, nên đây là lỗi lượng giá/chân trời của đòn thả, là thế khó nhất trong bộ.
  `lppn1 1K2S2T21T23/5V21x31/B2[B2L2][B2P2]B2B2B2B2B21/6[B2K0]2/9/4k14/b0b0b0b0b0b0b0b0X1/1l02p0t0v0s01/x01s02t0k02 c -/- XB/S 12`

Dữ liệu trung gian (đường eval, kết quả tìm sâu) nằm ở scratchpad của phiên, không lưu trong dự án. Có thể tạo lại bằng các script trong `tools/`: `loss_parse.py`, `loss_engine.py`, `loss_patterns.py`, `loss_replay.py`, `loss_threatcheck.py`.
