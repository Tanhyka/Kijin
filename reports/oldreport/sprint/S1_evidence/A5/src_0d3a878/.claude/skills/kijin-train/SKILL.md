---
name: kijin-train
description: Quy trình dữ liệu và huấn luyện NNUE cho Kijin — sinh self-play bằng Kijin, lọc, loại trùng, huấn luyện trên GPU GTX 1060, lượng tử hóa và xuất .nn, kiểm tra parity, rồi đưa qua cổng SPRT. Dùng khi tạo thế hệ mạng mới.
---

# Huấn luyện thế hệ mạng mới

Việc nặng → chỉ chạy khi `tools/window.py` cho phép (thứ 2–6, 00:01–18:00; không bắt đầu shard/epoch mới sau 18:00; dừng hẳn trước 20:00; không chạy cuối tuần). Tối đa 10 luồng CPU + GPU. Tổng Kijin ≤ 40 GB.

## Nguồn dữ liệu được phép
Self-play Kijin; thế cờ từ trận Kijin–Homei (nhãn chấm lại bằng Kijin); thế từ ván người HvH. **Không** dùng Homei để chấm nhãn, không dùng dữ liệu/mạng/sách của Homei.

## Các bước (agent `kijin-nnue-trainer`)
1. **Sinh dữ liệu**: `kijin gensfen` (nodes/depth cố định, mở đầu ngẫu nhiên multipv + thế từ sách/HvH, ghi điểm search + kết quả ván), nhiều tiến trình tổng ≤ 10 luồng, shard vào `data/selfplay/gen<N>/`. Ghi tiến độ để chạy tiếp.
2. **Lọc**: bỏ thế đang bị chiếu / nước bắt quân ở root nếu cấu hình yêu cầu, bỏ |eval| quá lớn, loại trùng theo hash; báo số thế, % trùng, phân bố theo giai đoạn và king bucket.
3. **Train**: `py -3.12 tools/train.py` (PyTorch, CUDA), lưu checkpoint `networks/gen<N>/epoch*.pt`, ghi loss train/val. Tự dừng và lưu khi `must_stop()`.
4. **Xuất**: lượng tử hóa → `networks/gen<N>/kijin_gen<N>.nn`.
5. **Parity**: so điểm PyTorch (float) và C++ (quantized) trên ≥ 10 000 thế — sai lệch trung bình trong ngưỡng đã ghi ở `reports/`.
6. **Gate**: `/kijin-gate` mạng mới vs mạng đang dùng. Đạt → phát hành bản Kijin mới (`/kijin-build`).
7. Xoay vòng dữ liệu cũ nếu dung lượng > 32 GB.

## Báo lại
Số ván / thế, thời gian, loss, parity, kết quả gate, dung lượng đã dùng.
