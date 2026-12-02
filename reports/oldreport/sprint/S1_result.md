# Sprint S1 — Kết quả nghiệm thu (Evaluator), vòng 1, phần không cần trận

- **Commit nghiệm thu:** `195d990` (HEAD; Generator thêm tùy chọn CMake `KIJIN_SANITIZE` + `tools\build.bat asan` lúc 15:50, sau `43b8c8d`). Mọi build HEAD ở dưới là của `195d990`. Các build đầu tiên của `43b8c8d` (15:49) đã bỏ, log để ở `S1_evidence/old_43b8c8d/`.
- **Ngày giờ:** 2026-11-30, 15:49 → 16:20 (+07:00). `tools/window.py`: OPEN (hard_left 7660 s lúc 15:52).
- **`git status --short`** (mọi log): chỉ có tệp chưa theo dõi `.claude/agents/kijin-evaluator.md`, `reports/gate_B1B2f_20261130.log(.err)`, `reports/gensfen_gen1_20261130.log`, `reports/sprint/S1_evidence/` — không có thay đổi mã chưa commit.
- **Build sạch HEAD (G1):** đã xóa `build-clang`, `build-msvc`, `build-asan` rồi `tools\build.bat clang|msvc|asan` (15:50:5x → 15:51:11, mã thoát 0). Log `S1_evidence/build_{clang,msvc,asan}_HEAD.log`.
- **SHA-256 (`S1_evidence/sha256_HEAD.txt`):** clang `ff7e49dc…80cb`, MSVC `90f4c052…670f`, ASan `0fd3fb85…873b`. Baseline `cf68e29`: clang `87B162B7…392C`, MSVC `BDFCA568…3597` (§11).
- **Không phát hành** `release/Kijin_v1-5a.exe` (không có trong `release/`); báo cáo rà soát chưa nêu rõ "không phát hành" (§3.5) — ghi vào A6.
- **Hạt giống (G5, `secrets.randbelow(10**6)`):** B2 = **131464, 116818, 709607** (clang), **131464** (MSVC); run_checks `--seed` = **719996**; thế giữa ván B6/B8 = **727448** (`B6_positions_727448.lppn`); A3 rút mẫu = **997000**; dữ liệu kiểm A3 = **801435**; B3 = **240433–240435**. (Các lần chạy thử với hạt giống tự đặt 448213 / 731905 chỉ để tham khảo, đổi tên `*_informative.log`, không dùng để chấm.)
- **Tải máy:** lúc đo C3 CPU 7 %, không có việc nặng. Trong lúc chạy D5/B6/A3, có 2–4 tiến trình `audit_rules.py` (B2, mỗi cái 1 luồng) chạy song song; tổng ≤ 10 luồng.

## 1. Bảng 26 tiêu chí

Tóm tắt: **ĐẠT 11 · TRƯỢT 8 · CHƯA CHẠY 7** (A6, B2, B7, B10, C2, C4, C5). ⇒ **Sprint S1 vòng 1: TRƯỢT** (G6).

| Mã | Kết quả | Lệnh / cách kiểm | Số liệu | Log (`reports/sprint/S1_evidence/`) |
| :--- | :--- | :--- | :--- | :--- |
| A1 | **TRƯỢT** | Đối chiếu `git ls-tree -r --name-only cf68e29 engine tools` (22 tệp trừ `.gitkeep`) và §4 với bảng 4a/4b của `reports/code_review_2026-11-30.md` | 22/22 tệp có dòng; đủ ý con R1–R10. Nhưng: **R10.1** kết luận "chờ số liệu D1 của Evaluator" (chưa kết luận); **R7.6, R9.1, R9.3, R9.6, R9.7** ghi "đã kiểm — không lỗi" mà cột bằng chứng trống (vi phạm "không dòng trống", §3.1b "đã kiểm — không lỗi — bằng chứng"); mục "tệp mới" (§5) ghi "sẽ tạo … `engine/tests/`" nhưng không có tệp mới nào trong `engine/tests/`, và chưa liệt kê thay đổi `CMakeLists.txt`/`build.bat` của `195d990`. Dòng tệp `search.cpp` ("F-01; D-02, D-03") bỏ sót F-14 (mục 3) | đọc báo cáo |
| A2 | **TRƯỢT** | Đọc 100 % bảng phát hiện; kiểm lại mức (mục 2) | 13/13 phát hiện có `file:dòng`, mức, cách tái hiện, commit sửa, bench 5. Không đạt vì: (1) **D-01, D-02, D-03 chưa có chấp thuận của người dùng** (không có câu trích + ngày) ⇒ tự thân đã chưa thỏa A2; (2) Evaluator xếp lại **F-05 S2→S1** (Q1) và **F-12 S2→S1**: cả hai không có commit test; (3) **D-02 S2→S1 (thiết kế)**; (4) hai phát hiện mới của Evaluator (F-14, F-15) chưa có trong bảng | đọc báo cáo |
| A3 | **ĐẠT** | `py -3.12 -I A3_draw.py reports/code_review_2026-11-30.md` (seed 997000) → 8 dòng; kiểm bằng `A3_checks.py`, `A3_pat2.py`, `A3_r46.py` (seed dữ liệu 801435) | Tập mẫu 51 dòng. Rút: **R7.2, R1.5, R5.4, R7.1, R4.3, R4.6, R3.1, R8.1** (6 nhóm: R1, R3, R4, R5, R7, R8; có R5 và R7). **8/8 xác nhận** — chi tiết mục 4 | `A3_draw.log`, `A3_checks.log` |
| A4 | **ĐẠT** | `git diff cf68e29..HEAD -- engine tools \| grep '^+' \| grep -E 'TODO\|FIXME\|XXX\|#if 0'`; grep `C4100\|C4189\|C4505\|Wunused` trong log build D1 | grep rỗng (mã thoát 1); 0 cảnh báo unused ở cả clang và MSVC | `A4_grep.log`, `build_*_HEAD.log` |
| A5 | **TRƯỢT** | Mỗi phát hiện có test: `git archive <cha của commit sửa>` → `A5/src_<sha>`, build `tools\build.bat clang` tại đó; chạy `tools/run_checks.py` **của HEAD** `--only fNN` trên exe cha (lỗi công cụ: `--tools-root` = cây cha) và trên HEAD | 9/9 test có sẵn: cha **FAIL đúng triệu chứng**, HEAD **PASS** (bảng mục 5); F-01 (không tất định): cha FAIL **20/20**, HEAD PASS **20/20**. Không đạt vì **F-05 (S1 theo Evaluator) không có test** và **F-12 (S1 theo Evaluator; đổi phần đếm sự cố của `match.py`, G4 đòi test riêng) không có test** | `A5/A5_tests.log`, `A5/F05_mutation.log` |
| A6 | **CHƯA CHẠY** | — | Chưa có `reports/YYYY-MM-DD_S1.md` (Generator nộp sau khi có B7/B10/C2/C4/C5). Phải nêu rõ việc **không phát hành** `Kijin_v1-5a.exe` | — |
| B1 | **ĐẠT** | `build-clang\kijin.exe < cmd_perft.txt` và `build-msvc\…` (dòng đầu `x`, `perft 1..4`) | clang và MSVC: 18 / 324 / 2 916 / 26 244; mã thoát 0. Không phát hành `v1-5a` nên không có exe thứ ba | `B1_perft_HEAD.log` |
| B2 | **CHƯA CHẠY** (4 lần chạy bị gián đoạn lúc ≈ 16:16, không tính — G2; chạy lại ngày làm việc kế tiếp, xem mục 7) | `py -3.12 -I tools/audit_rules.py <exe> --random 1000 --seed <s> --hvh --cpp build-ref\clp_core_check.exe` | clang 131464 / 116818 / 709607, MSVC 131464. Trước khi bị ngắt: phần `--random 1000` `fails=0` cả 4 lần; HvH 100/238 ván (2 lần đầu) và 40/238 (2 lần sau), `fails=0`. Không có dòng `hvh: 238 games`/`cpp_checked` cuối ⇒ không đủ bằng chứng | `B2_audit_clang_131464.log`, `B2_audit_clang_116818.log`, `B2_audit_clang_709607_p.log`, `B2_audit_msvc_131464_p.log` |
| B3 | **ĐẠT** | `selfcheck 2000 <s> 200` và `mate1check 2000 <s> 200`, s = 240433/240434/240435, trên clang và MSVC; thêm `run_checks.py` b3 (seed 719996–719998) | 0 dòng `FAIL`; mọi lệnh có `OK nodes=2000 …`; 12/12 mã thoát 0; đúng 1 dòng `error unknown command` mỗi tiến trình; tổng mate1check: `mate_nodes` = 8, `mated_children` = 9 (mỗi build); run_checks b3 PASS (`mate_nodes=20 mated_children=32`) | `B3_HEAD.log`, `D5_run_checks_HEAD.log` |
| B4 | **ĐẠT** | `py -3.12 -I tools/run_checks.py --exe build-clang/kijin.exe --seed 719996 --positions B6_positions_727448.lppn` (test b4) | (a) **361 086** nước, 5 hạt giống, key tăng dần = tính lại; (b) 1 000 thế, **7 236** cặp (lượt; reserve L mỗi bên = tiền trận còn/không; prisoners ±1 mỗi bên; hoán đổi hai tầng chồng; LPPN giống) — 0 vi phạm | `D5_run_checks_HEAD.log` |
| B5 | **ĐẠT** | như B4 (test b5) | 10 000 LPPN hỏng + 10 000 `state64` hỏng + 2 000 dòng giao thức; 0 crash, 0 treo; `quit` mã 0 ≤ 2 s | `D5_run_checks_HEAD.log` |
| B6 | **TRƯỢT** (như dự kiến, §12 "Giữ 500, sửa sau") | `py -3.12 -I B6_measure.py <exe> B6_positions_727448.lppn` (đủ các ca của B6, ghi mọi số, không dừng ở lỗi đầu); thêm `run_checks.py` b6 | 204 phép kiểm, **5 vi phạm**, tất cả ở ca `camtime 6000 xanhtime 6000 camperiod 400 xanhperiod 400` **thế đầu** (giới hạn 500 ms): T1 = 467 / **1 343** / **1 886** ms; T4 = **1 726** / **1 217** / **704** ms. Mọi ca khác đạt: max `movetime 150` = 141 ms (≤ 180), `movetime 1000` = 989 (≤ 1 030), 6 s + 0,4 s thế khác ≤ 1 887 (≤ 1 900), byoyomi 0,4 s = 388 (≤ 430), 6 s + 0,1 inc = 1 587 (≤ 1 630), `stop` sau 200 ms = 0 ms (≤ 100), `depth 6` có info depth 6 (10/10), `nodes 100000` ≤ cap (10/10), đúng một `bestmove`, nước hợp lệ theo `ref/gui`. Baseline `cf68e29` cùng ca: 969 ms (run_checks) | `B6_measure_HEAD.log`, `D5_run_checks_HEAD.log` |
| B7 | **CHƯA CHẠY** — ngày làm việc kế tiếp | — | — | — |
| B8 | **ĐẠT** | `run_checks.py` test b8 (như B4); bổ sung (d) có kiểm hợp lệ trong `B6_measure.py` | (a) `bench 5` ×3 = 1 373 505 (= bench HEAD); (b) 20 × `movetime 200` cùng thế + 20 trên 3 thế khác; (c) 50 × `infinite`+`stop` trễ 0–50 ms; (d) Threads 1→4→2→4 (Evaluator kiểm thêm: 4/4 nước hợp lệ theo `ref/gui`); (e) `quit` khi đang search: mã 0 ≤ 2 s. 0 crash, đúng một `bestmove` | `D5_run_checks_HEAD.log`, `B6_measure_HEAD.log`, `C1_bench_HEAD.log` |
| B9 | **TRƯỢT** | `tools\build.bat asan` (tùy chọn `KIJIN_SANITIZE` của Generator, `195d990`; cờ `-MD -fsanitize=address,undefined -fno-sanitize-recover=undefined` + `-D_DISABLE_STL_ANNOTATION`), PATH có `C:\Program Files\LLVM\lib\clang\23\lib\windows`; perft 4, `selfcheck 500 1 200`, 3 × `search 1000`, giao thức `B9_proto.py` (Threads 4, `go movetime 1000`, `infinite`/`stop`, `quit`) | perft 4 = 26 244 (mã 0); selfcheck 500 OK (mã 0). **Cả 3 `search 1000` và lần giao thức đều dừng với** `search.cpp:439:76: runtime error: signed integer overflow: 1073741824 + 1073741824 cannot be represented in type 'int'`, mã thoát 1 ⇒ phát hiện mới **F-14** | `B9_asan.log`, `asan_probe2.err` |
| B10 | **CHƯA CHẠY** — ngày làm việc kế tiếp | — | — | — |
| C1 | **ĐẠT** (áp dụng) | `bench 5`/`bench 6` (tệp lệnh `x`/`bench N`/`quit`) | clang HEAD `bench 5` = **1 373 505** (= baseline) ⇒ C1 áp dụng; `bench 6` = **5 850 788** (= §11); MSVC HEAD `bench 5` = **1 373 505** (= MSVC `cf68e29`) | `C1_bench_HEAD.log`, `C3_bench_interleaved.log` |
| C2 | **CHƯA CHẠY** — ngày làm việc kế tiếp (theo C1 có thể không áp dụng vì C1 ĐẠT; không có commit nào đổi `bench 5`) | — | — | — |
| C3 | **ĐẠT** | Xen kẽ B, H, B, H, B, H `bench 5`: B = `src_cf68e29/build-clang/kijin.exe`, H = `build-clang/kijin.exe`; một loạt duy nhất; CPU 7 % trước khi đo | NPS B: 760 182 / 762 669 / 766 399 (TB 763 083); H: 765 520 / 764 544 / 785 960 (TB 772 008); **tỷ lệ 1,0117 ≥ 0,97**. Không phát hành nên không có cặp release | `C3_bench_interleaved.log` |
| C4 | **CHƯA CHẠY** — ngày làm việc kế tiếp | — | — | — |
| C5 | **CHƯA CHẠY** (phần sau sửa) — ngày làm việc kế tiếp; baseline đã có ở §11 | — | — | `C5_baseline/` |
| D1 | **TRƯỢT** (theo đúng định nghĩa khóa) | `tools\build.bat clang`/`msvc` sạch; `count_warnings.py` (khóa `tệp:dòng:mã`) | Tổng: clang **3** (= baseline 3), MSVC **4** (= baseline 4); không hạ mức, không thêm `#pragma`/cờ. **Nhưng có 3 khóa mới**: `main.cpp:295/296/329` (`-Wdeprecated-declarations` / `C4996`) thay cho `main.cpp:284/285/318` của baseline — cùng ba lời gọi `fopen`, dịch +11 dòng do sửa F-03/F-05/hook `key`. Nội dung không có cảnh báo mới; nhưng tiêu chí ghi "không khóa mới" với khóa có số dòng ⇒ không tự nới. Cần người dùng quyết qua §12 (vd. khóa `tệp:mã:nội dung`) hoặc Generator loại hẳn 3 cảnh báo `fopen` | `warnings_{clang,msvc}_HEAD.txt`, `warnings_*_cf68e29.txt` |
| D2 | **TRƯỢT** | `git log --stat cf68e29..HEAD` | Commit sửa F-01…F-13: mỗi commit một việc, nêu `F-nn` ✓. Không đạt: **`7769e4a`** gộp ba việc (595 dòng test `run_checks.py` + thay đổi mã engine `main.cpp`: hook `key`/`keys_checked` + nộp bảng rà soát 130 dòng); **`76161b8`** gộp sửa harness + sửa bảng rà soát + 2 log; **`92c74d1`** thông điệp "S1 checkpoint" không nêu việc. Ngoài ra F-05, F-11, F-12, F-13 không có commit test (F-05, F-12 cần vì S1 theo Evaluator) | lệnh git |
| D3 | **ĐẠT** | `git diff cf68e29..HEAD -- engine tools` | Comment mới đều tiếng Anh; tài liệu tiếng Việt. Giao diện thêm: `Engine::new_search()` (cần cho F-01), `Position::parse_lppn` (private), lệnh dev `key` (hook test) — đều cần thiết | lệnh git |
| D4 | **ĐẠT** | `git diff --name-only cf68e29..HEAD` | `engine/CMakeLists.txt`, `engine/src/{core.cpp,core.h,main.cpp,protocol.cpp,search.cpp,search.h}`, `tools/{audit_rules.py,build.bat,match.py,run_checks.py}`, `reports/**`. Không có `Kijin.md`, `CLAUDE.md`, `.claude/**`, `ref/**`, `data/**` | lệnh git |
| D5 | **TRƯỢT** | `py -3.12 -I tools/run_checks.py …` (HEAD, đo giờ); cùng lệnh trên exe `cf68e29` | HEAD: chạy lần lượt, **161 s** (< 15 phút), in PASS/FAIL từng test, 13/14 PASS (b6 FAIL như B6), **mã thoát 1** ✓. Trên exe baseline: 6/14 PASS, **mã thoát 1** ✓ (f01–f04, f06, f07, b4, b6 FAIL). Không đạt vì **thiếu test A5 của F-05 và F-12** (S1 theo Evaluator) | `D5_run_checks_HEAD.log`, `D5_run_checks_on_cf68e29.log` |

## 2. Kiểm lại mức mọi phát hiện (§5, A2) và trả lời Q1

| Mã | Generator | Evaluator | Lý do |
| :--- | :--- | :--- | :--- |
| F-01 | S0 | S0 | treo giao thức sau `stop` |
| F-02 | S1 | **S0** | `isready` khi `go infinite` không bao giờ trả lời = GUI chờ mãi (deadlock giao thức). Đã có test + sửa nên xử lý không đổi |
| F-03 | S0 | S0 | crash `0xC0000409` |
| F-04 | S0 | S0 | crash chia 0 `0xC0000094` |
| **F-05** | S2 (Q1) | **S1** | Đúng nguyên văn định nghĩa S1 của §5: "công cụ báo PASS khi có FAIL" (in `FAIL` mà mã thoát 0; B3/B4/D5 và mọi script tự động dựa vào mã thoát). Test **viết được** mà không cần lệnh mới: Evaluator đã làm thử bằng đột biến trong bản sao — sửa `compute_key` (`k ^= Z_side` → `k ^= Z_side ^ 1`) rồi build ở cha `8b55e64` và ở HEAD: cả hai in `FAIL key after make …`, **cha mã thoát 0, HEAD mã thoát 1** (`A5/F05_mutation.log`). ⇒ Generator phải thêm test kiểu này vào `run_checks.py` (áp đột biến lên bản `git archive` của commit được kiểm, build, chạy `selfcheck`, khẳng định "có dòng FAIL ⇒ mã thoát ≠ 0"), chạy được ở cha (FAIL đúng triệu chứng) và ở HEAD (PASS) |
| F-06 | S1 | S1 | |
| F-07 | S1 | S1 | (đầu vào GUI không hợp lệ; giữ S1) |
| F-08 | S0 | S0 | trọng tài crash `KeyError` |
| F-09 | S1 | S1 | |
| F-10 | S1 | S1 | |
| F-11 | S2 | S2 | docstring |
| **F-12** | S2 | **S1** | Trước sửa, engine từ chối `position` thì bị tính "nước sai" trên thế cũ — thống kê sự cố sai (S1 theo §5). Sửa đổi phân loại sự cố trong `match.py` ⇒ theo **G4** phải là F-nn riêng **có test**; hiện không có test |
| F-13 | S2 | S2 | `cpp_checked` vẫn được in, B2 kiểm `cpp_checked == positions` |
| D-01 | S1 (thiết kế) | S1 | **chờ người dùng chấp thuận** |
| **D-02** | S2 (thiết kế) | **S1 (thiết kế)** | PAT = thua (rule.md §8.2). qsearch đứng yên trả điểm tĩnh cho thế không còn nước ⇒ điểm thắng/thua sai ở lá ("mate sai" — S1). Có thể là nợ thiết kế nhưng phải người dùng chấp thuận |
| D-03 | S2 (thiết kế) | S2 | **chờ người dùng chấp thuận** |

**Q1 — kết luận Evaluator: F-05 là S1, không phải S2.** Phải có test A5 (khả thi, cách làm ở trên) trước khi A5/D5 đạt. Bản sửa `0220a41` tự nó đúng (đã xác nhận bằng đột biến).

**Nợ kỹ thuật D-01, D-02, D-03: CHƯA được người dùng chấp thuận** (không có câu trích + ngày trong báo cáo) ⇒ riêng điều này đã làm A2 chưa thỏa.

## 3. Phát hiện mới của Evaluator

| Mã đề xuất | Tệp:dòng | Mức đề xuất | Mô tả | Tái hiện |
| :--- | :--- | :--- | :--- | :--- |
| **F-14** | `engine/src/search.cpp:430`, `:439` (có từ `cf68e29`) | S1 | Hành vi không xác định: nước TT được gán `s = 1 << 30`, rồi `sc[i] + (1 << 30)` tràn `int` có dấu. Trên clang/MSVC hiện tại phép cộng quấn thành `0x80000000` nên thứ tự nước vẫn đúng (bench không đổi), nhưng là UB và làm **B9 trượt**; UBSan dừng ngay ở lần gặp đầu nên chưa biết sau đó còn báo gì khác | PATH có `C:\Program Files\LLVM\lib\clang\23\lib\windows`; `build-asan\kijin.exe < S1_evidence\cmd_asan2.txt` (`x`, `lppn <thế>`, `search 500`) ⇒ `runtime error: signed integer overflow`, mã thoát 1 |
| **F-15** | `engine/src/protocol.cpp:78-82, 116, 127, 175` (`wait_search()` trong `newgame`/`setoption`/`position`/`go`) | S0 (đề xuất; hoặc người dùng quyết) | Khi đang `go infinite`, nếu GUI gửi `position`, `setoption` hoặc `newgame` trước `stop`, luồng đọc lệnh chặn ở `join` ⇒ `stop` và cả `quit` không bao giờ được đọc: **treo vĩnh viễn**. `ref/CLP_ep1.md` không cấm trình tự này. Dòng bao phủ R6.4 ("protocol chờ search xong trước khi đổi") mô tả đúng hành vi nhưng bỏ qua hệ quả với `infinite` | `py -3.12 -I S1_evidence\obs_position_during_search.py <exe>`: cả 3 lệnh ⇒ "NO bestmove 5 s after stop", `quit` không thoát (bị kill sau 2 s). Log `obs_position_during_search.log` |

## 4. A3 — mẫu kiểm (seed 997000, kiểm bằng dữ liệu seed 801435)

| Dòng | Ý con | Kiểm chứng đã chạy | Kết quả |
| :--- | :--- | :--- | :--- |
| R7.2 | `camtime…xanhperiod` | 24 lượt T1/T4: mỗi bên dùng đúng đồng hồ của mình (Xanh `xanhtime 0 xanhperiod 300` khi Cam có 600 s ⇒ ≤ 289 ms; và ngược lại), 1 s + inc 0,5, đột tử 2 s, 6 s + 0,4 s; giới hạn = thời gian còn + period/inc của bên đi | xác nhận; 0 vi phạm |
| R1.5 | tiền trận | `audit_rules.py --random 300 --maxply 6 --seed 801435 --cpp …` (đường đi ngắn = thế còn tiền trận) | xác nhận: 304 thế, 16 403 nước, `cpp_checked=304`, `failures=0`, PASS |
| R5.4 | `see`/`see_rec` hoàn nguyên | (gián tiếp, chạy được) 3 thế ply > 30: `key` → `search 500` → `print` → `key`: thế và key không đổi, key tăng dần = tính lại; `bench 5` ×2 = 1 373 505. Bản ASan không dùng được cho dòng này vì dừng ở F-14 (không liên quan `see`) | xác nhận |
| R7.1 | `go movetime` | 40 lượt movetime 50/150/500/1000 × 5 thế × T1/T4; giới hạn movetime + 30 ms, nước hợp lệ | xác nhận; max 37 / 138 / 488 / 987 ms |
| R4.3 | PAT | Đường đi ngẫu nhiên không sinh được thế PAT (0/3000) ⇒ dựng thế: 20 000 thế (Vương Xanh đơn độc + quân Cam ngẫu nhiên). Engine liệt kê 79 thế PAT, **GUI xác nhận 79/79**; dev `search` trên thế PAT không crash, không có nước; 3 thế cha (Cam đi) có nước gây PAT theo GUI: engine cho điểm **29 999** (= thắng trong 1 ply) cả 3 | xác nhận (dòng `RESULT` của script in "SAI" do ngưỡng viết nhầm `> 30000`; VALUE_MATE = 30 000 nên chiếu/PAT trong 1 = 29 999 ≥ VALUE_MATE_BOUND — đã ghi chú trong log) |
| R4.6 | nước duy nhất gây lặp | Dựng 20 000 thế, lấy 5 thế có đúng 1 nước; trạng thái `state64` có lịch sử khiến nước đó là lần xuất hiện thứ 3. GUI: "Hoa (Thien Nhat Hoa …)" (Điều 5). Engine: `positionok`, đi đúng nước đó (hợp lệ), điểm cuối `cp 0` — 5/5 | xác nhận |
| R3.1 | LPPN khứ hồi | 1 500 thế: `lppn X` + `print` == X; `normalize_lppn` của GUI == X | xác nhận; 0/0 lệch |
| R8.1 | `eval_features` ↔ `EVW` | `EVW` = 101 số, `NAMES` (tune_hce) = 101; lệnh `features` trên 301 thế: mọi dòng 2 + 101 cột; thế dò `c L/P`: `res_L` (chỉ số 21) = 1, `res_P` (22) = −1 đúng thứ tự | xác nhận |

**8/8 dòng xác nhận** ⇒ A3 ĐẠT. Log: `A3_draw.log`, `A3_checks.log` (gồm cả `A3_pat2.py` và `A3_r46.py`).

## 5. A5 — test ở commit cha và ở HEAD (test = `tools/run_checks.py` của HEAD)

| F | Commit sửa | Cha | Ở cha | Ở HEAD |
| :--- | :--- | :--- | :--- | :--- |
| F-01 | `54dfaaf` | `02447a9` | FAIL 20/20: "no matching reply within 3s" sau `stop` (đúng triệu chứng treo) | PASS 20/20 |
| F-02 | `9e75813` | `9032949` | FAIL: không có `readyok` trong 1 s khi đang `infinite` | PASS (readyok 0 ms) |
| F-03 | `4548d3c` | `9e75813` | FAIL: mã thoát 3221226505 (crash `out_of_range`) | PASS |
| F-04 | `8b55e64` | `4548d3c` | FAIL: mã thoát 3221225620 (chia 0) | PASS |
| F-05 | `0220a41` | — | **không có test** (Evaluator: S1 ⇒ bắt buộc) | — |
| F-06 | `a08cdea` | `54dfaaf` | FAIL: thế sau LPPN bị từ chối = bàn trống | PASS |
| F-07 | `0d3a878` | `0220a41` | FAIL: "king in stack: accepted (positionok)" | PASS |
| F-08 | `a7c87b7` | `a08cdea` | FAIL: `match.py` thoát 1, `KeyError: 'a_is_cam'` (lần chạy đầu dùng `--tools-root` tương đối bị lỗi harness — đã chạy lại với đường dẫn tuyệt đối, chỉ tính lần sau) | PASS |
| F-09 | `9266632` | `0d3a878` | FAIL: `until()` vẫn chặn sau 4 s với timeout 1 s | PASS |
| F-10 | `89bee4f` | `9266632` | FAIL: `faults = None` | PASS |
| F-12 | `a731813` | — | **không có test** (Evaluator: S1 + G4) | — |

## 6. Danh sách TRƯỢT và cách tái hiện

1. **A1** — mở `reports/code_review_2026-11-30.md` §4b: dòng R10.1 "chờ số liệu"; R7.6, R9.1, R9.3, R9.6, R9.7 cột bằng chứng trống; §5 "tệp mới" ghi `engine/tests/` (không có tệp nào); dòng `search.cpp` thiếu F-14.
2. **A2** — D-01..D-03 không có trích chấp thuận người dùng; F-05, F-12 (S1 theo Evaluator) không có commit test; F-14, F-15 chưa vào bảng.
3. **A5** — `py -3.12 -I tools/run_checks.py --only …`: không có test nào cho F-05, F-12. Cách viết test F-05: xem mục 2 / `A5/F05_mutation.log`.
4. **B6** — `py -3.12 -I reports/sprint/S1_evidence/B6_measure.py <abs>\build-clang\kijin.exe reports/sprint/S1_evidence/B6_positions_727448.lppn`: ca 6 s + 0,4 s thế đầu 467–1 886 ms (5/6 lần > 500 ms). Đã được người dùng quyết "Giữ 500, sửa sau" ⇒ TRƯỢT trong S1.
5. **B9** — `tools\build.bat asan`; PATH thêm thư mục runtime clang; `build-asan\kijin.exe` với `x` / `search 1000` ⇒ `search.cpp:439:76: runtime error: signed integer overflow`, mã 1 (F-14).
6. **D1** — `count_warnings.py build_clang_HEAD.log …`: khóa `main.cpp:295/296/329` mới (baseline `284/285/318`), cùng cảnh báo `fopen`, tổng không tăng. Người dùng quyết qua §12 hoặc Generator bỏ 3 cảnh báo.
7. **D2** — `git log --stat cf68e29..HEAD`: `7769e4a`, `76161b8` gộp nhiều việc; `92c74d1` thông điệp không nêu việc.
8. **D5** — `run_checks.py` không chứa test A5 cho F-05, F-12 (phụ thuộc kết luận mức ở mục 2); các phần khác của D5 đạt.

## 7. Chưa chạy / đang chạy

- **B2:** 4 lần audit (15:52 / 16:02) bị gián đoạn cùng lúc ≈ 16:16 (tiến trình nền kết thúc mã 255, log dừng giữa phần HvH, không có dòng kết thúc). Một lần HvH 238 ván mất ≈ 55 phút/lần khi chạy 4 lần song song. Cùng lúc đó (16:13–16:16) máy xuất hiện **một trận không do Evaluator khởi chạy**: `E:\all-code\Code1\CLP_engine\Homei\tools\match.py --run kijin_v15_vs_homei_v46nnue_150ms` (4 tiến trình con, 4 cặp `Kijin_v1-5` / `Homei_v4-6_nnue` song song, CPU 41 %), chạy từ một môi trường Python khác (`antigravity`). Evaluator không đụng vào tiến trình này; vì không biết nó dùng bao nhiêu luồng (giới hạn 10 luồng) và không chắc xong trước 17:55, Evaluator **không chạy lại B2 hôm nay**. Chạy lại đủ 4 lần, cùng hạt giống, ngày làm việc kế tiếp. Các phép đo thời gian (B6 kết thúc 16:01:51; A3 R7.1/R7.2 xong 16:09) đều trước khi trận lạ bắt đầu.
- **B7, B10, C2, C4, C5 (sau sửa):** chưa chạy — ngày làm việc kế tiếp (theo chỉ đạo; trước khi chạy trận Evaluator đã kiểm diff phần tính giờ/đếm sự cố của `match.py`: `TOL_MS` không đổi; F-08/F-09/F-10/F-12 chạm phần đếm sự cố — F-12 thiếu test, xem G4).
- **A6:** chờ `reports/YYYY-MM-DD_S1.md`.

