# CHECKPOINT phiên 2026-12-02 (bắt đầu 03:05, dừng giữa chừng lúc 04:46 vì giới hạn 5 giờ của Claude)

Phiên sau: **đọc file này trước**, rồi tiếp tục vòng lặp trong `reports/goal_v4-9_prompt.md`.
Giới hạn chạy nặng người dùng cho phiên này: **12 giờ, tới 15:05 ngày 2026-12-02**. Sau 15:05 cần người dùng cho phép lại.

## 1. Quyết định người dùng chốt hôm nay
- Homei_v4-9 chạy **không NNUE** (OwnBook=1).
- Được **tự thêm dòng Elo của Kijin** vào `Engineimproving.md` (không xóa/sửa engine khác).
- **Bỏ mốc 1–4**, chỉ đo với v4-9. (Đã cập nhật CLAUDE.md, Kijin.md, memory.)

## 2. Kết quả đã có
| Việc | Kết quả | Ghi chú |
| :--- | :--- | :--- |
| Baseline `Kijin_v1-8` vs v4-9, 40 ván, 150 ms, 4 luồng | **9–31** (−215, CI −390…−104) | `games/base40_v1-8_vs_v4-9_150` |
| Phân tích ván thua | `reports/2026-12-02_loss_analysis_v1-8.md` | thua vì chân trời thả quân + an toàn Vương; 30 % thời gian bỏ phí |
| NNUE v1 thuần (mạng `kijin_nn_g01_l100.nn`) vs HCE | **1–19** → BỎ | học thuộc 1 M thế gen0/1, kém HCE ở thế lạ |
| Sửa thời gian (dùng hết movetime/byoyomi + SMP ưu tiên mate của luồng phụ) `dev_tm` vs `dev_nnoff` | 29–28 sau 57 ván (dừng) → **GIỮ** | trung tính ở 1 luồng; movetime 150 dùng 137 ms thay vì 103 ms |
| **NNUE phần dư v1r** (eval = HCE + mạng) `dev_r1` (+`kijin_nn_r1.nn`) vs `dev_r` | **15–5** (+191, LOS 0.987) → **GIỮ** | mạng train trên 99 k thế gen2a_A, val gen2a_B |
| `dev_r1` vs v4-9, 40 ván, 150 ms, 4 luồng | **10–29–1** (−180, CI −333…−73) | `games/try40_r1_vs_v4-9_150`; tiến bộ nhỏ so với −215 |
| Độ sâu (thế đầu, 4 luồng) | Homei d8 @150 ms, d11 @1 s; Kijin d7 @150 ms, d11 @1 s | khoảng cách chủ yếu là **chất lượng lượng giá** |

## 2b. Cập nhật 04:54
- **Gate `dev_ks` vs `dev_dt`: 15–5 (+191, LOS ≥ 0.97) → GIỮ HCE 122 đặc trưng.** Phải dump lại dữ liệu bằng exe có HCE mới (build từ cây nguồn hiện tại, ví dụ `Kijinengine/build/build-ks` hoặc build lại `build-clang`) rồi train lại mạng phần dư (r2) trên HCE mới; mạng r1 KHÔNG dùng được với HCE mới.
- **Gate `dev_dt1` vs `dev_r1`: 89–65 sau 154 ván (+55, LOS 0.973) → GIỮ threat_drop** (05:37).
- Cả 3 thay đổi (thời gian, threat_drop, HCE 122) đều đang trong cây nguồn. Bản kế tiếp = cây nguồn hiện tại + mạng r2 train lại trên HCE mới. CPU lúc này chỉ còn gen2b (6 tiến trình) chạy.

## 3. Đang chạy lúc dừng (04:46) — kiểm tra khi quay lại
1. **gen2b** self-play bằng `release/gen_r1/Kijin.exe` (dev_r1 + mạng r1), 6 tiến trình, 25k nút, `--minutes 600` (tự dừng ~14:33). Log `reports/gen2b.log`, dữ liệu `data/selfplay/gen2b/` (04:46: 53 k thế). Tiếp tục/khởi động lại:
   `py -3.12 -I tools/gensfen.py --kijin release/gen_r1/Kijin.exe --tag gen2b --procs 6 --nodes 25000 --chunk 20 --minutes <phút> --light --extra "open_limit=300 adj=2500"`
2. **Gate `dev_dt1` vs `dev_r1`** (thay đổi: không cắt nước thả "đe dọa" — gần Vương địch / bắt đôi / đánh chồng ≥2; cùng mạng r1). 04:46: 30–27 sau 57 ván. Kết quả: `games/gate_dt1_vs_r1/summary.json`, log `reports/gate_dt1_vs_r1.log`.
3. **Gate `dev_ks` vs `dev_dt`** (HCE thêm 21 đặc trưng an toàn Vương theo quân trong tay, 101→122 đặc trưng, tune lại trên gen2a; val loss 0.6289→0.6190; số nút bench +30–40 %). Cả hai HCE-only. Log `reports/gate_ks_vs_dt.log`, kết quả `games/gate_ks_vs_dt/summary.json`.
   - **Lưu ý:** mạng phần dư r1 được train trên HCE cũ. Nếu giữ dev_ks thì phải **dump lại dữ liệu bằng exe dev_ks** (trường `hce` mới) và **train lại mạng**.

Gate dùng: `py -3.12 -I tools/match.py --a <new> --b <base> --tc 150 --games 200 --threads 1 --hash 64 --concurrency 1 --openings data/openings/ladder.txt --stop-los 0.03 --light --name <tên>` (giữ khi LOS ≥ 0.97, bỏ khi ≤ 0.03; khi hết giờ mà chưa rõ thì quyết theo xu hướng và ghi lại).

## 4. Trạng thái mã nguồn (`Kijinengine/engine/src`, CHƯA commit)
- `nnue.h/.cpp` mới: đặc trưng 6736 (đỉnh chồng/quân dưới/tay/dự bị), FT 256×2→32→32→1, AVX2, accumulator tăng dần theo MoveDelta, `KJNNUE1` (thuần) và `KJNNUE2` (phần dư). Option `EvalFile` (mặc định `kijin.nn` cạnh exe), `UseNNUE`. Lệnh dev: `nnuedump`, `nnueeval`, `nnuecheck`, `nnuesearchcheck`, `nnuerandom`, `evalfile`, `usennue`. Đặc tả: `reports/nnue_v1_spec.md` (mục 8b = phần dư).
- `search.cpp`: quản lý thời gian mới (movetime/byoyomi dùng tới hard deadline), SMP ưu tiên mate của luồng phụ, `threat_drop` (dev_dt), `eval_at` dùng NNUE.
- `eval.cpp`/`search.h`: HCE 122 đặc trưng (dev_ks) — **đang trong cây nguồn**; nếu gate ks thất bại phải khôi phục 101 đặc trưng (trọng số cũ ở git HEAD `eval.cpp`, `EVAL_NW=101`) và `bench_expected.txt`.
- `core.h/.cpp`: thêm `targets_of(Piece, sq)` (perft không đổi) → cần `kijin-rules-auditor` trước bản phát hành.
- Thư mục build: `build-clang` (chính), `build-ks` (riêng của dev_ks), `build-msvc`.
- Bản dev trong `release/`: `dev_nnoff` (HCE, trước sửa thời gian), `dev_tm`, `dev_r` (HCE, có NNUE code + thời gian), `dev_r1` (= dev_r + kijin_nn_r1.nn, **bản tốt nhất đã kiểm chứng**), `dev_dt`, `dev_dt1` (+r1), `dev_ks`, `gen_r1` (bản sao dev_r1 cho self-play), `dev_g01`, `dev_g01l` (bỏ).

## 5. Công cụ Python mới
- `tools/nnue/`: `kjfeat.py`, `model.py`, `train.py` (`--val-input`, `--train-range`, `--qat`, residual tự bật với KJFEAT2), `export.py`, `qsim.py`, `fit_k.py`, `synth.py`, `common.py`.
- Lệnh train r1 (tham khảo): `py -3.12 tools/nnue/train.py data/train/gen2a_A.kjfeat2 --val-input data/train/gen2a_B.kjfeat2 --k-file reports/nnue_k_g01.json --out networks/kijin_nn_r1 --qat --lr 2e-4 --dropout 0.7 --epoch-size 65536 --epochs 300 --gamma 0.995 --patience 15 --time-limit 5`; export: `py -3.12 tools/nnue/export.py networks/<x>_best.pt networks/<x>.nn --data <val.kjfeat2>`.
- Dump: chạy exe, lệnh `nnuedump <out.kjfeat2> <dir hoặc file.txt> ...` (dir = mọi *.txt).
- `tools/gensfen.py` thêm `--extra`. `tools/tune_hce.py` mở rộng (`--val`, `--model-k`, ...). `tools/loss_*.py` (phân tích ván thua).
- Dữ liệu train: `data/train/gen01.kjfeat(2)`, `gen2a_val.kjfeat2`, `gen2a_A/B.kjfeat2`, `gen2a_ks_*`. Kijin dùng ~1.3 GB.
- Bài học: dữ liệu gen0/gen1 (engine cũ) có quan hệ nhãn–HCE khác → **chỉ train trên dữ liệu do engine hiện tại gán nhãn** (gen2a, gen2b…).

## 6. Bước tiếp theo (theo thứ tự)
1. Đọc kết quả 2 gate (dt1, ks). Giữ/bỏ; ghi bỏ vào `reports/oldreport/rejected.md` (hoặc `reports/rejected.md`).
2. Khi gen2a + gen2b ≥ ~800 k thế: dump bằng exe của bản đang giữ (nếu giữ ks thì exe dev_ks build-clang), chia train/val theo ván (file), train mạng phần dư **r2** (~15–30 phút GPU), export, parity, gate r2 vs bản tốt nhất.
3. Trận thử 40 ván vs v4-9 (150 ms, 4 luồng, Hash 256) cho bản tốt nhất mới; cần tạm dừng self-play (8 luồng cho trận).
4. Ý tưởng tiếp: mạng lớn hơn/king bucket khi dữ liệu > 3 M; sinh dữ liệu nhiều hơn (giảm nút → nhiều thế hơn); df-pn đe dọa mate của đối phương ở gốc (bản cũ v1-9b thất bại −97, cần dạng rẻ hơn); sách khai cuộc riêng.
5. Bế tắc: đếm vòng không tăng Elo vs v4-9. Vòng 1 (r1): −215 → −180 (**tăng**). Bộ đếm bế tắc = 0.
6. Cuối lô: `/kijin-report`, cập nhật `Kijin.md` bảng phiên bản (chưa làm: v2-0 = NNUE phần dư), commit git cục bộ (chưa commit gì hôm nay; cây làm việc có thay đổi lớn: chuyển `engine/` → `Kijinengine/engine/`, `reports/` → `reports/oldreport/`).

## 7. Tiếp tục sau khi hồi token (07:58)
- Build lại `build-clang` từ cây nguồn hiện tại (thời gian + threat_drop + HCE 122): bench 5 = 1705663 (khớp). Bản sao: `release/dev_v2/Kijin.exe` (chưa có mạng → HCE mới; đây là base cho gate r2).
- Dump bằng exe này: `data/train/g2_train.kjfeat2` (gen2a + 1405 file đầu gen2b: 1 167 940 thế), `data/train/g2_val.kjfeat2` (74 file gen2b kế tiếp, tách theo ván: 44 607 thế). K: `reports/nnue_k_g2.json`.
- Đang train **r2** (08:05): `tools/nnue/train.py ... --out networks/kijin_nn_r2 --time-limit 25`, log `reports/train_r2.log`. Sau đó: export `networks/kijin_nn_r2.nn` (`--data data/train/g2_val.kjfeat2`), đặt vào `release/dev_v2r2/` (exe dev_v2 + kijin.nn), gate vs `release/dev_v2`, rồi trận thử 40 ván vs v4-9.
- 08:05 r2 xong: val 0.001707 (HCE mới một mình 0.003851, −56 %), corr|s|<300 0.56 vs 0.49; `networks/kijin_nn_r2.nn`, parity C++/qsim 571/571 khớp (diff chỉ khác CRLF). Bản `release/dev_v2r2/` = dev_v2 + r2.
- 08:07 đang gate `dev_v2r2` vs `dev_v2` (log `reports/gate_v2r2_vs_v2.log`). Nếu đạt → trận thử 40 ván dev_v2r2 vs v4-9 (tạm dừng gen2b để có 8 luồng).
- 08:13 gate dev_v2r2 vs dev_v2: **15–5 (+191) → GIỮ**. gen2b dừng (958 k thế). Đang chạy: trận thử `try40_v2r2_vs_v4-9_150` (log `reports/try40_v2r2_vs_v4-9_150.log`) + gen2c (bằng `release/gen_v2r2/`, 2 tiến trình; tăng lên 8–10 khi trận xong, `--tag gen2c`).
- 08:40 phát hành `release/Kijin_v2-0/` (Kijin_v2-0.exe + kijin.nn = dev_v2r2); thêm dòng Kijin_v2-0 (~3017, −70 vs v4-9) vào Engineimproving.md và bảng phiên bản Kijin.md. Đã chép Kijin.md sang CLP_engine_manager. Chưa commit.
- 08:30 **trận thử dev_v2r2 vs v4-9: 16–24 (−70, CI −193…+36)** (trước: v1-8 −215, dev_r1 −180) → vòng 2 tăng Elo, bộ đếm bế tắc = 0. Bản tốt nhất: `release/dev_v2r2/` (mã nguồn hiện tại + `networks/kijin_nn_r2.nn`).
- 08:31 gen2c chạy lại 10 tiến trình (`--tag gen2c`, exe `release/gen_v2r2/Kijin.exe`, tới ~10:30). Kế hoạch: ~10:30 dump gen2b+gen2c bằng exe build-clang, train r3 (val = vài chục file cuối gen2c), gate r3 vs dev_v2r2, trận thử 40 ván.
- 10:31 gen2c xong: 707 955 thế (1158 file). 10:33 dump bằng build-clang: `data/train/g3_train.kjfeat2` (gen2a + gen2b + gen2c trừ 60 file cuối: 1 940 393 thế), `data/train/g3_val.kjfeat2` (60 file cuối gen2c: 37 761 thế). K = 825 (`reports/nnue_k_g3.json`).
- 10:35 đang train **r3** (`--out networks/kijin_nn_r3 --time-limit 30`, log `reports/train_r3.log`), song song gen2d (8 tiến trình, exe `release/gen_v2r2/Kijin.exe`, `--tag gen2d`, log `reports/gen2d.log`; dừng gen2d trước khi gate). Sau đó: export r3 → parity → `release/dev_v2r3/` (exe dev_v2 + r3) → gate vs dev_v2r2 → trận thử 40 ván.
- 10:37 r3 xong: val 0.001975 (HCE một mình 0.005028 trên g3_val, −61 %), corr|s|<300 0.542 vs 0.425; export `networks/kijin_nn_r3.nn`, parity 452/452 khớp; `release/dev_v2r3/` = dev_v2 exe + r3. Đang gate dev_v2r3 vs dev_v2r2 (log `reports/gate_v2r3_vs_v2r2.log`), gen2d vẫn chạy 8 tiến trình.
- 10:47 gate dev_v2r3 vs dev_v2r2: **15–5 (+191, LOS 0.987) → GIỮ r3**. Dừng gen2d (đã có ~105 chunk, resume được với `--tag gen2d`). Đang chạy trận thử `try40_v2r3_vs_v4-9_150` (log `reports/try40_v2r3_vs_v4-9_150.log`).
- 10:49 gen2e bắt đầu (exe `release/gen_v2r3/` = dev_v2r3, 2 tiến trình trong lúc trận thử; tăng lên 8–10 sau trận). gen2d dừng ở ~105 chunk (từ r2).
- 11:05 **trận thử dev_v2r3 vs v4-9: 18–21–1 (−26, CI −139…+81)** → tăng Elo (−70 → −26), bộ đếm bế tắc = 0. Phát hành `release/Kijin_v2-1/` (= dev_v2r3); thêm dòng Kijin_v2-1 (~3061) vào Engineimproving.md, Kijin.md (+ bản sao CLP_engine_manager). gen2e chạy lại 10 tiến trình tới ~12:21 (`--tag gen2e`, exe gen_v2r3). Kế hoạch: ~12:21 dump gen2b+gen2c+gen2d+gen2e (val = 60 file cuối gen2e) → train r4 → gate vs dev_v2r3 → trận thử. Hạn chạy nặng 15:05.
- 11:15 `tools/build_pgo.bat [net.nn]` (thêm tham số mạng để profile cả đường NNUE). Bản PGO `Kijinengine/build/build-pgo/kijin.exe`: bench 5 = 1705663 (khớp), bench 6 có mạng cùng số nút 2 806 591, nps +16–20 % (≈395k → ≈470k, đo khi gen2e đang chạy). `release/dev_v2r3p/` = PGO + r3. Kế hoạch: r4 dùng exe PGO, gate dev_v2r4p vs dev_v2r3.
- 12:22 gen2e xong (458 944 thế). Dump `g4_train` (gen2a–e trừ 60 file cuối gen2e: 2 465 835 thế) / `g4_val` (37 032), K = 833. **r4**: val 0.001925 (HCE 0.004919). Export `networks/kijin_nn_r4.nn`; `release/dev_v2r4p/` = exe PGO + r4. Đang gate dev_v2r4p vs dev_v2r3 (log `reports/gate_v2r4p_vs_v2r3.log`) + gen2f 8 tiến trình (exe gen_v2r3).
- 14:07 gate dev_v2r4p vs dev_v2r3: 107–93 (+24, CI −24…+73, LOS 0.84) sau 200 ván — chưa kết luận (không dừng sớm). Dừng gen2f (chunk đã ghi giữ lại). Chạy trận thử `try40_v2r4p_vs_v4-9_150` để quyết định.
- 14:26 **trận thử dev_v2r4p vs v4-9: 14–1–25 (−98, CI −224…+7)** → r4 không giữ; bản tốt nhất vẫn **Kijin_v2-1** (`release/Kijin_v2-1/`, = dev_v2r3, −26). Bộ đếm bế tắc = **1** (vòng r4 không tăng Elo).
- 14:35 hết việc nặng của phiên (hạn 15:05). Báo cáo lô: `reports/2026-12-02_lo_nnue_phan_du.md`. `oldreport/rejected.md` có g01, nhãn cũ, r4.

## 8. Để tiếp tục ở phiên sau (cần người dùng cho phép chạy nặng lại)
- Bản tốt nhất: `release/Kijin_v2-1/` (exe build-clang không PGO + `kijin_nn_r3.nn`). Exe PGO: `Kijinengine/build/build-pgo/kijin.exe` (`tools/build_pgo.bat networks\kijin_nn_r3.nn`).
- Dữ liệu sẵn: gen2a–gen2f (gen2f ~470k thế từ v2-1, chưa dùng train). Dump: `nnuedump data/train/<x>.kjfeat2 <files...>` qua stdin của exe; fit K → `tools/nnue/train.py ... --qat --lr 2e-4 --dropout 0.7 --epoch-size 262144 --epochs 300 --gamma 0.995 --patience 12` → `tools/nnue/export.py` → parity (`nnueeval` vs `tools/nnue/qsim.py`, bỏ CR).
- Việc đầu tiên: sửa cổng (`tools/match.py --stop-los` chỉ cho dừng sau ≥ 100 ván) vì cổng 20 ván quá nhiễu; gate PGO riêng; rồi mạng rộng hơn / thêm dữ liệu; df-pn đe dọa rẻ; sách khai cuộc riêng.
