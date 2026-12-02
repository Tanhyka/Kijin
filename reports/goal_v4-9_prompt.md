# /goal — Kijin thắng Homei_v4-9

## 1. Mục tiêu duy nhất
Kijin thắng `Homei_v4-9` (hộp đen qua exe). **Bỏ hoàn toàn mục tiêu cũ v4-6 / 80% / 400-500.**
Hiện trạng: Kijin_v1-5 thua v4-9 4–16 (−241 Elo, 150 ms, 20 ván, 2026-11-30).

## 2. Điều kiện thắng (bài cuối)
- 3 mức thời gian: `150 ms/nước` · `6 s + 0.4 s byoyomi` · `1 s/nước`.
- **200 ván mỗi mức**; hòa tính nửa ván. **Thắng** = ít nhất **1 mức** tỉ lệ > 60% (≥ 121/200) **và không thua ở mức nào** (cả 3 mức ≥ 50%).
- Cả hai 4 luồng, Hash 256 MB; Homei `OwnBook=1` + NNUE; Kijin dùng sách riêng; 1 ván một lúc.
- Khai cuộc: startpos + thế cân bằng Kijin tự sinh + thế HvH; 2 ván đổi màu mỗi thế.
- Lối chơi/sách khai cuộc của Kijin phải **khác Homei** (không sao chép dòng khai cuộc của Homei).

## 3. Vòng lặp làm việc
1. Đọc `external\research\*` và báo cáo cũ (`reports\oldreport`) → chọn một cải tiến.
2. Sửa code (được sửa mọi phần, kể cả viết lại NNUE, search, mate, thả quân).
3. Gate SPRT với bản Kijin trước (`/kijin-gate`); thoái lui thì bỏ.
4. Đánh thử **40 ván** vs Homei_v4-9 ở 150 ms (`tools/match.py`), lưu ở `Kijin\games`.
5. Thắng > 60% ở 40 ván → mở rộng lên 3 mức rồi chạy bài cuối 200 ván × 3 mức.
6. Thua/hòa → `kijin-loss-analyst` phân tích ván thua → đọc lại code/tài liệu; thiếu thì đọc **mã nguồn** engine shogi/Stockfish ở `external\` và `Docs\all reference sources\Shogi engine` (được sao chép mã/ý tưởng) → quay lại bước 1.
7. **Bế tắc**: 5 vòng liên tiếp không tăng Elo → dừng và hỏi tôi.

## 4. Quyền chạy và tài nguyên
- **Chỉ chạy khi tôi nhắn rõ** (không có khung giờ tự động; bỏ lịch `kijin-daily-run`). Khi tôi bắt đầu, tôi sẽ nêu giới hạn thời gian của phiên chạy.
- Được chạy dài (self-play, huấn luyện GPU, SPSA) trong giới hạn đó; ≤ 10 luồng + GPU; đĩa ≤ 40 GB.
- Chưa có lệnh của tôi thì chỉ đọc, phân tích, sửa code, không chạy nặng.

## 5. Đường dẫn và lưu trữ
- Chỉ ghi trong `CLP_engine\Kijin`; không đụng Ryuugin hay mã nội bộ Homei.
- Tài liệu: `Kijin\external\research`, `Kijin\external\{Stockfish,Pikafish,nnue-pytorch}`.
- Ván thử: `Kijin\games`. **Chỉ** LPGF bài cuối cùng được đặt ở
  `E:\all-code\Code1\CLP_dataset\selfplay\Arena\Kijin vs Homei`.
- Báo cáo: **cuối mỗi lô** (`/kijin-report`, cập nhật `Kijin.md`; chỉ thêm dòng Kijin vào Engineimproving, không xóa mục engine khác).

## 6. Cách làm việc
- Tự quyết kỹ thuật, không hỏi kiến trúc; chỉ hỏi về luật, tài nguyên, quyền.
- Báo tiến độ qua: tin nhắn trả lời, `Kijin.md`, và thông báo đẩy.
