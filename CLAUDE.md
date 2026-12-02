# Kijin — engine Cờ Long Phượng (CLP)

Mục tiêu duy nhất: **đánh bại `Homei_v4-9.exe`** theo đúng điều kiện ở mục 2 (mục tiêu cũ v4-6_nnue đã bỏ; xem thêm `reports/goal_v4-9_prompt.md`). Chỉ báo người dùng khi đạt mục tiêu, khi bị chặn bởi quyền / tài nguyên / luật, hoặc khi bế tắc (5 vòng liên tiếp không tăng Elo).

## 1. Ranh giới bắt buộc
- **Chỉ được tạo/sửa/xóa file bên trong `E:\all-code\Code1\CLP_engine\Kijin`.** Mọi thứ khác trong `E:\all-code\Code1` chỉ được đọc hoặc sao chép vào Kijin, không bao giờ ghi.
- **Homei là hộp đen.** Tuyệt đối không mở `CLP_engine\Homei` (mã nguồn, sách, mạng, `openings.txt`, `ref`), không đọc phần kỹ thuật trong `Homei.md` / `Engineimproving.md` (chỉ dùng bảng Elo để xếp bậc), không dùng tài sản do Homei tạo (`ColongphuongGUI\books\homei_v45_book.json`, `CLP_dataset\selfplay`). Chỉ dùng các file exe trong `opponents/` (bản sao từ `CLP_engine\All engine release`).
  - Được: đánh trận; phân tích ván Kijin thua; đưa thế cờ từ trận Kijin–Homei vào dữ liệu train (**nhãn do Kijin tự chấm**); xây sách khai cuộc chống Homei từ các ván đó.
  - Không được: dùng Homei chấm điểm / gán nhãn thế cờ (chưng cất).
- **Không dùng Ryuugin** (`CLP_engine\Ryuugin`): không đọc, không sao chép. Ngoại lệ duy nhất: `ref/cpp-CLP` (bản sao `cpp-CLP-main`), chỉ dùng làm trọng tài đối chiếu, không đưa mã vào engine.
- Lõi luật của Kijin tự viết. Search, lượng giá, NNUE được phép **sao chép và điều chỉnh mã nguồn** từ `external/` (Stockfish, Pikafish, nnue-pytorch) và `E:\all-code\Code1\Docs\all reference sources\Shogi engine\` (YaneuraOu, Fairy-Stockfish, apery, apery_rust, elmo, Gikou, bonanza, dlshogi...) — người dùng cho phép 2026-12-02. Kijin phát hành **GPL-3.0** nên tương thích với Stockfish/YaneuraOu; với mã không GPL, ghi nguồn và giữ đúng giấy phép. Được sửa mọi phần của Kijin, kể cả viết lại.
- Tài liệu nghiên cứu: `external/research/` (và báo cáo cũ ở `reports/oldreport/`).

## 2. Điều kiện chiến thắng (người dùng chốt, không tự ý đổi)
- **Mục tiêu cuối cùng: Homei_v4-9.exe** (thay Homei_v4-6_nnue.exe).
- Trận quyết định (Mốc 5, người dùng đổi 2026-12-02): **200 ván mỗi mức** vs Homei_v4-9 ở 3 mức thời gian: **150 ms/nước**, **đồng hồ 6 s + 0.4 s byoyomi**, **1 s/nước**. Kijin **thắng** khi: ít nhất **1 mức** có tỉ lệ thắng **> 60%** (hòa tính nửa ván) **và không thua ở mức nào** (cả 3 mức tỉ lệ ≥ 50%). Trận thử nhỏ: **40 ván** ở 150 ms; > 60% thì mới mở rộng.
- Bế tắc: 5 vòng liên tiếp không tăng Elo → dừng và hỏi người dùng.
- Lối chơi và sách khai cuộc của Kijin phải **khác Homei** (không sao chép dòng khai cuộc của Homei).
- LPGF: ván thử ở `games/`; **chỉ** ván của trận quyết định cuối cùng được đặt ở `E:\all-code\Code1\CLP_dataset\selfplay\Arena\Kijin vs Homei` (ngoại lệ ghi ngoài Kijin do người dùng cho phép 2026-12-02).
- Cả hai engine **4 luồng**, **Hash 256 MB**. Homei v4-9 (`opponents/Homei_v4-9.exe`, bản sao từ `CLP_engine\Homei\Engine release`, người dùng chỉ định 2026-11-30): `OwnBook=1`, **không có file NNUE** (người dùng xác nhận 2026-11-30: v4-9 chưa có NNUE; chạy với mặc định, không truyền `--b-nnue`). Chỉ `Homei_v4-6_nnue` dùng `opponents/homei_v46_gen1.nn`. Kijin được dùng sách riêng.
- **Mốc 1–4 đã bỏ** (người dùng 2026-12-02): chỉ đo tiến độ bằng trận với Homei_v4-9.
- Khi có phiên bản Kijin mới đã đo với v4-9 (và khi đạt mục tiêu): **cập nhật Elo của Kijin** vào `E:\all-code\Code1\CLP_engine\CLP_engine_manager\Engineimproving.md` (chỉ bảng Elo) và cập nhật bản sao `CLP_engine_manager\Kijin.md` (cạnh `Homei.md`). Đây là 2 ngoại lệ ghi ngoài Kijin do người dùng cho phép 2026-11-30.
- Khai cuộc trộn 3 hạng mục: **Startpos** + **thế cân bằng do Kijin tự sinh** (thay `openings.txt` của Homei) + **thế từ ván người thật HvH** (`CLP_dataset\LPGF\HvH`). Mỗi thế đánh 2 ván đổi màu.
- **1 ván một lúc** trong trận quyết định.
- Đã kiểm chứng (2026-11-28, `tools/probe_engine.py`): Homei nhận `go ... camtime/xanhtime/caminc/xanhinc/camperiod/xanhperiod` và tôn trọng byoyomi.

## 3. Quyền dùng máy
- **Việc nặng** (self-play, train GPU, trận dài, SPSA) **chỉ chạy khi người dùng nhắn rõ** (từ 2026-12-02 bỏ khung giờ Thứ 2–6; không còn chạy tự động, tác vụ `kijin-daily-run` đã tắt). Khi bắt đầu, người dùng nêu giới hạn thời gian của phiên chạy; hết giờ đó phải dừng. Chưa có lệnh thì chỉ đọc, phân tích, sửa code. Được chạy dài (self-play, train GPU, SPSA) trong giới hạn đó. `tools/window.py` không còn là điều kiện bắt buộc.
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
| `Kijinengine/engine/` | Mã nguồn C++20 của Kijin (CMake) — `src/`, `tests/` |
| `Kijinengine/build/` | Thư mục build: `build-msvc`, `build-clang`, `build-asan`, `build-pgo*`, `build-ref` (không lên git) |
| `tools/` | Trọng tài trận đấu, SPRT/SPSA, sinh dữ liệu, huấn luyện, khung giờ |
| `ref/` | Tài liệu luật + trọng tài tham chiếu (chỉ đọc) |
| `opponents/` | Bản sao 20 exe Homei + `homei_v46_gen1.nn` (không lên git) |
| `data/openings/` | Bộ khai cuộc 3 hạng mục |
| `data/selfplay/`, `data/train/` | Dữ liệu self-play / shard train (không lên git) |
| `networks/` | Mạng `.nn` / checkpoint `.pt` (không lên git) |
| `release/` | Các bản exe đã phát hành (không lên git) |
| `games/` | Kỳ phổ LPGF các trận (không lên git) |
| `reports/` | Báo cáo từng lô / mốc (lên git). Tài liệu nghiên cứu ở `external/research/`; báo cáo cũ ở `reports/oldreport/` |
| `external/` | Repo tham khảo đã clone (không lên git) |

## 7. Quy ước làm việc
- Mỗi thay đổi về sức mạnh phải qua **cổng SPRT** (`/kijin-gate`) với bản Kijin trước; chỉ giữ thay đổi đạt; thay đổi bị bỏ ghi vào `reports/rejected.md`.
- Mỗi thay đổi chạm movegen / make-unmake / hash / luật / giao thức → `kijin-rules-auditor` phải chạy perft đối chiếu trước khi build bản phát hành.
- Tên phiên bản: `Kijin_v<major>-<minor>` bắt đầu từ `Kijin_v1-0`; exe lưu ở `release/`.
- Cuối mỗi lô: `reports/YYYY-MM-DD_<tên-lô>.md` + cập nhật `Kijin.md`. `Engineimproving.md`: được tự thêm dòng Elo của Kijin (người dùng cho phép 2026-12-02), không xóa/sửa mục engine khác. `CLP_engine_report.md`: chỉ soạn sẵn đoạn văn để người dùng tự dán.
- Tài liệu viết tiếng Việt; comment trong code viết tiếng Anh.
- Commit git cục bộ sau mỗi mốc đã kiểm chứng.

## 8. Agent & Skill
Agents (`.claude/agents/`): `kijin-engine-dev`, `kijin-rules-auditor`, `kijin-researcher`, `kijin-nnue-trainer`, `kijin-match-referee`, `kijin-loss-analyst`.
Skills (`.claude/skills/`): `kijin-build`, `kijin-gate`, `kijin-ladder`, `kijin-train`, `kijin-report`, `kijin-window`.
Chỉ được nạp khi phiên Claude Code mở với thư mục làm việc là `CLP_engine\Kijin`.
