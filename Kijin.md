# KIJIN — HỒ SƠ ENGINE & QUY TRÌNH CHINH PHỤC HOMEI

- **Thư mục gốc:** `E:\all-code\Code1\CLP_engine\Kijin` · **GitHub:** *(chờ người dùng tạo repo công khai)* · **Giấy phép:** GPL-3.0
- **Đối thủ:** `Homei_v4-6_nnue.exe` + `homei_v46_gen1.nn` (hộp đen, chỉ dùng exe)
- **Khởi tạo:** `2026-11-28` · **Ngôn ngữ:** C++20 (engine) · Python 3.12 + PyTorch (công cụ, huấn luyện)

---

## 1. Mục tiêu & điều kiện chiến thắng (đã chốt)

| Hạng mục | Giá trị |
| :--- | :--- |
| Ngưỡng thắng | **≥ 400 / 500 ván thắng** ở **cả 3** mức (≈ hơn Homei +240 Elo) |
| Mức thời gian | `150 ms/nước` · `6 s + 0.4 s byoyomi` · `1 s/nước` |
| Cấu hình | Cả hai **4 luồng**, **Hash 256 MB**; Homei `OwnBook=1` + NNUE; Kijin dùng sách riêng |
| Khai cuộc | Startpos + thế cân bằng Kijin tự sinh + thế HvH người thật; 2 ván đổi màu mỗi thế |
| Song song | **1 ván một lúc** |
| Khung giờ việc nặng | Thứ 2–6, 00:01 → 18:00 (dừng hẳn trước 20:00); không chạy cuối tuần; ≤ 10 luồng + GPU; ≤ 40 GB |

Đã kiểm chứng Homei nhận đồng hồ byoyomi (`tools/probe_engine.py`, 2026-11-28): thế đầu (sách tắt) `movetime 150` → 138 ms, `movetime 1000` → 989 ms, `6 s + 0.4 s` → 536 ms, chỉ byoyomi `0.4 s` → 328 ms.

## 2. Chiến lược kỹ thuật

Kijin xây từ đầu, không dựa vào Homei hay Ryuugin. Đòn bẩy chính theo thứ tự:
1. **Lõi luật nhanh và đúng tuyệt đối** — bitboard 81 ô, chồng quân, hash Zobrist tăng dần, make/unmake; đối chiếu perft với hai trọng tài độc lập.
2. **Search kiểu YaneuraOu/Stockfish hiện đại**, thích ứng CLP: thả quân 4 hướng (hệ số nhánh lớn), Đội, lặp 3 = thua cho bên tạo lặp (vũ khí ép lặp), PAT; mate search sớm (thả quân khiến sát cục nhiều).
3. **NNUE tự huấn luyện trên dữ liệu lớn** — sinh self-play bằng chính Kijin (10 luồng mỗi ngày làm việc), nhiều thế hệ, nhãn sâu dần; đặc trưng thiết kế riêng cho chồng quân / hướng / tay.
4. **Tinh chỉnh SPSA** tham số search, **quản lý thời gian** riêng cho movetime và byoyomi, **Lazy SMP 4 luồng**.
5. **Chuẩn bị riêng cho Homei** (chỉ qua exe): phân tích ván thua, đưa thế từ trận với Homei vào dữ liệu train, sách khai cuộc chống Homei.

## 3. Quy trình (vòng lặp đến khi thắng)

```
P0 Khung (xong) ─► P1 Lõi luật ─► P2 Search + HCE ─► P3 NNUE ─► P4 Vòng cải tiến ─► P5 Trận quyết định
                                     │ bậc thang         │ bậc thang     ▲   │ bậc thang/kiểm tra      │
                                     └───────────────────┴───────────────┘   └──── chưa đạt ◄──────────┘
```

### P1 — Lõi luật (việc nhẹ, làm được cả cuối tuần)
1. `engine/`: biểu diễn thế cờ, sinh nước (single / team / rotate / drop / tiền trận), chiếu, hợp lệ, lặp 3, PAT, hash, make/unmake, LPPN, ký hiệu chuẩn.
2. Giao thức `clp 1` đầy đủ (state64, move64, info64, go movetime / clock / infinite, stop, setoption).
3. `kijin-rules-auditor`: perft so với `ref/gui` và `ref/cpp-CLP`, phát lại 238 ván HvH, hash/undo, giao thức. Phải PASS 100%.
4. `tools/match.py` (trọng tài, LPGF, SPRT pentanomial, tạm dừng/chạy tiếp, tôn trọng khung giờ) + bộ khai cuộc 3 hạng mục.

### P2 — Search + lượng giá thủ công (HCE) → `Kijin_v1-0`
1. Alpha-beta PVS, iterative deepening, aspiration, TT, qsearch, move ordering (TT / bắt quân SEE / killer / history / continuation history), LMR, NMP, futility, razoring, singular extension, ProbCut, mate-in-N và df-pn, Lazy SMP, quản lý thời gian.
2. HCE: vật chất + giá trị quân trong tay, an toàn Vương, cơ động, Đội, giai đoạn tiền trận.
3. Mỗi kỹ thuật qua `/kijin-gate`. Khi ổn định → `/kijin-ladder` từ `v1` (lô đầu tiên vào **thứ 2**).

### P3 — NNUE thế hệ 1..N
1. `/kijin-train`: sinh dữ liệu bằng Kijin HCE → mạng gen1 → gate → sinh lại bằng Kijin NNUE → gen2 … (mỗi thế hệ lớn hơn và sâu hơn).
2. Thử kiến trúc (độ rộng FT, king bucket, layer stack theo tay/giai đoạn).
3. Sau mỗi thế hệ đạt gate → `/kijin-ladder` từ bậc cao nhất đã qua.

### P4 — Vòng cải tiến (lặp)
Mỗi vòng: chọn hạng mục (đề xuất của `kijin-researcher`, kết quả của `kijin-loss-analyst`) → cài đặt → build → audit (nếu chạm luật) → gate → giữ / bỏ. Khi tới bậc `v4-6_nnue`: `/kijin-ladder --mode check` (100 ván × 3 mức). Chỉ sang P5 khi **cả 3 mức ≥ 85%**.

### P5 — Trận quyết định (~35 giờ máy, ~2–3 ngày làm việc)
500 ván × 3 mức, 1 ván một lúc. Đạt cả 3 → **báo người dùng**. Không đạt → phân tích ván thua → P4.

### Nhịp hằng ngày
- **Thứ 2–6, 00:05**: phiên Kijin được đánh thức theo lịch → kiểm tra `tools/window.py` → chạy hàng đợi việc nặng (self-play / train / SPSA / gate / bậc thang) tới 18:00 → song song làm việc nhẹ (code, phân tích).
- **18:00–20:00**: hoàn tất đơn vị đang dở, viết báo cáo lô. **20:00 → 00:01 và cuối tuần**: chỉ việc nhẹ.

## 4. Bảng phiên bản

| Phiên bản | Ngày | Thay đổi chính | Compiler / NPS | Mạng |
| :--- | :--- | :--- | :--- | :--- |
| — | — | *(chưa phát hành)* | — | — |

## 5. Bậc thang Homei (150 ms, 4 luồng, Hash 256)

| Bậc | Kết quả tốt nhất | Phiên bản Kijin | Ngày |
| :--- | :--- | :--- | :--- |
| v1 · v2 · v3 · v3-2 · v3-3 · v4 · v4-3 · v4-4 · v4-5 · **v4-6_nnue** | *(chưa đánh)* | — | — |

## 6. Trạng thái hiện tại
- `2026-11-28`: P0 xong — cấu trúc thư mục, git, 6 agent, 6 skill, trọng tài tham chiếu (`ref/gui`, `ref/cpp-CLP`), 20 exe Homei trong `opponents/`, repo tham khảo `external/Stockfish`, `external/nnue-pytorch`, công cụ `tools/window.py`, `tools/probe_engine.py`.
