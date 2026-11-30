# Tiến độ lô tuần 1 (theo `reports/plan_tuan1_buoc.md`)

**Checkpoint (2026-11-30 07:50):** đang gate gói B5 (`release/Kijin_v1-4rc.exe`) vs `Kijin_v1-2` → `reports/gate_B5pkg_20261130.log`, `games/gate_B5pkg/`. Bản kế tiếp đã build sẵn: `release/Kijin_v1-4t.exe` (B5 + HCE đã tune, B8). Nếu bị ngắt: chạy lại gate còn dang dở, rồi gate `Kijin_v1-4t` vs bản thắng.

**Mục tiêu cập nhật 2026-11-30:** mốc 5 = Homei_v4-9 (điều kiện thắng); mốc 4 = Homei_v4-6_nnue (bậc thang thường). `opponents/Homei_v4-9.exe` đã sao chép; ladder có thêm bậc `v4-9`.

| Bước | Trạng thái | Kết quả | Ghi chú |
| :--- | :--- | :--- | :--- |
| B1 | xong code; **lỗi đã sửa** | Bản gốc `Kijin_v1-3rc`: lọc root bằng `-qsearch` cho mọi nước gốc → khi tay nhiều quân (hàng nghìn nước thả) tốn hết 135 ms, không xong nổi độ sâu 1 và đi nước thả bừa vào góc. Gate thật: **0–29** vs v1-2. Sửa: lọc root chỉ bằng `mate1ply` (commit `4a8272a`). | Ước tính "~6 ms" trong báo cáo B1 là sai |
| B2 | xong code | Cảnh báo chiếu hết qua null-move: tắt LMP/futility/LMR khi bị đe dọa; không LMR khi best là bị mate. perft 4 = 26 244. | commit `9022c29` |
| B3 | **PASS** | audit 1 004 thế (seed 91), 202 866 nước, 0 lệch | |
| B4 | **chưa đạt** | `Kijin_v1-3f` (B1 sửa + B2) vs v1-2: **11–18** (−86 Elo, dừng sớm theo LOS ≤ 0,03). CPU bị quá tải trong lúc chạy (có trận Homei v4-9 vs v4-6 4 worker chạy song song, không phải của Kijin). | Không giữ riêng B1+B2; gate cả gói ở B7 |
| B5 | xong code | SEE chính xác cho chồng (make/unmake, quân nhỏ nhất ăn trước); sắp nước theo SEE; cắt nước ăn thua SEE trong qsearch và ở độ sâu ≤ 4; continuation history (ply −1, −2); capture history; history kiểu gravity có phạt. Bench 6/7 giảm nút. | commit `07b2c49` |
| B6 | **PASS** | audit 1 004 thế (seed 92), 0 lệch; selfcheck 2000 OK | |
| B7 | **đang chạy** | gói B5 vs v1-2 | |
| B8 | xong tune, chờ gate | HCE tuyến tính 31 trọng số; tune elmo loss trên 630 k thế gen0: val 0,6646 → 0,6540, K = 1410. `release/Kijin_v1-4t.exe` | `reports/tune_hce_20261130_0743.json` |
| B9–B16 | chưa chạy | — | |
