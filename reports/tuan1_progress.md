# Tiến độ lô tuần 1 (theo `reports/plan_tuan1_buoc.md`)

| Bước | Trạng thái | Kết quả | Ghi chú |
| :--- | :--- | :--- | :--- |
| B1 | **xong code, chưa gate** (2026-11-30) | `release/Kijin_v1-3rc.exe`: `has_evasion()` (thoát sớm), `mate1ply()` chính xác 0.7–1.2 µs/lần, mate1 trong search (TT miss, depth+6) và qsearch ply đầu, lọc root bằng −qsearch; sửa lỗi `may_give_check` (quân lộ ra dưới chồng khi đi quân đỉnh); không cắt tỉa khi mọi nước đã xét đều thua. perft 4 = 26 244; selfcheck OK; mate1 vs vét cạn 300 k thế: 0 lệch; audit 300 thế PASS. Bench 7: 13,47 M → 30,09 M nút, NPS 713 k → 732 k (thế 1–2 giờ tìm ra mate ở độ sâu 7) | Agent Opus / high: ~203 k token, ~18,5 phút. Mức 5 giờ trước khi chạy: 4 %. Cần gate (B4): chú ý chi phí lọc root ~6 ms ở 150 ms |
| B2–B16 | chưa chạy | — | Chờ người dùng duyệt lô |
