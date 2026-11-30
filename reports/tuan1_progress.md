# Tiến độ lô tuần 1 (theo `reports/plan_tuan1_buoc.md`)

**Checkpoint (2026-11-30 11:50):** gen1 xong (386 076 thế, 275 file). Đã trích 101 đặc trưng → `data/train/gen0_f101.txt`, `gen1_f101.txt` (log `reports/features_f101_20261130.log`). **Đang tune** (`reports/tune_hce_f101_20261130.log`); nếu bị ngắt chạy lại: `py -3.12 -I tools/tune_hce.py --data data/train/gen0_f101.txt data/train/gen1_f101.txt`. Tiếp: ghi trọng số → build `Kijin_v1-5rc` → gate vs v1-4.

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
| B13–B14 | **không đạt** (800 ván 407–393, LOS 0,69; revert) | correction history (theo cấu hình tay, theo nước trước) cộng vào static eval; singular extension (d ≥ 6, gia hạn đôi, multi-cut, gia hạn âm). perft OK. Audit luật không cần (không chạm lõi luật). | commit `602a6ad` |
| B14–B16 | chưa chạy | — | |
