# Thay đổi bị bỏ (Kijin)

| Ngày | Ý tưởng | Kết quả | Lý do / ghi chú |
| :--- | :--- | :--- | :--- |
| 2026-11-28 | Qsearch: thêm nước chiếu yên tĩnh ở ply đầu và tìm tiếp nước thoát | bench vị trí 1: 4.1M → 10.8M nút ở độ sâu 6 | Cây nổ (thả quân chiếu rất nhiều); chưa gate |
| 2026-11-28 | Qsearch: chỉ phát hiện chiếu hết 1 nước (gen_legal cho mỗi nước chiếu) | NPS ~20k (từ ~250k) | Quá đắt; cần bộ sinh nước thoát chiếu riêng (king moves → bắt quân chiếu → chặn/thả) có thoát sớm |
| 2026-11-30 | B1 bản gốc: lọc root bằng `-qsearch` cho mọi nước gốc | gate **0–29** vs v1-2 | Hàng nghìn nước thả → hết 135 ms trước khi xong độ sâu 1; thay bằng lọc chỉ dùng mate1ply |
| 2026-11-30 | B13: correction history (cấu hình tay + nước trước) + singular extension (d ≥ 6, double ext, multi-cut, ext −1) | **407–393** vs v1-4 (800 ván, 2 đợt: 210–190 và 197–203; +6 Elo, LOS 0,69) | Không có ý nghĩa thống kê; ở 150 ms độ sâu thường < 6 nên singular hiếm khi kích hoạt. Thử lại ở 1 s hoặc khi search sâu hơn |
| 2026-11-30 | B11: LMP `(3+d²)/(2−improving)` tới d 8 + history pruning + futility theo lmrDepth + cắt quân treo + LMR 1/1024 (improving, TT capture) + doDeeper/doShallower | **193–207** vs v1-4 (400 ván, −12 Elo, LOS 0,24) | Nhanh hơn (độ sâu 6: 426 vs 562 ms) nhưng không mạnh hơn; có thể LMP quá gắt với CLP. Thử lại từng phần riêng (LMR 1/1024 trước, rồi LMP) |
| 2026-11-30 | mate1ply ở mọi lần vào qsearch (B1) | B1+B2: 11–18; gói B5: 112–132 (244 ván) vs v1-2 | NPS tụt 30–40 % ở thế tay nhiều quân; đã bỏ (commit `7ec309c`), giữ mate1 trong search chính |
| 2026-12-01 | df-pn mate proof at the root (pre-search 2000 nodes, 60 000 nodes at depth 6 when score >= 50), engine/src/dfpn.cpp; sound on `dfpncheck` (0 unsound, 0 missed vs brute force) | gate v1-9a vs v1-8 (150 ms, 1 thread): 60-59-2 (121 games, +3 Elo) | Finds long mates (16/200 high-score positions) but they are rare in play and the probe costs time. Kept in code, DfpnPct default 0 |
| 2026-12-01 | Defence: df-pn from the opponent after our best move each iteration, ban refuted root moves | gate v1-9b vs v1-8: 19-34-2 (55 games, -97 Elo, LOS 0.01) | Re-search without the move at the same depth plus probe cost; removed |
