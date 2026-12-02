---
name: kijin-window
description: Kiểm tra và tuân thủ khung giờ chạy việc nặng của Kijin (thứ 2–6, 00:01–18:00, dừng hẳn trước 20:00, không chạy cuối tuần, tối đa 10 luồng + GPU). Dùng trước khi bắt đầu bất kỳ self-play, train GPU, SPSA hay trận đấu dài nào, và khi phiên được đánh thức theo lịch.
---

# Khung giờ việc nặng

Luật của người dùng (2026-11-28):
- **OPEN** — thứ 2 → thứ 6, 00:01 → 18:00: được bắt đầu và chạy việc nặng.
- **SOFT** — 18:00 → 20:00 (thứ 2–6): không bắt đầu đơn vị việc mới (ván, shard, epoch); việc đang chạy hoàn tất đơn vị hiện tại rồi dừng, **chậm nhất 20:00**.
- **CLOSED** — 20:00 → 00:01, cả ngày thứ 7 và chủ nhật: không chạy việc nặng.
- Tối đa **10 / 12 luồng + GPU**. Dung lượng Kijin ≤ 40 GB.

## Cách dùng
- Kiểm tra: `py -3.12 tools/window.py status` → `OPEN` (exit 0) / `SOFT` (1) / `CLOSED` (2), kèm số giây còn lại và lần mở kế tiếp.
- Trong code Python: `sys.path.insert(0, 'tools'); from window import can_start, must_stop, seconds_left`. Vòng lặp dài kiểm tra `can_start()` trước mỗi đơn vị việc và `must_stop()` định kỳ (≤ 60 s), lưu checkpoint/tiến độ rồi thoát sạch.
- Trước khi chạy: ước tính thời lượng; nếu không xong trước 18:00 thì chia nhỏ để chạy tiếp ngày sau.
- Khi việc nặng đang chạy, yêu cầu giữ máy không ngủ (keep-awake) cho phiên.

## Ngoài khung giờ
Chỉ làm việc nhẹ: đọc, nghiên cứu, viết code, build, unit test, perft, bench ngắn, phân tích kỳ phổ đã có, viết báo cáo.
