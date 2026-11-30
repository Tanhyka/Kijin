# Kijin — engine Cờ Long Phượng (CLP)

Mục tiêu duy nhất: **đánh bại `Homei_v4-6_nnue.exe` + `homei_v46_gen1.nn`** theo đúng điều kiện ở mục 2. Chỉ báo người dùng khi đạt mục tiêu, hoặc khi bị chặn bởi quyền / tài nguyên / luật.

## 1. Ranh giới bắt buộc
- **Chỉ được tạo/sửa/xóa file bên trong `E:\all-code\Code1\CLP_engine\Kijin`.** Mọi thứ khác trong `E:\all-code\Code1` chỉ được đọc hoặc sao chép vào Kijin, không bao giờ ghi.
- **Homei là hộp đen.** Tuyệt đối không mở `CLP_engine\Homei` (mã nguồn, sách, mạng, `openings.txt`, `ref`), không đọc phần kỹ thuật trong `Homei.md` / `Engineimproving.md` (chỉ dùng bảng Elo để xếp bậc), không dùng tài sản do Homei tạo (`ColongphuongGUI\books\homei_v45_book.json`, `CLP_dataset\selfplay`). Chỉ dùng các file exe trong `opponents/` (bản sao từ `CLP_engine\All engine release`).
  - Được: đánh trận; phân tích ván Kijin thua; đưa thế cờ từ trận Kijin–Homei vào dữ liệu train (**nhãn do Kijin tự chấm**); xây sách khai cuộc chống Homei từ các ván đó.
  - Không được: dùng Homei chấm điểm / gán nhãn thế cờ (chưng cất).
- **Không dùng Ryuugin** (`CLP_engine\Ryuugin`): không đọc, không sao chép. Ngoại lệ duy nhất: `ref/cpp-CLP` (bản sao `cpp-CLP-main`), chỉ dùng làm trọng tài đối chiếu, không đưa mã vào engine.
- Lõi luật, search, lượng giá, NNUE của Kijin đều **tự viết**. Tham khảo kỹ thuật từ `external/` (Stockfish, nnue-pytorch) và `E:\all-code\Code1\Docs\all reference sources\Shogi engine\` (YaneuraOu, Fairy-Stockfish, apery, apery_rust, elmo, Gikou, bonanza, dlshogi...). Tôn trọng giấy phép: học ý tưởng, không chép nguyên khối mã GPL vào Kijin trừ khi Kijin cũng phát hành GPL-3.0 (Kijin chọn **GPL-3.0** để được phép tham khảo sát Stockfish/YaneuraOu).

## 2. Điều kiện chiến thắng (người dùng chốt, không tự ý đổi)
- **Mục tiêu cuối cùng: Homei_v4-9.exe** (thay Homei_v4-6_nnue.exe).
- Trận quyết định **500 ván** (Mốc 5): Kijin phải **thắng ≥ 400 ván** (thua + hòa ≤ 100) vs Homei_v4-9, ở **cả 3** mức thời gian: **150 ms/nước**, **đồng hồ 6 s + 0.4 s byoyomi**, **1 s/nước**.
- Cả hai engine **4 luồng**, **Hash 256 MB**. Homei v4-9 (`opponents/Homei_v4-9.exe`, bản sao từ `CLP_engine\Homei\Engine release`, người dùng chỉ định 2026-11-30): `OwnBook=1`, **không có file NNUE** (người dùng xác nhận 2026-11-30: v4-9 chưa có NNUE; chạy với mặc định, không truyền `--b-nnue`). Chỉ `Homei_v4-6_nnue` dùng `opponents/homei_v46_gen1.nn`. Kijin được dùng sách riêng.
- **Mốc 1–4** (v3-2, v4-1, v4-4, v4-6_nnue): vượt qua theo luật bậc thang thường (`tools/ladder.py`). **Mốc 5** = điều kiện thắng ở trên với Homei_v4-9.
- Khi qua mỗi mốc 1–4 (và 5): **cập nhật Elo của Kijin** vào `E:\all-code\Code1\CLP_engine\CLP_engine_manager\Engineimproving.md` (chỉ bảng Elo) và cập nhật bản sao `CLP_engine_manager\Kijin.md` (cạnh `Homei.md`). Đây là 2 ngoại lệ ghi ngoài Kijin do người dùng cho phép 2026-11-30.
- Khai cuộc trộn 3 hạng mục: **Startpos** + **thế cân bằng do Kijin tự sinh** (thay `openings.txt` của Homei) + **thế từ ván người thật HvH** (`CLP_dataset\LPGF\HvH`). Mỗi thế đánh 2 ván đổi màu.
- **1 ván một lúc** trong trận quyết định.
- Đã kiểm chứng (2026-11-28, `tools/probe_engine.py`): Homei nhận `go ... camtime/xanhtime/caminc/xanhinc/camperiod/xanhperiod` và tôn trọng byoyomi.

## 3. Quyền dùng máy
- **Việc nặng** (self-play, train GPU, trận dài, SPSA) chỉ chạy **thứ 2 → thứ 6, 00:01 → 18:00**; sau 18:00 không bắt đầu đơn vị việc mới, phải dừng hẳn trước **20:00**. **Thứ 7, chủ nhật không chạy việc nặng.** Mọi job nặng phải gọi `tools/window.py` (`can_start()` / `must_stop()`).
- Tối đa **10 / 12 luồng + GPU**. Một trận 4+4 luồng chiếm 8 luồng → chỉ còn 2 luồng cho việc khác.
- Dung lượng Kijin ≤ **40 GB** (ổ E). Xoay vòng dữ liệu cũ khi gần chạm hạn mức.
- Việc nhẹ (đọc, viết code, build, unit test, perft, bench ngắn) làm bất cứ lúc nào.

## 4. Công cụ
- C++20: MSVC 14.44 (VS Build Tools 2022) và **clang-cl** (`C:\Program Files\LLVM\bin`), **Ninja**, **CMake**. Bản phát hành: AVX2 + PGO.
- Python **3.12** (`py -3.12`): torch 2.5.1+cu124 (CUDA chạy trên GTX 1060 6 GB). `python` mặc định là 3.14 không có torch — luôn gọi `py -3.12`.
- Git + `gh`. Repo GitHub **công khai** (người dùng tạo và gửi link); **chỉ push khi người dùng yêu cầu**. Không đưa exe/.nn/.pt/dữ liệu lên git.

## 5. Tài liệu chuẩn (bản sao trong `ref/`)
- `ref/rule.md` — bộ luật; `ref/CLP_ep1.md` — giao thức `clp-ep 1` (bắt tay bằng `clp 1`); `ref/mate.md` — 4 thế mate bắt buộc.
- `ref/gui/engine/` — bản sao trọng tài Python của ColongphuongGUI (`rules.py`, `board.py`, `pieces.py`, `lppn.py`, `game.py`, `protocol.py`...). Không cần PyQt6 nếu không import `client.py`.
- `ref/cpp-CLP/` — lõi luật C++ tham chiếu (chậm, chỉ để đối chiếu perft).

## 6. Cấu trúc thư mục
| Thư mục | Vai trò |
| :--- | :--- |
| `engine/` | Mã nguồn C++20 của Kijin (CMake) — `src/`, `tests/` |
| `tools/` | Trọng tài trận đấu, SPRT/SPSA, sinh dữ liệu, huấn luyện, khung giờ |
| `ref/` | Tài liệu luật + trọng tài tham chiếu (chỉ đọc) |
| `opponents/` | Bản sao 20 exe Homei + `homei_v46_gen1.nn` (không lên git) |
| `data/openings/` | Bộ khai cuộc 3 hạng mục |
| `data/selfplay/`, `data/train/` | Dữ liệu self-play / shard train (không lên git) |
| `networks/` | Mạng `.nn` / checkpoint `.pt` (không lên git) |
| `release/` | Các bản exe đã phát hành (không lên git) |
| `games/` | Kỳ phổ LPGF các trận (không lên git) |
| `reports/` | Báo cáo từng lô / mốc (lên git) |
| `external/` | Repo tham khảo đã clone (không lên git) |

## 7. Quy ước làm việc
- Mỗi thay đổi về sức mạnh phải qua **cổng SPRT** (`/kijin-gate`) với bản Kijin trước; chỉ giữ thay đổi đạt; thay đổi bị bỏ ghi vào `reports/rejected.md`.
- Mỗi thay đổi chạm movegen / make-unmake / hash / luật / giao thức → `kijin-rules-auditor` phải chạy perft đối chiếu trước khi build bản phát hành.
- Tên phiên bản: `Kijin_v<major>-<minor>` bắt đầu từ `Kijin_v1-0`; exe lưu ở `release/`.
- Cuối mỗi lô: `reports/YYYY-MM-DD_<tên-lô>.md` + cập nhật `Kijin.md`. Với `Engineimproving.md` / `CLP_engine_report.md`: chỉ soạn sẵn đoạn văn để người dùng tự dán.
- Tài liệu viết tiếng Việt; comment trong code viết tiếng Anh.
- Commit git cục bộ sau mỗi mốc đã kiểm chứng.

## 8. Agent & Skill
Agents (`.claude/agents/`): `kijin-engine-dev`, `kijin-rules-auditor`, `kijin-researcher`, `kijin-nnue-trainer`, `kijin-match-referee`, `kijin-loss-analyst`.
Skills (`.claude/skills/`): `kijin-build`, `kijin-gate`, `kijin-ladder`, `kijin-train`, `kijin-report`, `kijin-window`.
Chỉ được nạp khi phiên Claude Code mở với thư mục làm việc là `CLP_engine\Kijin`.
