---
name: kijin-report
description: Viết báo cáo kết thúc lô hoặc mốc cho Kijin, cập nhật Kijin.md và soạn sẵn đoạn văn để người dùng tự dán vào Engineimproving.md / CLP_engine_report.md. Dùng ở cuối mỗi lô hoặc khi có phiên bản mới.
---

# Báo cáo Kijin

1. Tạo `reports/YYYY-MM-DD_<tên-lô>.md` (tiếng Việt):
   - Mục tiêu lô, các thay đổi đã thử (giữ / bỏ, kèm kết quả SPRT), phiên bản phát hành.
   - Số liệu: NPS, depth bench, Elo nội bộ, kết quả bậc thang / trận kiểm tra với Homei (W/L/D, %, Elo ± CI, LOS, timeout/illegal), dung lượng dữ liệu, giờ máy đã dùng.
   - Bước tiếp theo.
2. Cập nhật `Kijin.md`: bảng phiên bản, bảng bậc thang, trạng thái hiện tại.
3. Thêm thay đổi bị bỏ vào `reports/rejected.md`.
4. Soạn sẵn đoạn văn cho `Engineimproving.md` và `CLP_engine_report.md` vào cuối báo cáo (mục "Đoạn để dán") — **không tự sửa** hai file đó (nằm ngoài Kijin).
5. Commit git cục bộ (không push trừ khi người dùng bảo).
