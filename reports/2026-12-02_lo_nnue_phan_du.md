# Lô 2026-12-02 — NNUE phần dư (Kijin_v2-0, Kijin_v2-1)

Phiên chạy nặng: 03:05 → 15:05 (12 giờ, người dùng cho phép), ≤ 10 luồng + GPU. Mục tiêu: thắng `Homei_v4-9` (xem `goal_v4-9_prompt.md`).

## 1. Kết quả chính
Trận thử 40 ván @150 ms, 4 luồng, Hash 256, `ladder.txt`, Homei `OwnBook=1`, không NNUE:

| Bản | Nội dung | Thắng–Hòa–Thua | Elo vs v4-9 (CI 95 %) |
| :--- | :--- | :---: | :--- |
| v1-8 (đầu lô) | HCE 101 | 9–0–31 | −215 |
| dev_r1 | + thời gian + NNUE phần dư r1 | 10–1–29 | −180 |
| **Kijin_v2-0** (dev_v2r2) | + threat_drop + HCE 122 + mạng r2 | 16–0–24 | −70 [−193, +36] |
| **Kijin_v2-1** (dev_v2r3) | mạng r3 (1,94 triệu thế) | **18–1–21** | **−26 [−139, +81]** |
| dev_v2r4p | exe PGO + mạng r4 (2,47 triệu thế) | 14–1–25 | −98 [−224, +7] → **không giữ** |

Bản tốt nhất: **`release/Kijin_v2-1/`** (đã thêm vào `Engineimproving.md`, ~3061). Chưa đạt > 60 % ở 40 ván nên chưa mở rộng 3 mức thời gian.

## 2. Cổng SPRT (150 ms, 1 luồng, Hash 64, `ladder.txt`)
| Thay đổi | Kết quả | Quyết định |
| :--- | :--- | :--- |
| NNUE thuần g01 vs HCE | 1–19 | bỏ (`oldreport/rejected.md`) |
| Quản lý thời gian (dùng hết movetime/byoyomi) | 29–28 (57 ván) | giữ (trung tính ở 1 luồng, sửa lãng phí ~30 % thời gian ở 4 luồng) |
| r1 phần dư vs HCE | 15–5 | giữ |
| threat_drop (không cắt nước thả đe dọa) | 89–65 (+55, LOS 0,973) | giữ |
| HCE 122 (an toàn Vương theo quân trong tay) | 15–5 | giữ |
| r2 vs HCE 122 | 15–5 | giữ |
| r3 vs r2 | 15–5 | giữ |
| PGO + r4 vs r3 | 107–93 (+24, LOS 0,84, 200 ván) | chưa kết luận; trận thử vs v4-9 kém hơn → không giữ |

## 3. Bài học
- Mạng thuần học thuộc dữ liệu ít; **mạng phần dư (eval = HCE + mạng)**, đầu ra khởi tạo 0, ổn định hơn nhiều.
- Chỉ train trên dữ liệu do bản engine hiện tại sinh (nhãn cũ lệch với HCE mới).
- **Cổng dừng sớm ở 20 ván quá nhiễu**: bốn cổng liên tiếp đều dừng ở 15–5 (LOS 0,987 vừa vượt 0,97). Vòng r4 cho thấy cải thiện thật nhỏ hơn nhiều. Lô sau: đặt tối thiểu ≥ 100 ván trước khi cho dừng sớm, hoặc dùng SPRT thật (elo0 = 0, elo1 = 10).
- Trận thử 40 ván có CI ±110 Elo: −26 (r3) và −98 (r4) chưa khác nhau có ý nghĩa. Muốn chọn giữa hai mạng cần trận dài hơn.
- PGO: cùng số nút bench, nps +16–20 %; chưa gate riêng.

## 4. Dữ liệu và mạng
- Self-play (`tools/gensfen.py --extra "open_limit=300 adj=2500"`, 25k nút): gen2a 316k (v1-8), gen2b 958k (dev_r1), gen2c 708k (v2-0), gen2d ~65k (v2-0), gen2e 459k (v2-1), gen2f ~470k (v2-1, chưa dùng).
- Mạng: `networks/kijin_nn_r2.nn`, `kijin_nn_r3.nn` (dùng trong v2-1), `kijin_nn_r4.nn`. Parity C++/Python khớp 100 % cho cả ba.
- Đĩa Kijin ≈ 2,7 GB.

## 5. Bước tiếp theo
1. Sửa cổng: tối thiểu 100 ván, hoặc SPRT thật; gate lại PGO riêng (chỉ tốc độ) và r4 vs r3.
2. Thêm dữ liệu (gen2f + vòng mới) rồi thử mạng rộng hơn (FT 512) hoặc king bucket khi > 3 triệu thế.
3. Lưới mate bằng thả quân chiếu 7–10 nước vẫn là kiểu thua chính (`2026-12-02_loss_analysis_v1-8.md`): df-pn đe dọa ở gốc dạng rẻ.
4. Sách khai cuộc riêng của Kijin.
5. `kijin-rules-auditor` trước khi phát hành chính thức (core.cpp đổi `targets_of`).
