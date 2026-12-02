# Thiết kế NNUE cho Kijin (bản nháp, 2026-11-28)

Tự thiết kế cho Kijin, dựa trên kiến thức công khai: Stockfish/nnue-pytorch (HalfKA), YaneuraOu (HalfKP, phần quân trong tay). Không dựa vào Homei.

## Đặc trưng (input)
Góc nhìn của từng bên (perspective): bàn cờ được lật 180° cho XANH, để "bên mình" luôn ở dưới và hướng tiến là hướng lên.

| Nhóm | Mã hóa | Số đặc trưng |
| :--- | :--- | :--- |
| Quân đỉnh trên bàn | (bên, loại ≠ Vương, hướng hiệu dụng, ô); hướng chỉ tính với quân xoay được: T, S, K, X, B ×4, L, P ×1 | 2 × (5×4 + 2) × 81 = 3 564 |
| Quân bị chôn trong Đội | (bên, loại, tầng 1 hoặc tầng ≥2, ô); bỏ qua hướng | 2 × 7 × 2 × 81 = 2 268 |
| Chiều cao Đội | (bên, ô) với Đội ≥ 2; ≥ 4 | 2 × 2 × 81 = 324 |
| Quân trong tay (tù binh) | dạng "nhiệt kế": (bên, loại, số lượng ≥ k), k = 1..giới hạn (B: 1..10; T/S/K/X: 1..4; L/P: 1..2) | 2 × (10 + 4×4 + 2×2) = 60 |
| Dự bị tiền trận | (bên, L/P còn trong dự bị) | 4 |
| Vua đối phương | (ô vua đối phương) | 81 |

Mỗi nhóm được nhân với **king bucket** của vua bên mình: chia 81 ô thành ~12 vùng (đối xứng trái–phải → gộp bằng cách lật gương khi vua ở nửa phải). Tổng đầu vào khoảng 12 × 6 300 ≈ 76 000, rất thưa (≈ 40–80 đặc trưng bật mỗi thế).

## Mạng
- Feature transformer `76k → 256` mỗi góc nhìn (int16, cập nhật tăng dần khi đi quân; với Đội, một nước đi làm thay đổi ≤ ~6 đặc trưng/ô + tay).
- Ghép 2 góc nhìn → 512 → ClippedReLU / SCReLU → `16 → 32 → 1`, có **layer stack** chọn theo số quân trong tay hai bên (4–8 bucket), vì độ "sắc" của thế cờ phụ thuộc mạnh vào số quân có thể thả.
- Lượng tử hóa kiểu Stockfish: FT int16, các tầng sau int8 + int32 bias. AVX2.

## Dữ liệu và huấn luyện
- Gen0: `gensfen` bằng Kijin HCE (20k nút/nước, 8 ply ngẫu nhiên sau tiền trận), nhãn = điểm search + kết quả ván (λ blending 0.7–1.0).
- Các thế hệ sau: Kijin NNUE tự sinh, tăng độ sâu/nút; thêm thế từ các trận Kijin–Homei (nhãn chấm lại bằng Kijin).
- Huấn luyện PyTorch trên GTX 1060 6 GB: batch 16k, Ranger/Adam, loss WDL-sigmoid trên điểm cp/kết quả; dữ liệu dạng nhị phân (đổi từ `lppn|score|result`).
- Mục tiêu dữ liệu: gen0 ≥ 20–50 triệu thế, các thế hệ sau ≥ 100 triệu (giới hạn 40 GB → nén nhị phân ~32 byte/thế).

## Kiểm chứng
- Parity Python (float) vs C++ (quantized) trên ≥ 10 000 thế.
- Kiểm tra cập nhật tăng dần = tính lại từ đầu sau chuỗi nước ngẫu nhiên (giống selfcheck hash).
- Mỗi mạng qua `/kijin-gate` với bản HCE / mạng trước.
