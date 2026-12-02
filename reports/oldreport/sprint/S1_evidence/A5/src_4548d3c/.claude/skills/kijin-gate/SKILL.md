---
name: kijin-gate
description: Cổng kiểm định SPRT giữa hai bản Kijin (mới vs cũ) để quyết định giữ hay bỏ một thay đổi về sức mạnh (search, lượng giá, mạng, thời gian). Dùng sau mỗi thay đổi về sức mạnh.
---

# Cổng SPRT Kijin

Là việc nặng → kiểm tra khung giờ trước: `py -3.12 tools/window.py status` phải là `OPEN` (thứ 2–6, 00:01–18:00). Nếu `SOFT` chỉ được chạy tiếp trận đang dở và phải dừng trước 20:00; nếu `CLOSED` thì xếp hàng chờ.

## Tham số mặc định
- Mức thời gian: `150 ms/nước` (gate nhanh); thay đổi về quản lý thời gian phải gate thêm ở `1 s` hoặc `6 s + 0.4 s`.
- `Threads=1, Hash=64` mỗi engine, chạy song song tối đa **5 cặp** (10 luồng). Thay đổi liên quan đa luồng: `Threads=4, Hash=256`, chạy 1 cặp.
- Khai cuộc: bộ `data/openings/gate.txt` (thế cân bằng Kijin tự sinh), mỗi thế 2 ván đổi màu.
- SPRT pentanomial: `elo0=0, elo1=5` cho thay đổi thường (alpha = beta = 0.05), `elo0=-3, elo1=1` cho thay đổi đơn giản hóa / tăng tốc. Giới hạn cứng 20 000 ván.

## Các bước
1. Đảm bảo cả hai exe đã qua `/kijin-build` (perft PASS). Đặt tên rõ: `release/Kijin_vX-Y.exe` vs `build-*/kijin.exe`.
2. Chạy `py -3.12 tools/match.py --mode sprt --new <exe> --base <exe> --tc 150 ...` (agent `kijin-match-referee`). Trận ghi tiến độ liên tục, tự dừng khi `window.must_stop()`.
3. Kết luận:
   - **H1 chấp nhận** → giữ thay đổi, commit, bump phiên bản nếu là mốc.
   - **H0 chấp nhận** → bỏ thay đổi, ghi vào `reports/rejected.md` (ý tưởng, kết quả, lý do có thể).
4. Báo lại: W/L/D, pentanomial, Elo ± CI, LLR, số ván, timeout/illegal (phải bằng 0).
