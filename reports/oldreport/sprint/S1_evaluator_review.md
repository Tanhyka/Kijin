# S1 — Phản biện contract của Evaluator

- **Contract được phản biện:** `reports/sprint/S1_contract.md` (bản 2, 2026-11-30).
- **Người viết:** `kijin-evaluator`, 2026-11-30 (thứ Hai), ~14:50–15:30. `tools/window.py` báo OPEN.
- **Cách làm:** đọc hết contract, mã liên quan (`main.cpp`, `protocol.cpp`, `search.cpp` phần thời gian, `CMakeLists.txt`, `match.py`, `audit_rules.py`, `ladder.py`, `window.py`) và chạy các kiểm tra nhẹ (mỗi lệnh < 2 phút). Không chạy trận, không audit lớn, không sửa mã.
- **Ràng buộc §10 giữ nguyên:** A3 ≥ 8 mục, C3 NPS ≥ 97 %, B10/C5 với Homei v4-7, B8 + B9 đủ cho tương tranh (không TSan), lỗi thiết kế → "Nợ kỹ thuật" có chấp thuận. Mọi đề xuất dưới đây chỉ **làm chặt** hoặc **làm rõ**; chỗ nào có thể bị hiểu là nới thì ghi rõ và để người dùng quyết.

## 1. Bảng khả thi của các lệnh "Kiểm chứng"

| # | Lệnh / giả định | Kiểm bằng cách | Kết quả |
| :--- | :--- | :--- | :--- |
| 1 | Baseline commit `cf68e29` | `git log --oneline -6` | **OK**: `cf68e29` = HEAD hiện tại. Cây làm việc có tệp chưa theo dõi (`reports/sprint/`, log, `kijin-evaluator.md`); không có thay đổi mã. |
| 2 | `release/Kijin_v1-5.exe` = bản của `cf68e29` | thời điểm tệp (11:44) so với commit `f476036` (13:06, đổi gensfen/features trong `main.cpp`) và `cf68e29` (14:21) | **OK có ghi chú**: exe phát hành **trước** `f476036`, nên khác HEAD ở lệnh dev `gensfen`/`features`; `bench 5` bằng nhau (dòng 4). A5/C1/D1 phải dùng bản **build từ `cf68e29`**, không dùng `release/Kijin_v1-5.exe`, làm baseline mã. |
| 3 | `tools\build.bat clang` / `msvc` | đọc `build.bat` | **OK**: nhận `clang`/`msvc`, ra `build-clang\kijin.exe` / `build-msvc\kijin.exe`. **VẤN ĐỀ nhỏ**: build tăng dần (không xóa thư mục), nên "build sạch" và đếm cảnh báo (D1) cần xóa thư mục build trước. `build-msvc\kijin.exe` hiện có là bản cũ (28/11, chưa có lệnh `bench`, in `error unknown command`). |
| 4 | Cờ cảnh báo clang-cl "`-Wall -Wextra`" (dòng Baseline, D1) | đọc `engine/CMakeLists.txt` | **VẤN ĐỀ (câu chữ)**: clang-cl làm CMake đặt `MSVC=TRUE`, nên **cả hai** trình biên dịch dùng nhánh `/W4 /permissive-`; nhánh `-Wall -Wextra` chỉ chạy cho clang/gcc kiểu GNU, không dùng trên máy này. |
| 5 | `audit_rules.py … --random --seed --hvh --cpp` | `--help`; chạy `build-clang\kijin.exe --random 20 --seed 5 --cpp build-ref\clp_core_check.exe` | **OK**: đủ tham số; 2,3 s, `positions=24 cpp_checked=24 failures=0 PASS`; 4 thế mate luôn chạy; thư mục HvH có **238** tệp `.lpgf`. **VẤN ĐỀ (câu chữ)**: B2 ghi `build/kijin.exe`, đường dẫn này không tồn tại (đúng là `build-clang\kijin.exe` / `build-msvc\kijin.exe`). `CppRef.legal` có thể trả `None` (bỏ qua thế) mà không tính là lỗi. |
| 6 | `build-ref/clp_core_check.exe` | `ls` | **OK**: có. |
| 7 | Lệnh dev `perft`, `selfcheck`, `mate1check`, `bench`, `search` | đọc `main.cpp`; chạy `perft 4`, `selfcheck 50`, `mate1check 20` | **OK**: có đủ; perft 4 = 26 244. **VẤN ĐỀ**: (a) `random_walk` in `FAIL …` rồi `return`, chương trình vẫn **thoát mã 0** ⇒ "mã thoát 0" ở B3 không phân biệt được PASS/FAIL. (b) Dòng giả `x` luôn in `error unknown command` ⇒ "không in lỗi" ở B3 trượt oan nếu đọc nguyên văn. (c) `mate1check 20` cho `mated_children=0 mate_nodes=0`, tức N nhỏ thì kiểm rỗng. (d) Lệnh dev `search`/`bench` tạo `Engine` mới, **không có cách đặt Threads** ⇒ "Threads=4 … `search 200`" ở B8 **không chạy được** bằng lệnh dev; phải dùng giao thức. |
| 8 | `selfcheck` đã kiểm Zobrist? | đọc `verify_node` | **OK**: đã so `compute_key()` với key tăng dần sau mỗi nước và sau unmake. B4 phải kiểm **thêm** phần mà selfcheck không kiểm (đủ thành phần khóa), nếu không B4 chỉ lặp lại B3. |
| 9 | Giao thức: `go movetime / camtime xanhtime caminc xanhinc camperiod xanhperiod / infinite / depth / nodes`, `stop`, `isready`, `clp 1` | đọc `protocol.cpp` | **OK**: đủ token. Ghi chú: giao thức chỉ nhận `position state64 <json>`, **không có** `position … moves` và không nhận LPPN trực tiếp ⇒ câu chữ R4 ("`position ... moves`") và B5 ("chuỗi LPPN hỏng") cần làm rõ. `isready` trong lúc `go infinite` sẽ chờ search xong (chờ vô hạn) — hành vi thiết kế, B5 phải tính đến. Tùy chọn `OwnBook` có nhưng engine không dùng (không có sách) ⇒ thế đầu không bị sách làm rỗng phép đo thời gian. |
| 10 | Thời gian thực tế (B6) | `py -3.12 -I tools/probe_engine.py release\Kijin_v1-5.exe --threads 4 --hash 256` | **OK**: movetime 150 → 103 ms; 1000 → 987 ms; 6 s + 0,4 s nước đầu → 360 ms; chỉ byoyomi 0,4 s → 285 ms. **Rủi ro**: theo `search.cpp` (dòng ~633–641) ở camtime 6000 + period 400 thì soft ≈ 585 ms, **hard ≈ 1 885 ms**; ngưỡng "≤ 0,5 s" không phải giới hạn thiết kế, chỉ đúng nhờ điều kiện dừng `ms*2 > soft`. |
| 11 | `match.py --seed --threads --hash --concurrency --b-nnue`, tc `6000+400b` | đọc `argparse` + `parse_tc` | **OK**: đủ tham số (và `--b-book` mặc định 1); `6000+400b` → clock main 6000, byo 400; 4+4 luồng × 1 = 8 ≤ `MAX_THREADS` 10. **VẤN ĐỀ**: (a) docstring hứa `--resume` nhưng **không có** tham số này; cửa sổ đóng ⇒ trận dừng dở, chạy lại thì chỉ số ván bắt đầu từ 0 (lặp lại cùng khai cuộc). (b) Lỗi khởi động engine ⇒ ván ghi **"D" (hòa)** lý do `startup failure`, **không** được đếm vào `crashes`. (c) `returned no move` không vào bộ đếm nào. (d) `timeouts/illegal/crashes` đếm **cả hai bên**, không tách A/B. (e) `TOL_MS = 100` nằm trong tệp thuộc phạm vi sửa (R9). (f) Kết quả ghi vào `games/<name>/` — ngoài `reports/sprint/`. |
| 12 | ASan/UBSan với clang-cl | tìm `clang_rt.asan*` trong `C:\Program Files\LLVM\lib\clang\23\lib\windows`; build thử `t.cpp` với `clang-cl /O1 /MD -fsanitize=address,undefined` | **OK có điều kiện**: có `clang_rt.asan_dynamic-x86_64.dll/.lib`, `ubsan_standalone*`; chương trình thử báo đúng cả `runtime error: index 4 out of bounds` (UBSan) và `stack-buffer-overflow` (ASan). Điều kiện: thêm thư mục DLL trên vào `PATH` khi chạy; UBSan mặc định **không dừng** chương trình (phải grep `runtime error` hoặc dùng `-fno-sanitize-recover=undefined`); `CMakeLists.txt` chưa có tùy chọn sanitizer (Generator phải thêm, tệp thuộc §2). |
| 13 | `bench 5` = 1 373 505 và tất định | chạy 2 lần mỗi exe: `release\Kijin_v1-5.exe`, `build-clang\kijin.exe` (HEAD) | **OK**: cả 4 lần 1 373 505 nút; NPS 779 878 / 768 898 (release), 771 685 / 790 071 (HEAD clang). Dao động NPS giữa hai lần ≈ **2,8 %**, xấp xỉ biên 3 % của C3. Thêm: `bench 6` (release) = **5 850 788** nút, 8,1 s. |
| 14 | `tools/window.py` | chạy | **OK**: `OPEN hard_left=11254s … max_threads=10`. |
| 15 | `data/openings/ladder.txt` | đếm dòng | **OK**: 288 thế. |
| 16 | `opponents/Homei_v4-7.exe` | `ls opponents`; `Test-Path "CLP_engine\All engine release\Homei_v4-7.exe"` | **CHƯA SẴN SÀNG**: chưa có trong `opponents/`; tệp nguồn có trong `All engine release`. Tham số NNUE của v4-7 chưa thăm dò. |
| 17 | `tools/run_checks.py`, `engine/tests/` | `git ls-files` | Chưa có (sprint tạo), đúng như contract. |
| 18 | A1 "`git ls-files engine tools`" so với §2 | `git ls-files engine tools` | **VẤN ĐỀ (câu chữ)**: danh sách có `tools/build.bat`, `tools/build_ref.bat`, `engine/src/.gitkeep`, `engine/tests/.gitkeep` không có trong §2; sau sprint còn có thêm `run_checks.py` và test mới. |
| 19 | Ước lượng thời gian máy §9 ("3–4 giờ") | ước tính từ số ván × thời lượng ván (150 ms ≈ 30 s/ván, 1 s ≈ 150 s/ván, 6 s+0,4 s ≈ 70–90 s/ván, 1 ván một lúc) | **VẤN ĐỀ**: B7 ≈ 1,7 + 1,7 + 0,5 h; B10 ≈ 0,5 + 0,8 + 0,5 h; C2 ≈ 1,7 h; C4 ≈ 0,3 h; C5 ≈ 2 × 0,5 h; audit ≈ 0,5 h ⇒ **≈ 9–10 giờ**, không phải 3–4 giờ. Vẫn vừa một khung 00:01–18:00 nếu bắt đầu sớm, nhưng không vừa một buổi chiều. |

## 2. Đề xuất sửa

Ký hiệu: **[Chặt]** = làm chặt hơn; **[Rõ]** = làm rõ, không đổi ngưỡng.

### Nhóm chung (áp dụng cho mọi tiêu chí)

**1. §6 (chung) — bằng chứng và môi trường nghiệm thu** [Rõ]
- *Vấn đề:* Không nói Evaluator build ở đâu (vai Evaluator chỉ được ghi trong `reports/sprint/`), baseline lấy bằng cách nào, `match.py` ghi ra `games/`, không yêu cầu ghi hash exe.
- *Câu chữ mới:* "Evaluator dựng mã baseline bằng `git archive cf68e29` giải nén vào `reports/sprint/S1_evidence/src_cf68e29/` và build bằng `tools\build.bat` **của chính thư mục đó**; HEAD được build sạch (xóa `build-clang`, `build-msvc` trước). Evaluator được ghi vào `games/S1_*` (thư mục đã git-ignore) cho kết quả `match.py`, và sao `summary.json` của mỗi trận vào `S1_evidence/`. Mỗi log ghi: commit, SHA-256 của exe, lệnh đầy đủ, thời điểm bắt đầu/kết thúc, `git status --short` lúc build."
- *Lý do:* Không có các dòng này thì không tái hiện được và tranh cãi được bằng chứng nào thuộc exe nào.

**2. §6 (chung) — số ván cố định, không dừng sớm, khi bị gián đoạn** [Chặt]
- *Vấn đề:* "≥ N ván" cho phép chạy tiếp tới khi kết quả đẹp rồi dừng (optional stopping). `match.py` có `--stop-los`, `--fast-pass`, `--minutes`, và **không có `--resume`** (§1 dòng 11).
- *Câu chữ mới:* "Mỗi trận ở B7, B10, C2, C4, C5 chạy **đúng** số ván ghi trong `S1_agreed.md` (`--games N`), không dùng `--stop-los`, `--fast-pass`, `--minutes`. Hạt giống `--seed` ghi trước khi chạy. Nếu trận bị dừng vì cửa sổ đóng hoặc sự cố máy, **bỏ toàn bộ phần dở** và chạy lại từ đầu với cùng hạt giống; không ghép các phần chạy."
- *Lý do:* Chống chọn kết quả; `match.py` không nối tiếp được nên ghép phần dễ sai khai cuộc.

**3. §6 (chung) — cách đếm sự cố trong trận** [Chặt]
- *Vấn đề:* `match.py` coi lỗi khởi động là **hòa** (`startup failure`) và không đếm vào `crashes`; `returned no move` không vào bộ đếm; bộ đếm không tách bên. Một engine không khởi động được (ví dụ v4-7 thiếu mạng) sẽ cho 60 ván hòa và "0 sự cố".
- *Câu chữ mới:* "Sự cố của bên Kijin được đếm từ `games_detail` trong `summary.json`: mọi ván có `reason` bắt đầu bằng `A ` (A = Kijin sau sửa) và chứa `crash`, `no reply`, `timeout`, `illegal`, `returned no move`, cộng mọi ván `startup failure` (bất kể bên nào). Một trận chỉ hợp lệ khi **0 ván `startup failure`** và mọi ván có `plies > 0`. Ván kết thúc do sự cố của **bên B** được liệt kê riêng và **không tính** vào số ván tối thiểu."
- *Lý do:* Không để lỗi khởi động hoặc sự cố của đối thủ che sự cố của Kijin.

**4. §6 (chung) — `match.py` là thước đo, không được nới qua R9** [Chặt]
- *Vấn đề:* `TOL_MS = 100` và luật tính hết giờ nằm trong `match.py`, tệp sprint được phép sửa. Sửa "lỗi công cụ" có thể vô tình nới thước đo.
- *Câu chữ mới:* "Sau sprint, `TOL_MS` trong `match.py` phải ≤ 100 và luật hết giờ (`ms > allowed + TOL_MS`, `allowed` = movetime hoặc đồng hồ còn lại + byoyomi) không được nới. Mọi thay đổi ở phần tính giờ / đếm sự cố / tổng hợp của `match.py` phải là một `F-nn` riêng có test, và Evaluator chạy B7/B10 bằng `match.py` của HEAD sau khi kiểm diff phần này. Mỗi trận báo thêm `max(max_ms[A] − allowed)`."
- *Lý do:* Thước đo không được do bên bị đo chỉnh.

**5. §6 (chung) — ai chọn hạt giống** [Chặt]
- *Vấn đề:* Chưa nói ai chọn hạt giống B2, B4, B5, A3, B7–B10.
- *Câu chữ mới:* "Evaluator chọn mọi hạt giống ở bước nghiệm thu (lấy từ `secrets.randbelow(10**6)`, ghi vào `S1_result.md`); Generator không biết trước. Ngoại lệ: C5 dùng cùng một hạt giống ghi ở `S1_agreed.md` cho cả baseline và sau sửa."
- *Lý do:* Test do Generator viết không được "khớp" với hạt giống biết trước.

**6. §9 — thời gian máy và khung giờ** [Rõ]
- *Vấn đề:* Ước lượng "nghiệm thu máy ≈ 3–4 giờ" quá thấp; thực tế ≈ 9–10 giờ trận (§1 dòng 19).
- *Câu chữ mới:* "Nghiệm thu máy ≈ 9–10 giờ trận + 1 giờ audit/test; phải chạy trong khung `window.py` (một trận không được kéo qua 18:00; trận nào không xong trước 18:00 thì không bắt đầu). Có thể kéo dài 2 ngày làm việc. C5 baseline chạy **trước khi có commit sửa đầu tiên**."
- *Lý do:* Tránh trận bị cắt giữa chừng (đề xuất 2) và tránh áp lực rút ngắn.

### A. Độ sâu và mức hoàn thiện

**7. A1 — danh sách tệp phải bao** [Rõ]
- *Vấn đề:* `git ls-files engine tools` có `build.bat`, `build_ref.bat`, `.gitkeep` mà §2 không liệt kê; tệp mới do sprint thêm cũng xuất hiện.
- *Câu chữ mới:* "Bảng bao phủ có một dòng cho **mỗi tệp trong `git ls-files engine tools` tại `cf68e29`** (trừ `.gitkeep`), gồm cả `tools/build.bat`, `tools/build_ref.bat`; tệp mới do sprint tạo (`run_checks.py`, test) liệt kê riêng ở mục 'tệp mới'."
- *Lý do:* `build.bat` ảnh hưởng trực tiếp D1/B9; bỏ sót thì A1 tự mâu thuẫn với lệnh kiểm chứng.

**8. A2 — phân loại mức lỗi** [Chặt]
- *Vấn đề:* Hạ S1 → S2 là cách lách để khỏi sửa và khỏi viết test (A5).
- *Câu chữ mới:* "Evaluator kiểm mức của **mọi** phát hiện (kể cả S2) theo §5; phát hiện nào Evaluator xếp S0/S1 mà Generator xếp S2 thì phải xử lý như S0/S1 hoặc đưa người dùng quyết. Mỗi mục 'Nợ kỹ thuật' phải trích nguyên câu chấp thuận của người dùng kèm ngày."
- *Lý do:* Giữ nghĩa của "mọi S0/S1 phải sửa".

**9. A3 — đơn vị mẫu và thủ tục chọn** [Chặt, giữ ≥ 8 theo §10]
- *Vấn đề:* Nếu bảng bao phủ ghi thô (một dòng cho cả R1), 8 mẫu vô nghĩa hoặc không đủ dòng; chưa có thủ tục rút mẫu.
- *Câu chữ mới:* "Mỗi ý con trong R1–R10 (các cụm phân cách bởi dấu chấm phẩy/dấu phẩy ở §4) là một dòng riêng trong bảng bao phủ. Tập mẫu = mọi dòng 'đã kiểm — không lỗi'. Evaluator rút ≥ 8 dòng bằng `random.Random(seed).sample(...)` sau khi bảng đã nộp, với điều kiện mẫu phủ **≥ 5 nhóm R khác nhau** và có ≥ 1 dòng thuộc R5, R6 hoặc R7; nếu điều kiện chưa đạt thì rút tiếp cho đủ (không thay dòng đã rút). Kiểm chứng của từng dòng phải là thứ chạy được (lệnh, script, fuzz), không phải đọc mã."
- *Lý do:* Mẫu có ý nghĩa và tái hiện được; nhóm nhiều rủi ro (search, luồng, thời gian) không lọt.

**10. A4 — đo "TODO/mã chết mới"** [Rõ]
- *Vấn đề:* `grep -rn` quét cả mã cũ; "mã chết" chưa có cách đo.
- *Câu chữ mới:* "`git diff cf68e29..HEAD -- engine tools | grep '^+' | grep -E 'TODO|FIXME|XXX|#if 0'` = rỗng; không có cảnh báo mới loại unused (`-Wunused-*`, C4100/C4189/C4505) trong build D1."
- *Lý do:* Đo đúng phần do sprint thêm.

**11. A5 — test FAIL trên baseline, kể cả lỗi công cụ và lỗi không tất định** [Chặt]
- *Vấn đề:* (a) Nếu test cần lệnh dev/hook mới thì trên baseline nó "FAIL" vì `unknown command`/`ImportError` — FAIL rỗng. (b) Lỗi chỉ ở `tools/` cũng cần chạy được trên baseline. (c) Lỗi race/thời gian không tái hiện chắc chắn.
- *Câu chữ mới:* "Test được commit **trước** commit sửa (commit test riêng, D2). Evaluator chạy test ở commit cha của commit sửa (baseline + test, + hook test nếu cần) và ở HEAD. FAIL hợp lệ phải là assertion đúng triệu chứng của `F-nn` (ghi trong test), **không** phải lỗi lệnh không biết, import, thiếu tệp hay timeout harness. Với lỗi chỉ ở `tools/`, test import/chạy công cụ của chính commit được kiểm. Với lỗi không tất định (race, thời gian): baseline FAIL ≥ 1 trong 20 lần chạy (hoặc ASan/UBSan báo lỗi), HEAD PASS 20/20."
- *Lý do:* Bảo đảm test thật sự bắt được lỗi, không đạt kiểu trình diễn.

**12. A6 — số liệu bắt buộc trong báo cáo** [Rõ]
- *Câu chữ mới:* "Báo cáo `YYYY-MM-DD_S1.md` có: số phát hiện theo mức (tìm/sửa/nợ), bench 5 và bench 6 trước/sau, NPS trước/sau, kết quả B7/B10/C2/C4/C5 (W-L-D, điểm, LOS), danh sách việc chưa làm."
- *Lý do:* "Số liệu đo" cụ thể thì đọc mới kiểm được.

### B. Khả năng hoạt động

**13. B1 — exe nào** [Rõ]
- *Câu chữ mới:* "perft 1–4 = 18 / 324 / 2 916 / 26 244 trên **cả** `build-clang\kijin.exe` và `build-msvc\kijin.exe` build sạch từ HEAD, và trên `release/Kijin_v1-5a.exe` nếu phát hành."
- *Lý do:* Ba exe có thể khác nhau (cờ, PGO).

**14. B2 — đường dẫn, hạt giống, bộ trọng tài thứ hai** [Rõ + Chặt]
- *Vấn đề:* `build/kijin.exe` không tồn tại; `--cpp` có thể bỏ qua thế (`legal` trả `None`) mà vẫn PASS.
- *Câu chữ mới:* "`py -3.12 -I tools/audit_rules.py build-clang\kijin.exe --random 1000 --seed <s> --hvh --cpp build-ref\clp_core_check.exe` với 3 hạt giống do Evaluator chọn (khác 91, 92, và khác mọi hạt giống xuất hiện trong `engine/tests`, `tools/run_checks.py`); lặp một lần với `build-msvc\kijin.exe`. Mỗi lần: `failures=0`, dòng `hvh: 238 games`, và `cpp_checked == positions`."
- *Lý do:* Lệnh phải chạy được; trọng tài thứ hai phải thực sự kiểm mọi thế.

**15. B3 — điều kiện PASS của `selfcheck`/`mate1check`** [Rõ + Chặt]
- *Vấn đề:* Mã thoát luôn 0 kể cả khi FAIL; dòng giả `x` luôn in `error unknown command`; `mate1check` với N nhỏ có thể không gặp thế mate nào.
- *Câu chữ mới:* "PASS khi output **không có dòng nào bắt đầu bằng `FAIL`** và có dòng `OK nodes=<N> …` với N đúng bằng số yêu cầu (bỏ qua đúng một dòng `error unknown command` do dòng giả `x`). `selfcheck 2000` và `mate1check 2000`, mỗi lệnh với ≥ 3 hạt giống; tổng `mate_nodes` của `mate1check` > 0 và `mated_children` > 0. Ở bản sau sửa, nếu Generator đổi để FAIL trả mã thoát ≠ 0 thì kiểm thêm mã thoát."
- *Lý do:* Tiêu chí hiện tại vừa đạt oan (mã thoát) vừa trượt oan (dòng `x`).

**16. B4 — kiểm thành phần khóa, không chỉ nhất quán tăng dần** [Chặt]
- *Vấn đề:* `selfcheck` đã kiểm key tăng dần = `compute_key()`; nếu `compute_key()` thiếu thành phần (reserve, prisoners, lượt, thứ tự chồng) thì cả hai cùng sai mà vẫn bằng nhau.
- *Câu chữ mới:* "Test B4 gồm (a) ≥ 200 000 nước ngẫu nhiên trên ≥ 5 hạt giống, in số nước đã kiểm; (b) với ≥ 1 000 thế ngẫu nhiên: đổi riêng từng thành phần (lượt đi; +1/−1 một loại quân trong reserve mỗi bên; +1/−1 prisoners mỗi bên; hoán đổi thứ tự hai tầng của một chồng; tiền trận còn/không) thì key **phải khác**; LPPN giống nhau thì key giống nhau. 0 vi phạm."
- *Lý do:* Đúng nội dung R2 ("khóa gồm đủ thành phần"), selfcheck không bao được.

**17. B5 — định nghĩa "treo" và đối tượng fuzz** [Rõ]
- *Vấn đề:* Giao thức không nhận LPPN, chỉ `position state64 <json>`; `go infinite` hoặc `isready` trong lúc search chờ vô hạn theo thiết kế, nên "treo > 5 s" mơ hồ.
- *Câu chữ mới:* "(a) ≥ 10 000 chuỗi LPPN hỏng/biên qua lệnh dev `lppn` **và** ≥ 10 000 payload `position state64` hỏng (base64 hỏng, JSON hỏng, thiếu trường, chồng > 38, số âm/rất lớn) qua giao thức; (b) ≥ 2 000 dòng lệnh giao thức ngẫu nhiên từ một ngữ pháp có ghi rõ trong test. Harness gửi `stop` nếu sau 1 s chưa có `bestmove`. 'Treo' = sau `stop` 5 s không có `bestmove`, hoặc `isready` (khi không search) 5 s không có `readyok`. Kết thúc bằng `quit`: tiến trình thoát ≤ 2 s, mã 0. Mỗi đầu vào lỗi trả `error …` hoặc bị bỏ qua, không crash."
- *Lý do:* Đo được, và fuzz chạm đúng bộ parse mà GUI thật dùng.

**18. B6 — số lần đo, thế đo, ca còn thiếu, giới hạn cho `stop`/`nodes`** [Chặt]
- *Vấn đề:* Mỗi ca một lần đo thì may rủi; chỉ thế đầu; thiếu ca `caminc/xanhinc`, byoyomi thuần, `stop` không có giới hạn thời gian, `nodes` không có dung sai. Ngưỡng "≤ 0,5 s" cho 6 s + 0,4 s không phải giới hạn thiết kế (hard ≈ 1,9 s, §1 dòng 10) — rủi ro trượt mà không có lỗi.
- *Câu chữ mới:* "Mỗi ca × Threads ∈ {1, 4} × ≥ 5 thế (thế đầu + 4 thế giữa ván do Evaluator chọn) × 3 lần. Đo bằng `time.perf_counter()` từ lúc gửi `go` đến lúc nhận dòng `bestmove`. Giới hạn: `movetime T` ≤ T + 30 ms; `camtime 6000 xanhtime 6000 camperiod 400 xanhperiod 400` ≤ 500 ms ở thế đầu và ≤ (t/4 + 400) ms ở thế khác; byoyomi thuần `camtime 0 xanhtime 0 camperiod 400 xanhperiod 400` ≤ 430 ms; thêm ca `camtime 6000 xanhtime 6000 caminc 100 xanhinc 100` ≤ t/4 + 100 + 30 ms; `go infinite` + `stop` gửi sau 200 ms: `bestmove` ≤ 100 ms sau `stop`; `go depth 6`: có `info` depth 6; `go nodes 100000`: nodes cuối ≤ 110 000 (1 luồng) / ≤ 120 000 (4 luồng). Mỗi ca đúng **một** `bestmove`, nước hợp lệ theo `ref/gui` rules."
- *Lý do:* Có số liệu lặp, phủ đủ token R7. Ghi chú cho người dùng: nếu bản baseline trượt "≤ 500 ms" ở 6 s + 0,4 s thì đó là hành vi thiết kế quản lý thời gian; sửa nó là đổi tham số search (ngoài phạm vi §1) ⇒ phải đưa người dùng quyết, không tự đổi ngưỡng.

**19. B7 — exe, khai cuộc, cách đếm** [Rõ + Chặt]
- *Câu chữ mới:* "`--a` = `release/Kijin_v1-5a.exe` (sau khi kiểm bench của nó = bench build sạch HEAD) hoặc build sạch HEAD nếu không phát hành; `--b release/Kijin_v1-5.exe`; `--threads 4 --hash 256 --concurrency 1 --openings data/openings/ladder.txt --seed <s>`; đúng 200 / 40 / 20 ván ở `150` / `1000` / `6000+400b`. Đếm sự cố theo đề xuất 3; ván kết thúc vì sự cố của bên B không tính vào số ván tối thiểu."
- *Lý do:* Đóng chỗ hở về exe, khai cuộc, sự cố bên B. Ghi chú: Kijin vs Kijin vẫn bắt được nước bất hợp lệ vì trọng tài là `ref/gui` độc lập; phần "đối thủ khác kiểu chơi" đã có B10.

**20. B8 — chạy qua giao thức và kiểm thêm thao tác luồng** [Rõ + Chặt, vẫn không TSan theo §10]
- *Vấn đề:* Lệnh dev `search` không đặt được Threads ⇒ "Threads=4 … `search 200`" không chạy được.
- *Câu chữ mới:* "(a) `bench 5` 3 lần liên tiếp, cả 3 = bench HEAD đã ghi; (b) qua giao thức `clp 1`, `setoption Threads 4`, `Hash 256`: 20 lần `go movetime 200` trên cùng một thế + 20 lần trên ≥ 3 thế khác; (c) 50 lần `go infinite` rồi `stop` sau trễ ngẫu nhiên 0–50 ms; (d) đổi `Threads` 1 → 4 → 2 → 4 giữa các lần `go`; (e) `quit` trong lúc đang search: tiến trình thoát ≤ 2 s. Tất cả: 0 crash, đúng một `bestmove` mỗi `go`, nước nằm trong tập hợp lệ của `ref/gui`."
- *Lý do:* Làm cho lệnh chạy được và phủ đúng R6 (`set_threads` giữa ván, dừng luồng, rò luồng).

**21. B9 — cách build và đọc sanitizer** [Rõ + Chặt]
- *Câu chữ mới:* "Build `build-asan` bằng clang-cl `/MD -fsanitize=address,undefined -fno-sanitize-recover=undefined` (tùy chọn CMake do sprint thêm), chạy với `PATH` có `C:\Program Files\LLVM\lib\clang\23\lib\windows`. Chạy perft 4, `selfcheck 500`, 3 thế `search 1000`, và thêm một lần giao thức Threads=4 `go movetime 1000` + `go infinite`/`stop` + `quit`. PASS: log không có `ERROR: AddressSanitizer` và `runtime error:`; mọi tiến trình thoát mã 0."
- *Lý do:* Kiểm thử đã xác nhận ASan/UBSan chạy được; UBSan không dừng mặc định, và ASan với 4 luồng bắt được use-after-free lúc dừng luồng (vẫn chỉ B8 + B9, đúng §10).

**22. B10 — điều kiện Homei v4-7 và tính hợp lệ của trận** [Chặt]
- *Câu chữ mới:* "Trước B10/C5: sao `Homei_v4-7.exe` vào `opponents/`, ghi SHA-256; thăm dò bằng `tools/probe_engine.py` và một ván `--light`; ghi rõ tham số (`--b-nnue` hay không, `OwnBook=1` mặc định). Trận B10 chỉ hợp lệ khi 0 `startup failure` (đề xuất 3). Đúng 60 / 20 / 20 ván, `--seed` do Evaluator chọn."
- *Lý do:* Nếu v4-7 không khởi động được, `match.py` hiện ghi hòa và B10 "đạt" rỗng.

### C. Hiệu năng và sức mạnh

**23. C1 — exe đo và chữ ký thứ hai** [Rõ + Chặt]
- *Vấn đề:* Đã xác nhận `bench 5` tất định (4/4 lần = 1 373 505). Nhưng chỉ 3 thế ở độ sâu 5, và chưa nói exe nào; "nếu sửa không đổi hành vi" do ai quyết.
- *Câu chữ mới:* "C1 áp dụng khi và chỉ khi `bench 5` của build sạch HEAD (clang) = 1 373 505; khi đó `bench 6` cũng phải = 5 850 788 (đo trên `release/Kijin_v1-5.exe`, Evaluator đo lại trên build `cf68e29`), và `bench 5` của build MSVC HEAD = `bench 5` build MSVC `cf68e29`. Nếu bất kỳ số nào khác ⇒ áp dụng C2."
- *Lý do:* Quyết định C1/C2 bằng số đo, không bằng lời; chữ ký thứ hai rẻ (8 s) và bắt thay đổi hành vi ở độ sâu lớn hơn.

**24. C2 — ngưỡng LOS và cách đo** [Rõ]
- *Vấn đề:* Câu "LOS > 0,05 … nếu 0,05 < LOS < 0,95 vẫn chấp nhận" đọc như hai luật chồng nhau. "Gắn với `F-nn` đã ghi trước" chưa có cách kiểm.
- *Câu chữ mới:* "Đúng 200 ván, điều kiện như B7 ở 150 ms. LOS là giá trị `los` trong `summary.json` của `match.py` (không tính hòa). **LOS ≤ 0,05 ⇒ TRƯỢT.** LOS > 0,05 ⇒ ĐẠT; nếu 0,05 < LOS < 0,95 thì báo cáo ghi 'không chứng minh được không hồi quy, chấp nhận vì là sửa lỗi'. Mỗi commit sửa có ghi `bench 5` sau commit trong thông điệp hoặc bảng phát hiện; Evaluator build lại mọi commit mà bench đổi so với commit trước để xác nhận nó thuộc đúng `F-nn` ghi trong bảng. Trận 150 ms của B7 được dùng chung cho C2 nếu đúng điều kiện."
- *Lý do:* Một luật duy nhất, kiểm được; tiết kiệm ~1,7 giờ máy mà không giảm mẫu.

**25. C3 — thủ tục đo NPS** [Rõ, giữ 97 % theo §10]
- *Vấn đề:* Dao động NPS giữa hai lần chạy đo được ≈ 2,8 %, gần bằng biên 3 %. Con số tuyệt đối 0,745 M phụ thuộc máy và loại build (PGO hay không). Có thể "chạy lại đến khi đạt".
- *Câu chữ mới:* "So sánh **cùng loại build**: build sạch clang của `cf68e29` và của HEAD (cùng `build.bat`); và nếu có phát hành thì thêm `release/Kijin_v1-5a.exe` so với `release/Kijin_v1-5.exe`. Chạy xen kẽ B, H, B, H, B, H trong một phiên, máy không có việc nặng khác (ghi tải CPU trước khi đo). Tiêu chí: trung bình NPS(H) / trung bình NPS(B) ≥ 0,97 cho **mỗi** cặp. Chỉ một loạt đo; không chạy lại để chọn loạt đẹp. Số 0,745 M chỉ để tham khảo."
- *Lý do:* Tỷ lệ cùng phiên khử dao động máy; một loạt duy nhất chống chọn kết quả.

**26. C4 — sửa câu chữ và điều kiện** [Rõ]
- *Vấn đề:* "0,50 − 0,15 so với baseline" mâu thuẫn với số 0,63 − 0,15 = 0,48; thiếu Hash, khai cuộc, hạt giống, số ván đúng; "33–19" không rõ có hòa không.
- *Câu chữ mới:* "Kijin sau sửa vs `opponents/Homei_v4-1.exe`, `--threads 4 --hash 256 --tc 150 --openings data/openings/ladder.txt --seed <s> --concurrency 1`, đúng 40 ván. Điểm (`score` trong `summary.json`) ≥ **0,48** (= điểm baseline 0,63 − 0,15; baseline ghi trong `reports/2026-11-30_lo2_G0.md`)."
- *Lý do:* Một ngưỡng duy nhất, đủ điều kiện để chạy lại.

**27. C5 — ghi baseline trước khi sửa** [Rõ + Chặt]
- *Câu chữ mới:* "Baseline C5 do Evaluator chạy trước commit sửa đầu tiên, đúng 60 ván, lưu `summary.json` vào `S1_evidence/C5_baseline/`, ghi hạt giống, tham số v4-7 và SHA-256 hai exe vào `S1_agreed.md`. Lần sau sửa dùng đúng các thông số đó. Cả hai trận phải hợp lệ theo đề xuất 3 (0 `startup failure`)."
- *Lý do:* Không để baseline bị đo lại sau khi đã biết kết quả bản mới.

### D. Chất lượng mã

**28. D1 — cờ cảnh báo đúng và số baseline ghi trước** [Rõ + Chặt]
- *Vấn đề:* Clang-cl dùng `/W4` (không phải `-Wall -Wextra`); chưa có số cảnh báo baseline; build tăng dần làm mất cảnh báo.
- *Câu chữ mới:* "Build sạch (xóa thư mục build) bằng `tools\build.bat clang` và `msvc`, với cờ hiện tại của `CMakeLists.txt` (`/W4 /permissive-` cho cả hai). Evaluator ghi số cảnh báo baseline của `cf68e29` (đếm theo bộ khóa `tệp:dòng:mã cảnh báo`, bỏ trùng) vào `S1_agreed.md` trước khi sửa. HEAD: không có khóa nào mới; tổng số không tăng. Sprint không được hạ mức cảnh báo hoặc thêm `#pragma`/cờ tắt cảnh báo."
- *Lý do:* Không có số baseline thì "không tăng" không kiểm được; chặn lách bằng tắt cảnh báo.

**29. D4 — danh sách đường dẫn được phép** [Rõ]
- *Vấn đề:* D4 "chỉ chạm tệp §2" mâu thuẫn với sản phẩm bàn giao (`engine/tests/*`, `tools/run_checks.py`, `reports/*`).
- *Câu chữ mới:* "`git diff --name-only cf68e29..HEAD` chỉ gồm: tệp ở §2, `tools/build.bat`, `tools/build_ref.bat`, tệp mới trong `engine/tests/`, `tools/run_checks.py` (và script test mới trong `tools/`), `reports/**`, `reports/rejected.md`. Không có `Kijin.md`, `CLAUDE.md`, `.claude/**`, `ref/**`, `data/**`, và không có đường dẫn ngoài Kijin."
- *Lý do:* Tiêu chí phải đạt được khi sprint làm đúng.

**30. D5 — "1 luồng" và phạm vi của `run_checks.py`** [Rõ + Chặt]
- *Câu chữ mới:* "`run_checks.py` chạy các test **lần lượt** (không song song), cho phép test riêng dùng Threads=4 khi tiêu chí yêu cầu (B6, B8); tổng < 15 phút. Bao gồm: mọi test A5, B3, B4, B5, B6, B8. In bảng PASS/FAIL mỗi test; mã thoát ≠ 0 nếu có FAIL. Evaluator kiểm điều này bằng cách chạy `run_checks.py` của HEAD trên exe baseline (`cf68e29`): phải có FAIL và mã thoát ≠ 0."
- *Lý do:* Làm rõ "1 luồng"; mã thoát được kiểm thật thay vì tin lời.

### Ghi chú làm rõ phạm vi (không phải tiêu chí)

**31. R4 — `position ... moves`** [Rõ]
- *Câu chữ mới:* "lịch sử dài truyền qua `position state64` (mảng history, ≥ 300 nút)" thay cho "`position ... moves`", vì giao thức không có dạng `moves`.

**32. R9 — `--resume`** [Rõ]
- *Ghi chú:* docstring `match.py` hứa `--resume` nhưng không có. Đây là phát hiện R9 (Generator ghi `F-nn`, sửa docstring hoặc ghi nợ kỹ thuật); không được thêm tính năng `--resume` mới trong sprint không-tính-năng trừ khi người dùng đồng ý. Đề xuất 2 không phụ thuộc vào việc này.

## 3. Kết luận

**Có thể chốt sau khi sửa các mục 2, 3, 4, 9, 11, 14, 15, 16, 17, 18, 20, 22, 25, 28, 29** (bắt buộc: lệnh không chạy được, tiêu chí đạt/trượt oan, hoặc chỗ lách được). Các mục còn lại (1, 5–8, 10, 12, 13, 19, 21, 23, 24, 26, 27, 30–32) nên gộp luôn vào `S1_agreed.md` vì chỉ làm rõ câu chữ, không đổi ngưỡng. Chỗ duy nhất cần người dùng để ý: ghi chú ở mục 18 (ngưỡng 0,5 s của 6 s + 0,4 s có thể trượt dù không có lỗi; đề xuất giữ nguyên ngưỡng và để người dùng quyết nếu xảy ra).
