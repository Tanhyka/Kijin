# S1 — Bước chuẩn bị (Evaluator), 2026-11-30

- Repo HEAD lúc chuẩn bị: `79b5475` (chỉ thêm tài liệu contract sau `cf68e29`); chưa có commit sửa nào.
- `git status --short`: `?? .claude/agents/kijin-evaluator.md`, `?? reports/gate_B1B2f_20261130.log(.err)`, `?? reports/gensfen_gen1_20261130.log`, `?? reports/sprint/S1_evidence/`.
- `py -3.12 -I tools/window.py` lúc 15:08: `OPEN hard_left=10315s` (đến 18:00); lúc 15:10 trước C5: `OPEN hard_left=10168s`.

## 1. Nguồn baseline (G1)
- `git archive --format=tar cf68e29` → giải nén vào `src_cf68e29/` (xóa thư mục cũ từ 14:21, giải nén lại 15:08; 131 tệp).
- `src_cf68e29\tools\build.bat clang` → `build_clang_cf68e29.log`; `src_cf68e29\tools\build.bat msvc` → `build_msvc_cf68e29.log`. Cả hai mã thoát 0 (15:08:26 → 15:08:39), thư mục build mới hoàn toàn.

## 2. SHA-256 (`sha256_prep.txt`)
| Exe | SHA-256 |
| :--- | :--- |
| `release/Kijin_v1-5.exe` | `A3DBED62FF9A19761B2EC7DFDD69E59C11FA44645B2C0275A6BD9F8F335025F9` |
| `src_cf68e29/build-clang/kijin.exe` | `87B162B7B16828F0D6CA0CDE779DA1A968B85AD6D96307A59BA01A61E013392C` |
| `src_cf68e29/build-msvc/kijin.exe` | `BDFCA568657437A3A459B1889195845A36C5F9E88066121873E1E9BEB6A43597` |
| `opponents/Homei_v4-7.exe` | `88CB295BD748C254D94FDCA22E8199354DAF2B93DB72633B65DC271CBCC590EC` (= bản gốc `All engine release\Homei_v4-7.exe`) |

## 3. Bench (15:09:07 → 15:09:19; lệnh: `cmd /c "<exe> < cmd_benchN.txt"`, tệp lệnh `x` / `bench N` / `quit`)
| Build | Lệnh | Nút | NPS (tham khảo) | Log |
| :--- | :--- | ---: | ---: | :--- |
| clang `cf68e29` | bench 5 | 1 373 505 | 791 963 | `bench5_clang_cf68e29.log` |
| clang `cf68e29` | bench 6 | 5 850 788 | 757 425 | `bench6_clang_cf68e29.log` |
| MSVC `cf68e29` | bench 5 | 1 373 505 | 526 954 | `bench5_msvc_cf68e29.log` |

## 4. Cảnh báo D1 (`count_warnings.py`, khóa duy nhất `tệp:dòng:mã`)
- clang: **3** — `main.cpp:284`, `main.cpp:285`, `main.cpp:318` (`-Wdeprecated-declarations`, fopen). `warnings_clang_cf68e29.txt`.
- MSVC: **4** — `main.cpp:284/285/318:C4996`, `search.cpp:436:C4701`. `warnings_msvc_cf68e29.txt`.

## 5. Homei v4-7 (B10)
- Sao đúng một tệp vào `opponents/Homei_v4-7.exe` (trước đó chưa có).
- `py -3.12 -I tools/probe_engine.py opponents/Homei_v4-7.exe --threads 4 --hash 256` → `probe_v47.log` (có sách: trả lời ≈ 0 ms). Với `--nobook` → `probe_v47_nobook.log`: movetime 150 → 135,9 ms; 1000 → 985,7 ms; 6 s + 0,4 s → 648,8 ms; byoyomi 0,4 s → 325,5 ms.
- Bắt tay đầy đủ (`handshake_dump.py` → `handshake_v47.log`): options Depth, Nodes, MultiPV, Threads, Hash, OwnBook (mặc định 1), BookDepth, BookRandom, BookFile, **UseNNUE (mặc định 1)**, **NNUEFile (mặc định rỗng)**.
- Ván thăm dò: `py -3.12 -I tools/match.py --a release/Kijin_v1-5.exe --b opponents/Homei_v4-7.exe --tc 150 --games 2 --threads 4 --hash 256 --concurrency 1 --light --name S1_probe_v47` (15:09:55 → 15:10:27): 1-1-0, kết thúc bằng chiếu hết, không sự cố → `probe_v47_match.log`, `probe_v47_summary.json`.
- **Quyết định tham số v4-7:** không `--b-nnue` (engine chạy bình thường không cần mạng; `match.py` không gửi `UseNNUE`/`NNUEFile`), `OwnBook=1`, Threads 4, Hash 256. Không có giả định về mạng.

## 6. Baseline C5
- Hạt giống: `secrets.randbelow(10**6)` = **813014**.
- Lệnh: `py -3.12 -I tools/match.py --a release/Kijin_v1-5.exe --b opponents/Homei_v4-7.exe --tc 150 --games 60 --threads 4 --hash 256 --concurrency 1 --openings data/openings/ladder.txt --seed 813014 --name S1_C5_baseline` (không `--stop-los/--fast-pass/--minutes`).
- Giờ: 15:10:37 → 15:36:31 (+07:00), mã thoát 0 (`C5_baseline_times.txt`, `C5_baseline_match.log`). Máy không chạy việc nặng khác trong lúc đấu.
- Kết quả: **14-46-0, score 0,2333**, Elo −206,7 (CI95 −336 … −115), LOS 0,0, pentanomial [17, 0, 12, 0, 1].
- G3 (`validate_g3.py` → `C5_baseline/g3_validation.txt`): 60/60 ván trong `games_detail`; 0 startup failure; mọi ván plies > 0; 0 sự cố bên A; 0 sự cố bên B; max_ms A = 143,1 ms (max(A − 150) = −6,9 ms), B = 143,4 ms. Mọi ván kết thúc bằng chiếu hết. **Hợp lệ.**
- `summary.json` sao vào `C5_baseline/summary.json`; kỳ phổ ở `games/S1_C5_baseline/`.
