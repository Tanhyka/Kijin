# Lô 2 — G0 XONG 13:05 (dừng theo lệnh người dùng, không làm gì thêm)
Kijin_v1-5 vs Homei v4-1, 4 luồng, Hash 256: 150 ms 33–19 (52 ván, +96, LOS 0,97); 1 s 15–5 (+191, LOS 0,99); 6 s+0,4 s 20–0 (Homei hết giờ 2 ván). Ở 1 luồng/150 ms trước đó 9–19. Chưa build/commit `main.cpp` (gensfen `ply|move`, features 3/5 trường).

# Lô 2 (theo plan đích v4-9) — checkpoint
**2026-11-30 13:50 — DỪNG THEO YÊU CẦU người dùng để điều chỉnh plan.** Bậc thang 4 luồng: v4-2 qua **57–38**; trận v4-3 dở đã dừng và xóa. Báo cáo `reports/2026-11-30_lo2_G0.md`. Chưa có tiến trình nặng nào đang chạy. Việc kế (chờ plan mới): đo v4-3/v4-4/v4-6/v4-9 ở 4 luồng, profile NPS + PGO, gen2/HCE, hạ tầng NNUE.

**2026-11-30 13:15:** G0 xong. `Kijin_v1-5` vs Homei v4-1 ở **4 luồng, Hash 256**: 150 ms **33–19** (52 ván, +96, LOS 0,974 → đạt luật bậc thang), 1000 ms **15–5** (LOS 0,987), 6000+400b **20–0** (Homei hết giờ 2 ván); Kijin 0 hết giờ/0 nước sai. Khác hẳn 9–19 ở 1 luồng → 1 luồng đánh giá thấp Kijin hoặc Homei v4-1 kém đa luồng; cần dùng 4 luồng cho mọi đo đếm bậc thang từ nay. Đã commit gensfen mới (ply + nước tốt nhất). **Đang chạy** bậc thang 4 luồng từ v4-2 (`reports/ladder_v15_4t_20261130.log`, `--minutes 270`). Việc kế: ghi mốc 2 vào Engineimproving/Kijin.md (đã làm hay chưa: xem dưới), profile NPS.

**2026-11-30 12:05:** G0 đang chạy: Kijin_v1-5 vs Homei v4-1, 4 luồng, Hash 256, concurrency 1, lần lượt 150 ms (60 ván), 1000 ms (40 ván), 6000+400b (24 ván); log `reports/g0_v41_*_4t.log`, kết quả `games/g0_v41_*/summary.json`. Nếu bị ngắt: chạy lại mức chưa có summary. Đã sửa (CHƯA build, CHƯA commit) `engine/src/main.cpp`: gensfen ghi `lppn|score|result|ply|move`; `features` đọc được cả 3 và 5 trường. Việc kế: sau khi G0 xong thì build (tránh làm lệch thời gian trận), kiểm perft/bench/features trên gen1, commit; rồi profile NPS. Plan: `C:\Users\Turtleplayshogi\.claude\plans\crystalline-forging-unicorn-of-302af779-2239-46ad-8cd4-1de8cfe524be.md`.

# Tiến độ lô tuần 1 (theo `reports/plan_tuan1_buoc.md`)

**LÔ TUẦN 1 XONG (2026-11-30 11:58).** Bản tốt nhất `release/Kijin_v1-5.exe`. Qua mốc 1; dừng ở v4-1 (mốc 2). Kế hoạch tuần 2: xem mục cuối `reports/2026-11-30_tuan1.md`.

**Checkpoint (2026-11-30 11:48):** gate **ĐẠT**: v1-5rc vs v1-4 **18–6** (24 ván, +191 Elo, LOS 0,993, dừng sớm H1; 0 hết giờ/nước sai). Phát hành `release/Kijin_v1-5.exe`. **Đang chạy B15**: bậc thang từ v4 (`tools/ladder.py --kijin release/Kijin_v1-5.exe --start v4 --minutes 300`, log `reports/ladder_v15_20261130.log`). Nếu bị ngắt: chạy lại với `--start` = bậc chưa xong (xem dòng RESULT trong log).

**Checkpoint (2026-11-30 11:41):** tune xong (L2 1e-6: val 0,64831 → 0,64071; L2 1e-4 chỉ → 0,64447). Trọng số ghi vào `eval.cpp` (commit `211f4d6`), `release/Kijin_v1-5rc.exe`, perft 4 = 26 244, bench 1 373 505 nút. **Đang gate** v1-5rc vs v1-4 (`reports/gate_v15rc_20261130.log`, `games/gate_v15rc/`). Nếu bị ngắt: chạy lại lệnh gate với `--name gate_v15rc2`, cộng dồn kết quả. Đạt → `Kijin_v1-5`, B15 bậc thang từ v4; không đạt → thử bộ L2 1e-4 (`reports/tune_hce_20261130_1142.json`) hoặc revert, B15 với v1-4.

**Checkpoint (2026-11-30 11:35):** gen1 xong (386 076 thế, 275 file). Đã trích 101 đặc trưng → `data/train/gen0_f101.txt`, `gen1_f101.txt` (log `reports/features_f101_20261130.log`). **Đang tune** (`reports/tune_hce_f101_20261130.log`); nếu bị ngắt chạy lại: `py -3.12 -I tools/tune_hce.py --data data/train/gen0_f101.txt data/train/gen1_f101.txt`. Tiếp: ghi trọng số → build `Kijin_v1-5rc` → gate vs v1-4.

**Checkpoint (2026-11-30 08:22):** bản giữ hiện tại **`release/Kijin_v1-4.exe`** (= `Kijin_v1-4tq`, commit `7ec309c`). B10 xong: **qua mốc 1** (v3-2), qua v3-3, dừng ở v4. B11 **không đạt** (193–207), đã revert (commit `4aed1d6`); nguồn = v1-4. B13 **không đạt** (tổng 800 ván 407–393, LOS 0,69), đã revert; nguồn = v1-4. Vì bậc thang B15 với cùng v1-4 sẽ lặp lại B10, mở **bước lượng giá tiếp** (theo kế hoạch): **đang sinh gen1** bằng `Kijin_v1-4` (40 000 nút/nước, 10 tiến trình, 60 phút) → `data/selfplay/gen1/`, log `reports/gensfen_gen1_20261130.log`. Nếu bị ngắt: chạy lại cùng lệnh (file đã ghi được giữ, seed không lặp). HCE đã mở rộng lên 101 đặc trưng (commit `b0c5047`, trọng số mới = 0, bench trùng v1-4). Sau khi gen1 xong: `kijin features` (bản build mới) cho gen0 và gen1 → `data/train/gen0_f101.txt`, `gen1_f101.txt` → `tools/tune_hce.py --data <cả hai>` → ghi trọng số vào `eval.cpp` → build `Kijin_v1-5rc` → gate vs v1-4 → B15 bậc thang từ v4 → B16 báo cáo. Đạt → phát hành `Kijin_v1-5`, B15 bậc thang từ v4 với v1-5; không đạt → revert, B15 với v1-4.

**Mục tiêu cập nhật 2026-11-30:** mốc 5 = Homei_v4-9 (điều kiện thắng); mốc 4 = Homei_v4-6_nnue (bậc thang thường). `opponents/Homei_v4-9.exe` đã sao chép; ladder có thêm bậc `v4-9`.

| Bước | Trạng thái | Kết quả | Ghi chú |
| :--- | :--- | :--- | :--- |
| B1 | xong code; **lỗi đã sửa** | Bản gốc `Kijin_v1-3rc`: lọc root bằng `-qsearch` cho mọi nước gốc → khi tay nhiều quân (hàng nghìn nước thả) tốn hết 135 ms, không xong nổi độ sâu 1 và đi nước thả bừa vào góc. Gate thật: **0–29** vs v1-2. Sửa: lọc root chỉ bằng `mate1ply` (commit `4a8272a`). | Ước tính "~6 ms" trong báo cáo B1 là sai |
| B2 | xong code | Cảnh báo chiếu hết qua null-move: tắt LMP/futility/LMR khi bị đe dọa; không LMR khi best là bị mate. perft 4 = 26 244. | commit `9022c29` |
| B3 | **PASS** | audit 1 004 thế (seed 91), 202 866 nước, 0 lệch | |
| B4 | **chưa đạt** | `Kijin_v1-3f` (B1 sửa + B2) vs v1-2: **11–18** (−86 Elo, dừng sớm theo LOS ≤ 0,03). CPU bị quá tải trong lúc chạy (có trận Homei v4-9 vs v4-6 4 worker chạy song song, không phải của Kijin). | Không giữ riêng B1+B2; gate cả gói ở B7 |
| B5 | xong code | SEE chính xác cho chồng (make/unmake, quân nhỏ nhất ăn trước); sắp nước theo SEE; cắt nước ăn thua SEE trong qsearch và ở độ sâu ≤ 4; continuation history (ply −1, −2); capture history; history kiểu gravity có phạt. Bench 6/7 giảm nút. | commit `07b2c49` |
| B6 | **PASS** | audit 1 004 thế (seed 92), 0 lệch; selfcheck 2000 OK | |
| B7 | **không đạt** | gói B5 (`Kijin_v1-4rc`, còn mate1 trong qsearch) vs v1-2: **112–132** sau 244 ván (−28 Elo, LOS 0,10); dừng tay vì không thể lên H1. Nghi phạm chính: mate1ply ở mọi lần vào qsearch làm NPS tụt ~30–40 % ở thế tay nhiều quân (515 k → 300–355 k nps). | Ghi vào `rejected.md` |
| B8 | xong tune, chờ gate | HCE tuyến tính 31 trọng số; tune elmo loss trên 630 k thế gen0: val 0,6646 → 0,6540, K = 1410. `release/Kijin_v1-4t.exe` | `reports/tune_hce_20261130_0743.json` |
| B9 | **ĐẠT** | `Kijin_v1-4tq` (B5 + HCE tune + bỏ mate1 trong qsearch) vs v1-2: **21–3** (24 ván, +338 Elo, LOS 0,9999, dừng sớm H1). Phát hành `release/Kijin_v1-4.exe`. | `reports/gate_B8tq_20261130.log` |
| B10 | **QUA MỐC 1** | `Kijin_v1-4`: v3-2 **19–6** (+200, LOS 0,995), v3-3 **19–4–1** (+255), v4 **33–48** (−65, dừng). Homei hết giờ 3/3/2 ván. Elo ≈ 2300 → đã ghi `Engineimproving.md` + `CLP_engine_manager/Kijin.md` | `reports/ladder_Kijin_v1-4_20261130_0833.json` |
| B11–B12 | **không đạt** (gate 193–207, −12 Elo, LOS 0,24; revert `4aed1d6`) | LMP `(3+d²)/(2−improving)` tới d 8; history pruning; futility theo độ sâu đã giảm; cắt nước để quân bị treo; LMR đơn vị 1/1024 (improving, TT capture, history); doDeeper/doShallower. Thế trung cuộc: độ sâu 6 trong 426 ms (v1-4: 562 ms). | commit `31f6c3a` |
| B13 | **không đạt** (800 ván 407–393, LOS 0,69; revert) | correction history (theo cấu hình tay, theo nước trước) cộng vào static eval; singular extension (d ≥ 6, gia hạn đôi, multi-cut, gia hạn âm). perft OK. Audit luật không cần (không chạm lõi luật). | commit `602a6ad` |
| B14 | **ĐẠT** | HCE 101 đặc trưng (bảng hàng, hướng xoay, quân quanh Vương, số loại quân tay), tune gen0+gen1 (~1 M thế, val 0,6483 → 0,6407). `Kijin_v1-5rc` vs v1-4: **18–6** (+191, LOS 0,993). Phát hành `Kijin_v1-5`. | commit `211f4d6` |
| B15 | **xong** | `Kijin_v1-5`: v4 **29–15** (+115, LOS 0,98, qua); v4-1 (mốc 2) **9–19** (−130, chưa qua). Elo ≈ 2450 (thô). | `reports/ladder_Kijin_v1-5_20261130_1152.json` |
| B16 | **xong** | `reports/2026-11-30_tuan1.md`, cập nhật `Kijin.md` | |
