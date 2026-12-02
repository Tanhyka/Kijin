---
name: kijin-ladder
description: Đánh bậc thang Kijin qua các bản Homei (đo trình độ hiện tại), trận kiểm tra và trận quyết định với Homei_v4-6_nnue theo đúng điều kiện đã chốt (≥400/500 ván thắng ở 150 ms, 6 s + 0.4 s byoyomi, 1 s; 4 luồng; Hash 256 MB; 1 ván một lúc). Dùng để đo tiến độ tới mục tiêu hoặc tuyên bố chiến thắng.
---

# Bậc thang Homei & trận quyết định

Việc nặng → chỉ chạy khi `tools/window.py` cho phép (thứ 2–6, 00:01–18:00; dừng trước 20:00; không chạy cuối tuần). Trận phải chạy tiếp được sau khi tạm dừng.

Exe đối thủ: `Kijin\opponents\Homei_*.exe` (bản sao). Mọi bản Homei: `Threads=4`, `Hash=256`, `OwnBook=1`. Riêng `Homei_v4-6_nnue`: `UseNNUE=1`, `NNUEFile=<đường dẫn tuyệt đối>\opponents\homei_v46_gen1.nn`. Kijin: `Threads=4`, `Hash=256`, sách riêng bật.

## Mode `ladder` (đo trình độ)
- Các bậc theo thứ tự: `v1 → v2 → v3 → v3-2 → v3-3 → v4 → v4-3 → v4-4 → v4-5 → v4-6_nnue`.
- Mức `150 ms/nước`, khai cuộc trộn 3 hạng mục, đổi màu theo cặp. Có thể chạy 1 ván một lúc (8 luồng).
- **Qua bậc** khi sau tối đa 400 ván: Kijin > 55% và LOS ≥ 95%. **Qua nhanh**: ≥ 80% sau 60 ván. **Kẹt** khi LOS ≤ 5% hoặc hết 400 ván mà chưa qua → dừng bậc thang, chạy `kijin-loss-analyst` trên các ván thua, quay lại vòng cải tiến.
- Lần đo sau bắt đầu từ bậc cao nhất đã qua (không đánh lại bậc thấp trừ khi Kijin đổi lớn).

## Mode `check` (trận kiểm tra với v4-6_nnue)
- 100 ván mỗi mức thời gian (150 ms, 6 s + 0.4 s, 1 s), đúng cấu hình trận quyết định. Dùng để quyết định có sang trận quyết định không: chỉ sang khi **cả 3 mức ≥ 85%** (biên an toàn trên ngưỡng 80%).

## Mode `decisive` (trận quyết định)
- **500 ván × 3 mức** theo `CLAUDE.md` mục 2, **1 ván một lúc**, seed khai cuộc cố định ghi trong báo cáo. Ước tính ~35 giờ máy (~2–3 ngày làm việc theo khung giờ).
- Đạt khi Kijin **≥ 400 thắng** ở **cả 3** mức. Đạt → báo người dùng ngay (kèm báo cáo). Không đạt → phân tích ván thua, quay lại vòng cải tiến.

## Đầu ra
LPGF vào `games/<mode>_<bậc>_<tc>_<ngày>/`, báo cáo vào `reports/`, cập nhật bảng bậc thang trong `Kijin.md`.
