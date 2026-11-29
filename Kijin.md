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

## 3. Quy trình (cập nhật 2026-11-30)

**Kế hoạch 1 tuần (T2 30/11 → CN 06/12/2026), chờ người dùng duyệt từng lô việc nặng:**

Thực tế cần nói rõ trước: Kijin v1-2 hiện ngang Homei v3 (qua v3, chưa qua v3-2). Homei_v4-6_nnue cách khoảng 900 Elo theo bảng ước tính, không thể vượt trong 1 tuần bằng HCE. Tuần này mục tiêu là **vượt Homei v3-2 (mốc 1)** và đo được tiến độ mốc 2. Vượt v4-6 cần NNUE và nhiều ngày dữ liệu, nằm ở tuần sau.

Ngân sách máy: việc nặng chỉ trong khung T2–T6, 00:01–18:00 (tối đa ~90 giờ máy/tuần, 10 luồng + GPU). Cuối tuần chỉ làm việc nhẹ trừ khi bạn duyệt vượt khung.

| Ngày | Việc nhẹ (code, audit) | Việc nặng (cần duyệt lô) | Đầu ra |
| :--- | :--- | :--- | :--- |
| T2 30/11 | mate1ply rẻ (Bonanza trước); lọc root bằng qsearch; null-move mate threat | gate v1-3 vs v1-2 (SPRT, 150 ms) | `Kijin_v1-3` nếu H1 |
| T3 01/12 | SEE đúng cho chồng; continuation history (ply −1/−2/−4/−6, có hướng) | gate v1-4 vs v1-3; bậc thang từ v3-2 | kết quả v3-2 |
| T4 02/12 | fit sigmoid K trên `data/selfplay/gen0` (Texel); elmo-tune HCE nhỏ | gate HCE đã tune | `Kijin_v1-5` nếu H1 |
| T5 03/12 | pruning nông (LMP, history, futility, SEE quiet) + LMR 1/1024 có chặn `moveCount` | gate; bậc thang lại v3-2 | báo cáo tuần, quyết định mốc 1 |
| T6 04/12 | correction history; singular extension | gate; nếu đã qua v3-2: bậc thang v3-3 → v4 | cập nhật bảng bậc thang |
| T7–CN 05–06/12 | viết báo cáo, audit luật cuối, chuẩn bị tuần 2 | chỉ khi bạn duyệt vượt khung | `reports/2026-12-06_tuan1.md` |

Điều kiện chuyển: mỗi ngày sau khi chạy, mình báo ngay kết quả SPRT và bậc thang (đã trừ ván Homei hết giờ). Bản nào không qua H1 bị bỏ và ghi vào `reports/rejected.md`. Nếu T5 vẫn chưa qua v3-2, tuần 2 sẽ tập trung vào lượng giá, không mở rộng sang NNUE.

**Nguyên tắc vận hành:** không còn lịch tự động (tác vụ `kijin-daily-run` đã tắt). Mọi việc nặng (self-play, bậc thang, SPRT, huấn luyện, trận dài) chỉ chạy khi người dùng yêu cầu trực tiếp. Việc nhẹ (đọc, viết code, build, perft, audit luật) làm được bất cứ lúc nào. Khung giờ `tools/window.py` vẫn là trần an toàn khi chạy việc nặng: thứ 2–6, 00:01–18:00; tối đa 10 luồng + GPU; ≤ 40 GB.

**Vòng lặp mỗi thay đổi (1 thay đổi = 1 lần kiểm định):**
1. Viết thay đổi trong `engine/`, ghi lý do và kỳ vọng vào `reports/`.
2. `kijin-build` → `build-clang` (và `build-msvc` khi phát hành).
3. Thay đổi chạm luật (movegen, make/unmake, hash, lặp, chiếu, thả quân) → `kijin-rules-auditor`: `tools/audit_rules.py --cpp build-ref/clp_core_check.exe` PASS trước khi gate.
4. `kijin-gate`: SPRT với bản trước, 150 ms, 1 luồng, khai cuộc `data/openings/ladder.txt`. Giữ nếu H1; bỏ nếu H0 và ghi vào `reports/rejected.md`.
5. Cập nhật `Kijin.md` (bảng phiên bản, hàng đợi), commit cục bộ.

**Lộ trình 4 mốc của người dùng** (chi tiết kỹ thuật trong `reports/2026-11-28_research_summary.md`, mục 2):
- **Mốc 1 — vượt Homei v3-2** (hiện: 99–101, chưa qua). Ưu tiên: mate1ply rẻ (Bonanza trước, rồi bảng cover của Gikou); lọc root bằng qsearch; mối đe dọa chiếu hết qua null-move; không prune khi best là bị mate; SEE đúng cho chồng quân; continuation history; thưởng quân trong tay theo loại; an toàn Vương 8 ô; fit sigmoid K và tune HCE bằng elmo loss trên `data/selfplay/gen0`.
- **Mốc 2 — vượt Homei v4-1.** Pruning nông đầy đủ; LMR 1/1024 ply với chặn `moveCount`; correction history; singular extension + multi-cut, sau đó SPRT bỏ check extension; TT cụm + bit pv; qsearch kiểu YaneuraOu; lặp đúng luật (bloom filter, ±superior); quản lý thời gian cho 6 s + 0.4 s; Lazy SMP chia sẻ history.
- **Mốc 3 — vượt Homei v4-4 (không cần NNUE).** mate3 kiểu Gikou; ProbCut; aspiration mới; HCE Lv1→Lv9 của YaneuraOu; tune lớn bằng elmo loss + SPSA; sách khai cuộc prelude 72×72 và sách chống Homei.
- **Mốc 4 — vượt Homei v4-6_nnue (điều kiện thắng).** NNUE theo `reports/research/nnue_training.md` (15 king bucket theo đối xứng D4, FT 256×2 → 16 → 32 → 1, 8 layer stack); dữ liệu nhị phân 64 byte có nước tốt nhất; gen1 30–50 triệu thế; trộn nhãn kiểu dlshogi.

**Đo tiến độ:** bậc thang `tools/ladder.py` đúng thứ tự `v1 → v2 → v3 → v3-2 → v3-3 → v4 → v4-1 → v4-2 → v4-3 → v4-4 → v4-5 → v4-6_nnue`. Vượt một bậc khi > 55 % và LOS ≥ 95 %, hoặc ≥ 80 % sau 60 ván. Số ván thắng do Homei hết giờ được ghi riêng, không tính là thắng trên bàn cờ. Điều kiện thắng cuối: `kijin-ladder` mode `decisive` (500 ván × 3 mức, ≥ 400 thắng mỗi mức); chỉ sang khi `check` đạt ≥ 85 % cả 3 mức.

**Trước mỗi lần chạy việc nặng do người dùng yêu cầu:** nêu rõ việc gì, số ván/thế, thời lượng ước tính, số luồng; chạy `tools/window.py status` để biết có trong khung giờ không (nếu ngoài khung thì hỏi lại người dùng có muốn chạy vượt khung không).

**Khi có kết quả:** báo người dùng bằng tiếng Việt: thắng/thua, số liệu SPRT, số ván hết giờ, bước tiếp theo. Chỉ báo "đạt mục tiêu" khi decisive đạt đủ 3 mức.

## 4. Bảng phiên bản

| Phiên bản | Ngày | Thay đổi chính | Compiler / NPS | Mạng |
| :--- | :--- | :--- | :--- | :--- |
| `Kijin_v1-0` | 2026-11-28 | Lõi luật + search v0 (PVS, TT, qsearch, NMP, LMR) + HCE vật chất/cơ động | clang-cl, ~1.0 Mnps bench | — |
| `Kijin_v1-1` | 2026-11-28 | Check extension, LMR log-log, LMP + futility, lọc `may_give_check`, an toàn Vương theo tay đối phương — gate vs v1-0: **25–12** (67.6%, LOS 0.98) | clang-cl | — |
| `Kijin_v1-2` | 2026-11-28 | Sinh nước theo giai đoạn (bàn + thả-có-thể-chiếu trước, thả yên tĩnh sau và bỏ hẳn khi bị cắt tỉa) — gate vs v1-1: **34–20** (63%, LOS 0.97) | clang-cl, ~0.6 Mnps | — |

## 4b. Mốc người dùng đặt (2026-11-28)
Bốn mốc phải vượt theo thứ tự: **(1) Homei_v3-2 → (2) Homei_v4-1 → (3) Homei_v4-4 → (4) Homei_v4-6_nnue** (mốc cuối = điều kiện thắng ở mục 1). Mỗi mốc vượt bằng cổng ladder (`tools/ladder.py`: > 55 % và LOS ≥ 95 %, hoặc ≥ 80 % sau 60 ván), đo ở 150 ms, 1 luồng. Trạng thái: chưa vượt mốc nào; bản hiện tại `Kijin_v1-2` đang ở mức Homei v2.

## 5. Bậc thang Homei (150 ms, 4 luồng, Hash 256)

| Bậc | Kết quả tốt nhất | Phiên bản Kijin | Ngày |
| :--- | :--- | :--- | :--- |
| v1 · v2 · v3 · v3-2 · v3-3 · v4 · v4-3 · v4-4 · v4-5 · **v4-6_nnue** | *(chưa đánh)* | — | — |

## 6. Trạng thái hiện tại
- `2026-11-28`: P0 xong — cấu trúc thư mục, git, 6 agent, 6 skill, trọng tài tham chiếu (`ref/gui`, `ref/cpp-CLP`), 20 exe Homei trong `opponents/`, repo tham khảo `external/Stockfish`, `external/nnue-pytorch`, công cụ `tools/window.py`, `tools/probe_engine.py`. Tác vụ định kỳ `kijin-daily-run` (thứ 2–6, ~00:05–00:17).
- `2026-11-28`: **P1 phần lớn xong.**
  - Lõi luật C++20 (`engine/src/core.*`): bitboard 81 ô, chồng quân ≤ 38, hash Zobrist tăng dần (khóa = 81 chồng quân + reserve + prisoners + lượt), make/unmake, sinh nước single/team/rotate/drop/tiền trận, chiếu, LPPN. Perft startpos `18 / 324 / 2 916 / 26 244`.
  - `tools/audit_rules.py`: đối chiếu tập nước hợp lệ + chiếu + thế con với trọng tài GUI. 204 thế (4 mate + 200 ngẫu nhiên, 44 502 nước, 1 222 thế con): **0 lệch**. Bộ lớn (5 000 thế ngẫu nhiên + toàn bộ 238 ván HvH): **22 788 thế, 7,5 triệu nước, 105 956 thế con — 0 lệch, PASS**.
  - Luật lặp: GUI áp dụng **Điều 4** (bên tạo lặp lần 3 thua nếu còn nước khác) và **Điều 5 / Thiên Nhật Hòa** (mọi nước hợp lệ đều tạo lặp lần 3 → hòa). Search Kijin cài đúng cả hai.
  - Giao thức `clp 1` (`protocol.cpp`), search v0 (`search.cpp`: ID + PVS + aspiration, TT, qsearch bắt quân, NMP, LMR, killer/history, lượng giá vật chất + tay + cơ động + an toàn Vương), quản lý thời gian movetime + byoyomi. Chưa có đa luồng (Threads được nhận nhưng chạy 1 luồng).
  - `tools/match.py`: trọng tài trận đấu (GUI referee, timeout/illegal/crash = thua, dung sai 100 ms, hòa ở 600 ply, cặp đổi màu, LPGF + `summary.json`, tôn trọng khung giờ). Trận thử 2 ván vs Homei v1 @150 ms: 1–1, 0 timeout / illegal.

  - Đã thêm: trọng tài thứ hai cpp-CLP trong `audit_rules.py --cpp` (304 thế, 0 lệch); **Lazy SMP** với TT dùng chung không khóa (4 luồng: 150 ms → 121 ms, 1 s → 986 ms, 6 s + 0.4 s → 298 ms nước đầu); stack luồng 64 MB. Bench 5 ≈ 1.0 Mnps (1 luồng). Trận thử 4 luồng vs Homei v1: 2–0 (cả hai ván Homei v1 hết giờ: 512 ms và 296 ms > 150 ms — bản cũ quản lý thời gian kém, kết quả bậc thấp sẽ bị ảnh hưởng bởi timeout của Homei).

- `2026-11-28` (chiều, người dùng cho phép chạy nặng ~2 giờ ngoài khung giờ): bậc thang + 2 gate + phát hành v1-1, v1-2. Bậc thang @150 ms, 1 luồng, 5 ván song song, khai cuộc `data/openings/ladder.txt` (60 startpos + 228 thế HvH ply 8–16):
  - v1-0 vs Homei v1: 16–8 (12 thắng do Homei hết giờ) → trên bàn cờ thua.
  - v1-1 vs Homei v1: **qua** 18–7 (9 do timeout); vs Homei v2: 105–94–1 sau 200 ván (36 do timeout) → **chưa qua**.
  - v1-2: **qua Homei v2** (17–7) và **Homei v3** (19–5); vs **Homei v3-2 (mốc 1)**: 99–101 sau 200 ván (32 thắng do Homei hết giờ) → **chưa qua**.
  - Self-play gen0 (`tools/gensfen.py`, v1-2, 20 000 nút/nước, 10 tiến trình, ~52 phút): **669 988 thế** (87 MB) trong `data/selfplay/gen0`.
  - Nghiên cứu: 8 subagent đọc YaneuraOu (search; eval/learn/book/mate), Stockfish, nnue-pytorch, Fairy-Stockfish, Apery/elmo, Gikou/Bonanza, Pikafish/dlshogi → `reports/research/*.md`, tổng hợp ở `reports/2026-11-28_research_summary.md`.
  - Các bản Homei đời 1–2 hay vượt giờ ở 150 ms (tới 2 s); kết quả các bậc này phải đọc cùng số ván thắng "trên bàn".

### Hàng đợi
0. **Lộ trình chính theo 4 mốc: `reports/2026-11-28_research_summary.md` (mục 2, các bước 1→24).** Bắt đầu với gói an toàn trước thả quân (mate1ply, lọc root, null-move mate threat, SEE chồng, continuation history), mỗi bước một gate.
1. *(việc nặng, thứ 2)* Sinh dữ liệu self-play gen0 bằng `tools/gensfen.py --kijin release/Kijin_v1-2.exe --tag gen0 --procs 10 --nodes 20000` (định dạng `lppn|score|result`), dùng để Texel-tune HCE (`tools/texel_material.py` hiện chỉ có 17 588 thế → nhiễu) và làm gen0 cho NNUE.
1b. *(việc nhẹ)* Bộ sinh nước thoát chiếu riêng có thoát sớm → phát hiện chiếu hết 1 nước rẻ ở qsearch (xem `reports/rejected.md`).
2. *(việc nhẹ)* Mate search (mate-in-1/3 bằng thả quân chiếu, df-pn); check extension; SEE cho Đội; MoveOverhead riêng cho byoyomi (hiện 15 ms, nước byoyomi 0.4 s dùng 386 ms).
3. *(việc nặng, thứ 2)* Bậc thang từ `v1` @150 ms, 4 luồng, Hash 256 (`/kijin-ladder`), sau đó vòng gate SPRT cho từng cải tiến.
4. *(việc nặng)* Sinh dữ liệu self-play gen0 bằng HCE → NNUE gen1 (P3).
