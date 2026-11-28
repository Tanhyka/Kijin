# Thay đổi bị bỏ (Kijin)

| Ngày | Ý tưởng | Kết quả | Lý do / ghi chú |
| :--- | :--- | :--- | :--- |
| 2026-11-28 | Qsearch: thêm nước chiếu yên tĩnh ở ply đầu và tìm tiếp nước thoát | bench vị trí 1: 4.1M → 10.8M nút ở độ sâu 6 | Cây nổ (thả quân chiếu rất nhiều); chưa gate |
| 2026-11-28 | Qsearch: chỉ phát hiện chiếu hết 1 nước (gen_legal cho mỗi nước chiếu) | NPS ~20k (từ ~250k) | Quá đắt; cần bộ sinh nước thoát chiếu riêng (king moves → bắt quân chiếu → chặn/thả) có thoát sớm |
