# KIJIN — HỒ SƠ ENGINE & QUY TRÌNH CHINH PHỤC HOMEI

- **Thư mục gốc:** `E:\all-code\Code1\CLP_engine\Kijin` · **GitHub:** *(chờ người dùng tạo repo công khai)* · **Giấy phép:** GPL-3.0
- **Đối thủ cuối (cập nhật 2026-11-30):** `Homei_v4-9.exe` (**không có file NNUE** — người dùng xác nhận 2026-11-30; chạy mặc định) (hộp đen, chỉ dùng exe). Trước đó là `Homei_v4-6_nnue.exe`, nay là mốc 4.
- **Khởi tạo:** `2026-11-28` · **Ngôn ngữ:** C++20 (engine) · Python 3.12 + PyTorch (công cụ, huấn luyện)

---

## 1. Mục tiêu & điều kiện chiến thắng (người dùng chốt 2026-12-02, `reports/goal_v4-9_prompt.md`)

| Hạng mục | Giá trị |
| :--- | :--- |
| Đối thủ duy nhất | `Homei_v4-9.exe`, `OwnBook=1`, **không NNUE** (xác nhận lại 2026-12-02). Bỏ mục tiêu v4-6 / 80 % / 500 ván và các mốc 1–4 |
| Trận quyết định | **200 ván mỗi mức**: `150 ms/nước` · `6 s + 0.4 s byoyomi` · `1 s/nước` |
| Điều kiện thắng | ≥ 1 mức có tỉ lệ **> 60 %** (≥ 121/200, hòa nửa ván) **và** cả 3 mức ≥ 50 % |
| Trận thử | 40 ván ở 150 ms; > 60 % mới mở rộng lên 3 mức |
| Cấu hình | Cả hai **4 luồng**, **Hash 256 MB**; Kijin dùng sách riêng (khác Homei); 1 ván một lúc |
| Khai cuộc | Startpos + thế cân bằng Kijin tự sinh + thế HvH người thật; 2 ván đổi màu mỗi thế |
| Bế tắc | 5 vòng liên tiếp không tăng Elo → dừng, hỏi người dùng |
| Quyền chạy | Việc nặng chỉ khi người dùng nhắn rõ, trong giới hạn thời gian họ nêu; ≤ 10 luồng + GPU; ≤ 40 GB |

Đã kiểm chứng Homei nhận đồng hồ byoyomi (`tools/probe_engine.py`, 2026-11-28): thế đầu (sách tắt) `movetime 150` → 138 ms, `movetime 1000` → 989 ms, `6 s + 0.4 s` → 536 ms, chỉ byoyomi `0.4 s` → 328 ms.

## 2. Chiến lược kỹ thuật

Kijin xây từ đầu, không dựa vào Homei hay Ryuugin. Đòn bẩy chính theo thứ tự:
1. **Lõi luật nhanh và đúng tuyệt đối** — bitboard 81 ô, chồng quân, hash Zobrist tăng dần, make/unmake; đối chiếu perft với hai trọng tài độc lập.
2. **Search kiểu YaneuraOu/Stockfish hiện đại**, thích ứng CLP: thả quân 4 hướng (hệ số nhánh lớn), Đội, lặp 3 = thua cho bên tạo lặp (vũ khí ép lặp), PAT; mate search sớm (thả quân khiến sát cục nhiều).
3. **NNUE tự huấn luyện trên dữ liệu lớn** — sinh self-play bằng chính Kijin (10 luồng mỗi ngày làm việc), nhiều thế hệ, nhãn sâu dần; đặc trưng thiết kế riêng cho chồng quân / hướng / tay.
4. **Tinh chỉnh SPSA** tham số search, **quản lý thời gian** riêng cho movetime và byoyomi, **Lazy SMP 4 luồng**.
5. **Chuẩn bị riêng cho Homei** (chỉ qua exe): phân tích ván thua, đưa thế từ trận với Homei vào dữ liệu train, sách khai cuộc chống Homei.

## 3. Quy trình (cập nhật 2026-11-30)

**Kế hoạch tuần 1 (mốc 1 — vượt Homei v3-2) — XONG 2026-11-30**, báo cáo [reports/2026-11-30_tuan1.md](reports/2026-11-30_tuan1.md); theo bước B1–B16, với agent, mô hình, nỗ lực, thời gian dự kiến và prompt đầy đủ, xem [reports/plan_tuan1_buoc.md](reports/plan_tuan1_buoc.md). Mỗi bước gate hoặc bậc thang chạy máy đều cần bạn duyệt trước.

**Nguyên tắc vận hành:** không còn lịch tự động (tác vụ `kijin-daily-run` đã tắt). Mọi việc nặng (self-play, bậc thang, SPRT, huấn luyện, trận dài) chỉ chạy khi người dùng yêu cầu trực tiếp. Việc nhẹ (đọc, viết code, build, perft, audit luật) làm được bất cứ lúc nào. Khung giờ `tools/window.py` vẫn là trần an toàn khi chạy việc nặng: thứ 2–6, 00:01–18:00; tối đa 10 luồng + GPU; ≤ 40 GB.

**Vòng lặp mỗi thay đổi (1 thay đổi = 1 lần kiểm định):**
1. Viết thay đổi trong `Kijinengine/engine/`, ghi lý do và kỳ vọng vào `reports/`.
2. `kijin-build` → `Kijinengine/build/build-clang` (và `build-msvc` khi phát hành).
3. Thay đổi chạm luật (movegen, make/unmake, hash, lặp, chiếu, thả quân) → `kijin-rules-auditor`: `tools/audit_rules.py --cpp Kijinengine/build/build-ref/clp_core_check.exe` PASS trước khi gate.
4. `kijin-gate`: SPRT với bản trước, 150 ms, 1 luồng, khai cuộc `data/openings/ladder.txt`. Giữ nếu H1; bỏ nếu H0 và ghi vào `reports/rejected.md`.
5. Cập nhật `Kijin.md` (bảng phiên bản, hàng đợi), commit cục bộ.

**Lộ trình 5 mốc của người dùng** (mốc 5 thêm 2026-11-30) (chi tiết kỹ thuật trong `reports/2026-11-28_research_summary.md`, mục 2):
- **Mốc 1 — vượt Homei v3-2** (hiện: 99–101, chưa qua). Ưu tiên: mate1ply rẻ (Bonanza trước, rồi bảng cover của Gikou); lọc root bằng qsearch; mối đe dọa chiếu hết qua null-move; không prune khi best là bị mate; SEE đúng cho chồng quân; continuation history; thưởng quân trong tay theo loại; an toàn Vương 8 ô; fit sigmoid K và tune HCE bằng elmo loss trên `data/selfplay/gen0`.
- **Mốc 2 — vượt Homei v4-1.** Pruning nông đầy đủ; LMR 1/1024 ply với chặn `moveCount`; correction history; singular extension + multi-cut, sau đó SPRT bỏ check extension; TT cụm + bit pv; qsearch kiểu YaneuraOu; lặp đúng luật (bloom filter, ±superior); quản lý thời gian cho 6 s + 0.4 s; Lazy SMP chia sẻ history.
- **Mốc 3 — vượt Homei v4-4 (không cần NNUE).** mate3 kiểu Gikou; ProbCut; aspiration mới; HCE Lv1→Lv9 của YaneuraOu; tune lớn bằng elmo loss + SPSA; sách khai cuộc prelude 72×72 và sách chống Homei.
- **Mốc 4 — vượt Homei v4-6_nnue (vượt bậc thang thường).** NNUE theo `reports/research/nnue_training.md` (15 king bucket theo đối xứng D4, FT 256×2 → 16 → 32 → 1, 8 layer stack); dữ liệu nhị phân 64 byte có nước tốt nhất; gen1 30–50 triệu thế; trộn nhãn kiểu dlshogi.
- **Mốc 5 — Homei_v4-9 (điều kiện thắng ở mục 1).** Trận quyết định 500 ván × 3 mức, ≥ 400 thắng mỗi mức.

Khi qua mỗi mốc: cập nhật Elo của Kijin vào `CLP_engine_manager/Engineimproving.md` và bản sao `CLP_engine_manager/Kijin.md` (cạnh `Homei.md`).

**Đo tiến độ:** bậc thang `tools/ladder.py` đúng thứ tự `v1 → v2 → v3 → v3-2 → v3-3 → v4 → v4-1 → v4-2 → v4-3 → v4-4 → v4-5 → v4-6_nnue → v4-9`. Vượt một bậc khi > 55 % và LOS ≥ 95 %, hoặc ≥ 80 % sau 60 ván. Số ván thắng do Homei hết giờ được ghi riêng, không tính là thắng trên bàn cờ. Điều kiện thắng cuối: `kijin-ladder` mode `decisive` (500 ván × 3 mức, ≥ 400 thắng mỗi mức); chỉ sang khi `check` đạt ≥ 85 % cả 3 mức.

**Trước mỗi lần chạy việc nặng do người dùng yêu cầu:** nêu rõ việc gì, số ván/thế, thời lượng ước tính, số luồng; chạy `tools/window.py status` để biết có trong khung giờ không (nếu ngoài khung thì hỏi lại người dùng có muốn chạy vượt khung không).

**Khi có kết quả:** báo người dùng bằng tiếng Việt: thắng/thua, số liệu SPRT, số ván hết giờ, bước tiếp theo. Chỉ báo "đạt mục tiêu" khi decisive đạt đủ 3 mức.

## 4. Bảng phiên bản

| Phiên bản | Ngày | Thay đổi chính | Compiler / NPS | Mạng |
| :--- | :--- | :--- | :--- | :--- |
| `Kijin_v1-0` | 2026-11-28 | Lõi luật + search v0 (PVS, TT, qsearch, NMP, LMR) + HCE vật chất/cơ động | clang-cl, ~1.0 Mnps bench | — |
| `Kijin_v1-1` | 2026-11-28 | Check extension, LMR log-log, LMP + futility, lọc `may_give_check`, an toàn Vương theo tay đối phương — gate vs v1-0: **25–12** (67.6%, LOS 0.98) | clang-cl | — |
| `Kijin_v1-2` | 2026-11-28 | Sinh nước theo giai đoạn (bàn + thả-có-thể-chiếu trước, thả yên tĩnh sau và bỏ hẳn khi bị cắt tỉa) — gate vs v1-1: **34–20** (63%, LOS 0.97) | clang-cl, ~0.6 Mnps | — |
| `Kijin_v1-4` | 2026-11-30 | mate1ply chính xác trong search (TT miss), lọc root bằng mate1ply; cảnh báo chiếu hết qua null-move; SEE chồng + continuation/capture history; HCE tuyến tính tune elmo loss trên gen0 — gate vs v1-2: **21–3** (24 ván, LOS 0.9999). (Các bản trung gian v1-3rc/v1-3f/v1-4rc không đạt, xem `reports/rejected.md`.) | clang-cl, ~0.45 Mnps trung cuộc | — |
| `Kijin_v1-5` | 2026-11-30 | HCE mở rộng 101 đặc trưng (bảng hàng theo loại quân, hướng quân xoay, quân quanh Vương, số loại quân tay), tune elmo loss trên gen0+gen1 (~1 M thế) — gate vs v1-4: **18–6** (24 ván, +191, LOS 0.993). (Đã thử và bỏ: B11 pruning/LMR, B13 correction history/singular.) | clang-cl, bench 5 ≈ 0.77 Mnps | — |
| `Kijin_v1-6`..`v1-8` | 2026-12-01 | P0-P6 (reports/2026-12-01_pre_nnue_plan.md): sua loi S0, thoi gian (B6 dat), PGO, qsearch TT, IIR, SMP skip, thang gia tri chung, EvalAcc tang dan, clpbin1. Do 150 ms, 4 luong: v1-6 -90/-114/-125, v1-7 -120/-120/-191, v1-8 -84/-35/(chua do) Elo vs v4-6/v4-5/v4-9 (mau 20-100 van, CI +-100) | clang-cl PGO ~0.95 Mnps | - |
| `Kijin_v1-9` (dfpn, tat mac dinh) | 2026-12-01 | df-pn mate o goc (dfpn.cpp, DfpnPct=0). Gate vs v1-8: 60-59-2; ban kiem chung phong thu 19-34-2 (bo). Xem rejected.md | - | - |
| `Kijin_v2-0` | 2026-12-02 | NNUE phần dư (eval = HCE + mạng `kijin_nn_r2.nn`, 6736→256×2→32→32→1, AVX2, tăng dần theo MoveDelta) + HCE 122 đặc trưng (an toàn Vương theo tay) + giữ nước thả đe dọa + dùng hết movetime/byoyomi. Gate: r1 vs HCE 15–5, threat_drop 89–65, HCE122 15–5, r2 vs HCE122 15–5. **vs Homei_v4-9 @150 ms 4T: 16–24 (−70)** (v1-8: 9–31) | clang-cl (chưa PGO), ~0.4–0.6 Mnps | `kijin_nn_r2.nn` |
| `Kijin_v2-1` | 2026-12-02 | Như v2-0, thay mạng bằng `kijin_nn_r3.nn` (train trên gen2a+gen2b+gen2c ≈ 1,94 triệu thế; val −61 % so với HCE). Gate r3 vs r2 15–5 (+191). **vs Homei_v4-9 @150 ms 4T: 18–21–1 (−26)** | clang-cl (chưa PGO) | `kijin_nn_r3.nn` |

## 4b. Mốc người dùng đặt (2026-11-28)
Năm mốc phải vượt theo thứ tự: **(1) Homei_v3-2 → (2) Homei_v4-1 → (3) Homei_v4-4 → (4) Homei_v4-6_nnue → (5) Homei_v4-9** (mốc 5 = điều kiện thắng ở mục 1; thêm 2026-11-30). Mỗi mốc vượt bằng cổng ladder (`tools/ladder.py`: > 55 % và LOS ≥ 95 %, hoặc ≥ 80 % sau 60 ván), đo ở 150 ms, 1 luồng. Trạng thái (2026-11-30): **đã qua mốc 1** (`Kijin_v1-4` vs Homei v3-2: 19–6); qua thêm v3-3 và v4 (`Kijin_v1-5`: 29–15); **qua mốc 2 (Homei v4-1) ở 4 luồng** (33–19 ở 150 ms, 15–5 ở 1 s, 20–0 ở byoyomi; ở 1 luồng vẫn thua 9–19, nên từ nay mọi bậc thang đo ở 4 luồng, Hash 256 như điều kiện đích). Qua thêm v4-2 (57–38). Dừng ở v4-3 để điều chỉnh plan; báo cáo `reports/2026-11-30_lo2_G0.md`.

## 5. Bậc thang Homei (150 ms, 1 luồng, Hash 64)

| Bậc | Kết quả tốt nhất | Phiên bản Kijin | Ngày |
| :--- | :--- | :--- | :--- |
| **v3-2 (mốc 1) — QUA** | 19–6 (+200, LOS 0.995; Homei hết giờ 3) | `Kijin_v1-4` | 2026-11-30 |
| v3-3 — qua | 19–4–1 (+255, LOS 0.999; Homei hết giờ 3) | `Kijin_v1-4` | 2026-11-30 |
| v4 — qua | 29–15 (+115, LOS 0.98; 0 hết giờ) (v1-4: 33–48) | `Kijin_v1-5` | 2026-11-30 |
| v4-1 (mốc 2) — **qua ở 4 luồng** | 4 luồng, Hash 256: 150 ms 33–19 (+96, LOS 0.974), 1 s 15–5 (LOS 0.987), 6 s+0.4 s 20–0 (Homei hết giờ 2). 1 luồng: 9–19 (−130) | `Kijin_v1-5` | 2026-11-30 |
| v4-2 — **qua (4 luồng)** | 57–38 (95 ván, +70, LOS 0.974; 0 hết giờ) | `Kijin_v1-5` | 2026-11-30 |
| v4-6_nnue (mốc 4) — chưa qua, gần ngang | 4 luồng, 150 ms: 28–32 (60 ván, −23, LOS 0.30) | `Kijin_v1-5` | 2026-11-30 |
| **v4-9 (mốc 5)** — thua | 4 luồng, 150 ms: 4–16 (20 ván, −241, LOS 0.004, dừng sớm) | `Kijin_v1-5` | 2026-11-30 |
| v4-3 · v4-4 (mốc 3) · v4-5 | *(chưa đánh)* | — | — |

Elo ước tính `Kijin_v1-4` ≈ **2300** (mốc v3-2 = 2000, trung bình theo số ván 3 trận; 1 luồng, mẫu nhỏ) — đã ghi vào `CLP_engine_manager/Engineimproving.md`. Elo ước tính `Kijin_v1-5` ≈ **2550** (v4 ≈ 2407 +115 ở 1 luồng, v4-1 ≈ 2477 +96 ở 4 luồng; thô) — đã ghi `Engineimproving.md` (mốc 2).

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
