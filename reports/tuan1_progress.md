# Tiến độ lô tuần 1 (theo `reports/plan_tuan1_buoc.md`)

| Bước | Trạng thái | Kết quả | Ghi chú |
| :--- | :--- | :--- | :--- |
| B1 | **xong code, chưa gate** (2026-11-30) | `release/Kijin_v1-3rc.exe`: `has_evasion()` (thoát sớm), `mate1ply()` chính xác 0.7–1.2 µs/lần, mate1 trong search (TT miss, depth+6) và qsearch ply đầu, lọc root bằng −qsearch; sửa lỗi `may_give_check` (quân lộ ra dưới chồng khi đi quân đỉnh); không cắt tỉa khi mọi nước đã xét đều thua. perft 4 = 26 244; selfcheck OK; mate1 vs vét cạn 300 k thế: 0 lệch; audit 300 thế PASS. Bench 7: 13,47 M → 30,09 M nút, NPS 713 k → 732 k (thế 1–2 giờ tìm ra mate ở độ sâu 7) | Agent Opus / high: ~203 k token, ~18,5 phút. Mức 5 giờ trước khi chạy: 4 %. Cần gate (B4): chú ý chi phí lọc root ~6 ms ở 150 ms |
| B2 | **xong code, chưa gate** (2026-11-30 07:21) | Threat guard từ null-move (`s <= -VALUE_MATE_BOUND`), tắt futility/LMP/quiet-drop-gen, skip LMR khi threat=true hoặc best là mated. Bench 7: 30.09M → 37.70M nút, NPS 732k → 562k. perft 4 = 26 244 OK. | Agent Opus / medium: code xong, chờ audit B3 rồi gate B4 |
| B3 | **audit** (running) | — | Agent rules-auditor đang chạy, chờ kết quả |
| B4 | **gate** (pending) | — | Chờ B3 PASS, rồi chạy gate B1–B2 (match-referee chạy trực tiếp vì cấu hình) |
| B5–B16 | **B5 running** | — | Agent engine-dev đang code B5 (SEE, continuation history) |
