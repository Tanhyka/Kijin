# NNUE v1 của Kijin — đặc tả (2026-12-02)

Mục đích: thay HCE 101 đặc trưng bằng mạng NNUE nhỏ, huấn luyện trên dữ liệu self-play của Kijin (gen0, gen1, gen2). Đây là hợp đồng chung giữa phần C++ (engine) và phần Python (trainer). Ai đổi gì ở đây phải đổi cả hai phía.

## 1. Phối cảnh (perspective)
Mỗi thế có 2 phối cảnh: `P = stm` ("us") và `P = other(stm)` ("them").
Với phối cảnh P, mỗi quân (màu c, loại t, hướng f) trên ô s được đổi sang:
- `rc = (c == P) ? 0 : 1`
- nếu `P == CAM`: `rs = s`, `rf = f`
- nếu `P == XANH`: `rs = 80 - s` (xoay 180°), `rf = (f + 2) & 3`

(Luật CLP đối xứng qua phép xoay 180° kèm đổi màu và lật hướng, nên một phối cảnh của XANH nhìn giống hệt một phối cảnh của CAM.)

## 2. Đặc trưng (6736 chỉ số, mỗi phối cảnh)
| Nhóm | Chỉ số | Số |
| :--- | :--- | ---: |
| Quân trên đỉnh chồng (kể cả Vương) | `((rc*8 + t)*4 + rf)*81 + rs` | 5184 |
| Mỗi quân bên dưới đỉnh (lặp lại nếu chồng có nhiều quân cùng loại → cộng nhiều lần) | `5184 + (rc*8 + t)*81 + rs` | 1296 |
| Quân trong tay `pris[c][t]`, t = 1..7, kích hoạt k = 1..min(n,18) (tích lũy) | `6480 + (rc*7 + (t-1))*18 + (k-1)` | 252 |
| Dự bị `res[c][i]` (i = 0 LONG, 1 PHUONG) khi khác 0 | `6732 + rc*2 + i` | 4 |

Không có king bucket (dữ liệu còn ít). Mọi thế có ≤ 40 quân nên ≤ 40 + 126 + 4 đặc trưng; thực tế < 120. Số đặc trưng của hai phối cảnh luôn bằng nhau.

## 3. Kiến trúc
`FT: 6736 → 256` (mỗi phối cảnh, trọng số dùng chung) → nối `[us(256), them(256)]` = 512 → ClippedReLU → `L1: 512 → 32` → ClippedReLU → `L2: 32 → 32` → ClippedReLU → `OUT: 32 → 1`.
Float: ClippedReLU = clamp(x, 0, 1). Giá trị lượng giá (cp, theo bên đi) = `out * 600`.

## 4. Lượng tử hóa (kiểu Stockfish halfkp_256x2-32-32)
- FT: trọng số và bias `int16 = round(w * 127)`; accumulator int16; kích hoạt = clamp(acc, 0, 127) → uint8.
- L1, L2: trọng số `int8 = round(w * 64)` (khi train kẹp |w| ≤ 127/64); bias `int32 = round(b * 127 * 64)`. Đầu ra = `(Σ + bias) >> 6` (dịch số học), rồi clamp [0, 127].
- OUT: trọng số `int8 = round(w * 64)` (kẹp như trên), bias `int32 = round(b * 127 * 64)`. `raw = Σ + bias` (đơn vị 127·64 trên 1.0). `eval_cp = raw * 600 / (127 * 64)` (chia nguyên làm tròn về 0, tính bằng int64).
- Trước khi lấy eval từ mạng: không có gì khác (không trộn HCE).

## 5. Định dạng tệp mạng `.nn` (little endian)
```
char[8]  magic "KJNNUE1\n"
u32      n_features (6736), u32 ft_out (256), u32 l1_out (32), u32 l2_out (32)
i16      ft_bias[256]
i16      ft_weight[6736][256]      (hàng theo đặc trưng)
i32      l1_bias[32];  i8 l1_weight[32][512]   (hàng theo neuron đầu ra; cột 0..255 = us, 256..511 = them)
i32      l2_bias[32];  i8 l2_weight[32][32]
i32      out_bias[1];  i8 out_weight[1][32]
u32      checksum = tổng mọi byte phía trước (mod 2^32)
```

## 6. Định dạng dữ liệu train `KJFEAT1` (C++ ghi, Python đọc)
Lệnh engine: `nnuedump <out.bin> <in1.txt> [in2.txt ...]` (đọc dòng `lppn|score|result[|ply|move]`).
```
char[8] magic "KJFEAT1\n"
mỗi bản ghi: i16 score (bên đi, cp, kẹp ±10000) | i8 result (bên đi: 1, 0, -1) | u8 n | u16 us[n] | u16 them[n]
```
Python loại trùng theo nội dung đặc trưng (hoặc theo LPPN trước khi dump; C++ có thể loại trùng theo khóa Zobrist trong một lần chạy).

## 7. Kiểm parity
Lệnh engine: `nnueeval <net.nn> <in.txt> <n>` in `eval_cp` của n thế đầu (một số mỗi dòng, theo bên đi). Python mô phỏng số nguyên y hệt mục 4 trên cùng các thế (qua `KJFEAT1`) phải khớp **100 %** từng số.

## 8. Engine
- Option `EvalFile` (đường dẫn `.nn`, mặc định `kijin.nn` cạnh exe) và `UseNNUE` (mặc định true nếu tải được mạng). Không có mạng hợp lệ → dùng HCE như cũ, không lỗi.
- Accumulator tăng dần theo `MoveDelta` (gỡ đặc trưng của chồng cũ trên các ô bị chạm, thêm đặc trưng chồng mới, đổi tay, đổi dự bị), lưu theo ply trong stack của search; null move chỉ đổi phối cảnh, không đổi accumulator. Kiểm: accumulator tăng dần == tính lại từ đầu trên ≥ 100 000 nút ngẫu nhiên (kể cả unmake).
- AVX2 cho FT (cộng/trừ int16) và L1 (int8·uint8 → int32). Có đường dự phòng vô hướng cho kiểm tra.
- `piece_value` / SEE / pruning vẫn dùng thang HCE.

## 8b. Bản v1r — NNUE phần dư (2026-12-02, sau gate g01: 1–19 vs HCE)
Mạng thuần (v1) học thuộc 1 triệu thế và kém HCE ở thế lạ (tương quan với nhãn ở thế cân bằng 0.25 so với 0.47). v1r giữ nguyên đặc trưng, kiến trúc, lượng tử hóa; chỉ đổi:
- Tệp mạng magic `"KJNNUE2\n"` (bố cục y hệt v1) = mạng phần dư: **eval = HCE(pos) + nnue_cp(pos)** (cả hai theo bên đi, cộng trước khi kẹp ±28999). Engine vẫn đọc được `KJNNUE1` (mạng thuần).
- Dữ liệu `KJFEAT2` (magic `"KJFEAT2\n"`): mỗi bản ghi `i16 score | i16 hce | i8 result | u8 n | u16 us[n] | u16 them[n]`, `hce` = `evaluate()` HCE tĩnh của thế (bên đi, kẹp ±10000). `nnuedump` ghi KJFEAT2 (thêm tùy chọn ghi KJFEAT1 nếu cần).
- `nnueeval` với mạng KJNNUE2 in ra eval cuối cùng (HCE + phần dư); thêm cột phụ không cần thiết.
- Huấn luyện: `p = σ((hce + net·600)/K)`, đầu ra mạng khởi tạo 0 (bias và trọng số OUT = 0) nên lúc đầu mạng = HCE. Validation chính trên dữ liệu **khác ván** (gen2a), không chỉ 2 % cắt từ cùng ván.

## 9. Huấn luyện (bản đầu)
- Loss WDL: `p = σ(eval/K)`, `t = λ·σ(score/K) + (1−λ)·(result+1)/2`, `loss = |p − t|^2.5`; K fit trên dữ liệu (sigmoid tỷ lệ thắng theo điểm), λ 1.0 → 0.75.
- Adam lr 1e-3, batch 16384, giảm lr theo cấp số, kẹp trọng số L1/L2/OUT sau mỗi bước; GTX 1060 FP32.
- Tách 2 % làm validation; dừng khi val loss ngừng giảm.
