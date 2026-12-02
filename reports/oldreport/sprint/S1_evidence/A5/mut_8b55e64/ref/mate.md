# Bộ Thế Cờ Kiểm Định Chiếu Hết (Mate Suite)

Tổng hợp 4 thế cờ bắt buộc phải giải đúng chiếu hết (từ Thẻ 7), kèm yêu cầu chuẩn hóa hành vi báo điểm `mate` của engine.

---

## 1. Danh Sách 4 Thế Cờ Có Mate

| STT | Bên đi trước (`stm`) | Kết quả bắt buộc | Chuỗi LPPN |
| :---: | :---: | :--- | :--- |
| **1** | `x` (Xanh) | **Mate cho Xanh** | `lppn1 1B2B26/2S2S2V21T21P2/2B2B2B2B21B21/6b02/3B21P23/9/L24b0b0b0b0/3t0x11B11x0/8v0 x -/- TKKXBBB/TSSKKXLB 119` |
| **2** | `c` (Cam) | **Mate cho Cam** | `lppn1 2S2T21x21K3X2/2P2V21t33/2B2B2B21B2B2B2/2B22S21P21/1B27/1l02b04/K11b0b0b0b01b0b0/2T12v03/3B11s12x0 c -/- TKB/SKXLB 94` |
| **3** | `x` (Xanh) | **Mate cho Xanh** | `lppn1 1B2b11V21B22/2S01K01S12/2B2B2B2B2B2B21/2B31B24/9/5b0b0b01/3b0b01s01b0/3t32p02/4[b0k3]t0v0k0x0 x -/- SXXXLL/TTKP 81` |
| **4** | `c` (Cam) | **Mate cho Cam** | `lppn1 1K27/V21P2x35/B25B22/2T2B21B21B21/7T21/5b0b02/2b0b0b01b0X31/2s3t3b01t12/4k01v01s0 c -/- SSKKXLLPBBBB/XBB 94` |

---

## 2. Yêu Cầu Chuẩn Hóa Hành Vi Tìm & Báo `Mate`

1. **Đọc đúng khoảng cách `Mate in N`:**
   - Phải nhận diện được thế có chiếu hết ép buộc (cả phía tấn công `mate +N` lẫn phía phòng thủ `mate -N`).
2. **Nhất quán giữa lượt tấn công (số lẻ) và lượt phòng thủ (số chẵn):**
   - Nếu thế gốc là `mate +N` (N lẻ, ví dụ `mate 23`) và bên tấn công đi đúng nước tối ưu, thì ở lượt bên bị chiếu hết ngay sau đó, **mọi biến phòng thủ hợp lệ** (và PV chính) đều phải báo **`mate -(N-1)`** (số chẵn, ví dụ `mate -22`), không được tụt về điểm `cp` thường.
   - Bên bị chiếu hết phải **ưu tiên nước phòng thủ kéo dài nhất** (chọn `mate -22` thay vì tự sát `mate -4` hay `mate -2`).
3. **Giảm dần đều theo từng nước đi đúng:**
   - Khi bên tấn công tiếp tục đi đúng, điểm số ở các nước kế tiếp phải giữ nguyên trạng thái `mate` và giảm dần đều số ply (`23 -> -22 -> 21 -> ... -> 1`), không bị đứt quãng hay nhảy sai khoảng cách khi chưa bị phá thế.
