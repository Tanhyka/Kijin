# Sprint S1 — Hợp đồng ĐÃ CHỐT: rà soát toàn bộ mã và sửa lỗi

- **Trạng thái:** CHỐT (2026-11-30). Nguồn: `S1_contract.md` bản 2 (người dùng duyệt) + `S1_evaluator_review.md` (32 đề xuất, Generator chấp nhận toàn bộ). Từ đây tiêu chí **không được xóa, nới, đổi cách đo**; muốn đổi phải ghi vào §12 kèm lý do và được người dùng duyệt trong chat.
- **Generator:** vai `kijin-engine-dev`. **Evaluator:** `kijin-evaluator` (`.claude/agents/kijin-evaluator.md`).
- **Baseline mã:** commit **`cf68e29`**. Baseline đo được (Evaluator, 2026-11-30): perft 4 = 26 244; `bench 5` = **1 373 505** nút (tất định, 4/4 lần); `bench 6` = **5 850 788** nút (`release/Kijin_v1-5.exe`; Evaluator đo lại trên build `cf68e29` trước khi sửa); NPS dao động giữa hai lần ≈ 2,8 %. `release/Kijin_v1-5.exe` được build **trước** `f476036` (đổi lệnh dev gensfen/features) nên chỉ dùng làm **đối thủ**; baseline mã cho A5/C1/C3/D1 là **build từ `cf68e29`**.
- **Cờ build:** clang-cl và MSVC đều đi nhánh `/W4 /permissive-` của `engine/CMakeLists.txt` (nhánh `-Wall -Wextra` không dùng trên máy này).

## 1. Mục tiêu
Đọc lại **toàn bộ** mã Kijin, tìm lỗi (đúng luật, độ vững, thời gian, tương tranh luồng, công cụ), sửa, để lại test tái hiện. Không thêm tính năng, không đổi lượng giá, không đổi tham số search. Mọi thay đổi chỉ nhằm sửa lỗi.

## 2. Phạm vi
**Đọc 100 %, sửa nếu có lỗi:** mọi tệp trong `git ls-files engine tools` tại `cf68e29` (trừ `.gitkeep`): `engine/src/core.cpp`, `core.h`, `bitboard.h`, `search.cpp`, `search.h`, `eval.cpp`, `protocol.cpp`, `json.cpp`, `json.h`, `main.cpp`; `engine/CMakeLists.txt`; `tools/match.py`, `ladder.py`, `gensfen.py`, `tune_hce.py`, `audit_rules.py`, `window.py`, `make_openings.py`, `probe_engine.py`, `texel_material.py`, `build.bat`, `build_ref.bat`.

**Ngoài phạm vi:** NNUE; lượng giá/trọng số; pruning/LMR/singular mới; tham số quản lý thời gian; sách khai cuộc; tính năng mới (kể cả `--resume` cho `match.py`, trừ khi người dùng đồng ý); `CLP_engine\Homei`, `Ryuugin`; push GitHub; `Engineimproving.*`, `Kijin.md`, `CLAUDE.md`, `.claude/**`, `ref/**`, `data/**`.

## 3. Sản phẩm bàn giao
1. `reports/code_review_<ngày>.md`: (a) bảng phát hiện: mã `F-nn`, `file:dòng`, mức S0/S1/S2, mô tả, cách tái hiện, commit test, commit sửa, `bench 5` sau commit sửa; (b) **bảng bao phủ**: một dòng cho mỗi tệp ở §2 và một dòng cho **mỗi ý con** của R1–R10 (§4), kết luận "đã kiểm — không lỗi — bằng chứng" hoặc "lỗi F-nn"; (c) mục "tệp mới" (test, `run_checks.py`); (d) mục **"Nợ kỹ thuật"**.
2. Commit: với mỗi lỗi S0/S1, một commit **test** (trước) và một commit **sửa** (sau), thông điệp nêu `F-nn`.
3. Test ở `engine/tests/` và/hoặc `tools/`, chạy qua `tools/run_checks.py` (§6 D5).
4. Tùy chọn CMake build sanitizer (`build-asan`) cho B9 nếu có sửa mã engine.
5. `release/Kijin_v1-5a.exe` nếu có thay đổi mã engine (nêu rõ nếu không phát hành).
6. `reports/YYYY-MM-DD_S1.md` (A6); `reports/rejected.md` nếu có sửa bị bỏ.

## 4. Danh sách rà soát (mỗi ý con = một dòng trong bảng bao phủ)
- **R1 Luật:** sinh nước single; team; rotate; drop; tiền trận; Đội; thả quân (hàng cấm, quân cuối tay); chồng ≤ 38; chiếu; `in_check` khi thiếu Vương; make/unmake hoàn nguyên `h`, `stk`, `pris`, `res`, `ksq`, `occ`, key.
- **R2 Hash:** Zobrist tăng dần = tính lại (tiền trận, xoay, thả); khóa đủ thành phần (81 chồng quân + reserve + prisoners + lượt).
- **R3 LPPN:** khứ hồi parse/format; đầu vào hỏng/thiếu trường/chồng quá cao không crash, trả lỗi rõ.
- **R4 Lặp & kết thúc:** Điều 4; Điều 5; PAT; `occurrences`/`game_counts` nhất quán với trọng tài; lịch sử dài truyền qua `position state64` (mảng history ≥ 300 nút); nước duy nhất còn lại gây lặp.
- **R5 Search:** `tt_store/tt_probe` điều chỉnh mate theo ply; biên mảng `keys_`, `killers_`, `cidx_`, `cont_`, `caphist_` gần `MAX_PLY`; qsearch giới hạn độ sâu; `see`/`see_rec` hoàn nguyên; `mate1_score` khi lặp; root filter khi không còn nước; thế không có nước hợp lệ; null move trong thế nguy hiểm.
- **R6 Đa luồng:** race `root_best`, `completed_*`, `nodes`, TT khóa xor; dừng luồng phụ; `set_threads` giữa ván; rò luồng khi `stop`/`quit`.
- **R7 Thời gian & giao thức:** `go movetime`; `camtime/xanhtime/caminc/xanhinc/camperiod/xanhperiod`; `infinite`; `depth`; `nodes`; `move_overhead_ms`; không vượt giờ 150 ms / 1 s / 6 s + 0,4 s; `stop` trả nước hợp lệ; `isready`; bắt tay `clp 1`; lệnh lạ không crash.
- **R8 Lượng giá & dữ liệu:** `eval_features` ↔ `EVW` (số chiều/thứ tự); đối xứng màu; `gensfen`/`features` (3 và 5 trường); `tune_hce.py` ↔ NAMES.
- **R9 Công cụ:** `match.py` (tính giờ/dung sai, đếm sự cố, khai cuộc, LPGF, đồng thời, Elo/LOS; docstring hứa `--resume` nhưng không có = phát hiện R9, sửa docstring hoặc ghi nợ); `ladder.py`; `window.py`; `audit_rules.py` (`CppRef.legal` trả `None` = thế bị bỏ qua).
- **R10 Xây dựng:** build clang-cl/MSVC sạch cảnh báo; build tăng dần; không có đường dẫn tuyệt đối cứng của máy trong mã engine.

## 5. Phân loại lỗi
- **S0:** crash, nước bất hợp lệ, sai luật, sai hash, hết giờ, deadlock/race gây sai kết quả.
- **S1:** hành vi sai không crash (mate sai, lặp sai, thống kê công cụ sai, đọc/ghi dữ liệu sai, công cụ báo PASS khi có FAIL).
- **S2:** chất lượng mã/độ rõ.
**Mọi S0 và S1 phải sửa**, trừ **lỗi thiết kế** không sửa gọn được trong sprint: ghi vào "Nợ kỹ thuật" (mô tả, hậu quả, đề xuất, ước lượng), chỉ hợp lệ khi **người dùng chấp thuận trong chat** — trích nguyên câu và ngày. S0 không được đưa vào nợ. S2 sửa nếu rẻ và không đổi hành vi. **Evaluator kiểm lại mức của mọi phát hiện**; mục Evaluator xếp S0/S1 mà Generator xếp S2 thì xử lý như S0/S1 hoặc đưa người dùng quyết.

## 6. Quy tắc chung của nghiệm thu
- **G1 Môi trường và bằng chứng.** Baseline: Evaluator `git archive cf68e29` → `reports/sprint/S1_evidence/src_cf68e29/`, build bằng `tools\build.bat` của chính thư mục đó. HEAD: build **sạch** (xóa `build-clang`, `build-msvc`, `build-asan` trước). Evaluator được ghi `games/S1_*` cho `match.py` và sao mọi `summary.json` vào `S1_evidence/`. Mỗi log ghi: commit, SHA-256 exe, lệnh đầy đủ, giờ bắt đầu/kết thúc, `git status --short`.
- **G2 Số ván cố định.** Mọi trận (B7, B10, C2, C4, C5) chạy **đúng** số ván đã ghi, không dùng `--stop-los`, `--fast-pass`, `--minutes`. Trận bị gián đoạn ⇒ bỏ toàn bộ phần dở, chạy lại từ đầu cùng hạt giống; không ghép.
- **G3 Đếm sự cố.** Sự cố bên Kijin đếm từ `games_detail`: mọi ván có `reason` do bên A (Kijin sau sửa) với `crash`, `no reply`, `timeout`, `illegal`, `returned no move`; cộng mọi ván `startup failure` (bất kể bên nào). Trận hợp lệ khi **0 `startup failure`** và mọi ván `plies > 0`. Ván kết thúc vì sự cố **bên B** liệt kê riêng, **không tính** vào số ván tối thiểu (chạy bù cho đủ).
- **G4 Thước đo không bị nới.** Sau sprint `TOL_MS` của `match.py` ≤ 100; luật hết giờ (`ms > allowed + TOL_MS`) không nới. Mọi thay đổi phần tính giờ / đếm sự cố / tổng hợp của `match.py` là một `F-nn` riêng có test; Evaluator kiểm diff phần này trước khi chạy trận bằng `match.py` của HEAD. Mỗi trận báo thêm `max(max_ms[A] − allowed)`.
- **G5 Hạt giống.** Evaluator chọn mọi hạt giống lúc nghiệm thu (`secrets.randbelow(10**6)`, ghi vào `S1_result.md`); Generator không biết trước. Ngoại lệ: C5 dùng một hạt giống cố định ghi ở §11 cho cả baseline và sau sửa.
- **G6 Đạt/trượt.** Mọi tiêu chí **cứng**. TRƯỢT, "không chạy được", "chưa đo", "mẫu nhỏ hơn quy định" ⇒ sprint TRƯỢT.

## 7. Tiêu chí nghiệm thu (26 tiêu chí cứng)

### A. Độ sâu và mức hoàn thiện
| Mã | Tiêu chí | Kiểm chứng |
| :--- | :--- | :--- |
| A1 | Bảng bao phủ có dòng cho **mỗi tệp** ở §2 (theo `git ls-files engine tools` tại `cf68e29`, trừ `.gitkeep`) và **mỗi ý con** R1–R10; không dòng trống; tệp mới liệt kê riêng | Đối chiếu `git ls-files` với bảng |
| A2 | Mọi phát hiện có `file:dòng`, mức, cách tái hiện, commit test + commit sửa (hoặc mục nợ kỹ thuật có trích chấp thuận); Evaluator kiểm lại mức của **mọi** phát hiện (§5) | Đọc bảng, kiểm 100 % |
| A3 | Tập mẫu = mọi dòng "đã kiểm — không lỗi". Evaluator rút **≥ 8** dòng bằng `random.Random(seed).sample(...)` **sau khi** bảng đã nộp; mẫu phủ **≥ 5 nhóm R** và có ≥ 1 dòng thuộc R5, R6 hoặc R7 (rút thêm nếu chưa đủ, không thay dòng đã rút). Mỗi dòng: một kiểm chứng **chạy được** (lệnh, script, fuzz), không đọc mã. Phải xác nhận 8/8 (tất cả dòng đã rút); một dòng sai ⇒ TRƯỢT và thành phát hiện mới | `S1_result.md`: hạt giống, dòng rút, kiểm chứng, log |
| A4 | `git diff cf68e29..HEAD -- engine tools \| grep '^+' \| grep -E 'TODO\|FIXME\|XXX\|#if 0'` rỗng; không cảnh báo unused mới (`-Wunused-*`, C4100/C4189/C4505) trong build D1 | Lệnh + log build |
| A5 | Mọi S0/S1 có test; commit test **trước** commit sửa. Evaluator chạy test ở **commit cha của commit sửa** và ở HEAD: cha FAIL bằng **assertion đúng triệu chứng** của `F-nn` (không phải lệnh không biết, import, thiếu tệp, timeout harness), HEAD PASS. Lỗi chỉ ở `tools/`: test chạy công cụ của chính commit được kiểm. Lỗi không tất định: cha FAIL ≥ 1/20 lần (hoặc ASan/UBSan báo), HEAD PASS 20/20 | Log từng test ở hai commit |
| A6 | `reports/YYYY-MM-DD_S1.md` có: số phát hiện theo mức (tìm/sửa/nợ); `bench 5`, `bench 6` trước/sau; NPS trước/sau; B7/B10/C2/C4/C5 (W-L-D, điểm, LOS); việc chưa làm; `rejected.md` cập nhật nếu có | Đọc tệp |

### B. Khả năng hoạt động
| Mã | Tiêu chí | Kiểm chứng |
| :--- | :--- | :--- |
| B1 | perft 1–4 = 18 / 324 / 2 916 / 26 244 trên `build-clang\kijin.exe` **và** `build-msvc\kijin.exe` (build sạch HEAD), và trên `release/Kijin_v1-5a.exe` nếu phát hành | Lệnh dev qua stdin (dòng đầu `x`) |
| B2 | `py -3.12 -I tools/audit_rules.py build-clang\kijin.exe --random 1000 --seed <s> --hvh --cpp build-ref\clp_core_check.exe` với **3 hạt giống** do Evaluator chọn (khác 91, 92 và mọi hạt giống trong `engine/tests`, `run_checks.py`); lặp 1 lần với `build-msvc\kijin.exe`. Mỗi lần: `failures=0`, `hvh: 238 games`, `cpp_checked == positions` | Log |
| B3 | `selfcheck 2000` và `mate1check 2000`, mỗi lệnh ≥ 3 hạt giống. PASS khi **không có dòng bắt đầu bằng `FAIL`** và có dòng `OK nodes=<N> …` đúng N yêu cầu (bỏ qua đúng một dòng `error unknown command` do dòng `x`); tổng `mate_nodes` > 0 và `mated_children` > 0. Nếu sau sửa FAIL trả mã thoát ≠ 0 thì kiểm cả mã thoát | Log |
| B4 | Test riêng: (a) ≥ 200 000 nước ngẫu nhiên trên ≥ 5 hạt giống, key tăng dần = tính lại, in số nước; (b) ≥ 1 000 thế: đổi riêng từng thành phần (lượt; ±1 một loại reserve mỗi bên; ±1 prisoners mỗi bên; hoán đổi hai tầng một chồng; tiền trận còn/không) ⇒ key **khác**; LPPN giống ⇒ key giống. 0 vi phạm | `run_checks.py` |
| B5 | (a) ≥ 10 000 LPPN hỏng/biên qua lệnh dev `lppn` **và** ≥ 10 000 payload `position state64` hỏng (base64, JSON, thiếu trường, chồng > 38, số âm/rất lớn); (b) ≥ 2 000 dòng lệnh giao thức ngẫu nhiên theo ngữ pháp ghi trong test. Harness gửi `stop` nếu 1 s chưa có `bestmove`. "Treo" = 5 s sau `stop` không có `bestmove`, hoặc `isready` (khi không search) 5 s không `readyok`. `quit` ⇒ thoát ≤ 2 s, mã 0. Đầu vào lỗi trả `error …` hoặc bị bỏ qua; 0 crash, 0 treo | `run_checks.py` |
| B6 | Mỗi ca × Threads ∈ {1, 4} × ≥ 5 thế (thế đầu + 4 thế giữa ván do Evaluator chọn) × 3 lần; đo `perf_counter` từ `go` tới dòng `bestmove`. Giới hạn: `movetime 150` ≤ 180 ms; `movetime 1000` ≤ 1 030 ms; `camtime 6000 xanhtime 6000 camperiod 400 xanhperiod 400` ≤ 500 ms ở thế đầu, ≤ t/4 + 400 ms ở thế khác; byoyomi thuần `camtime 0 xanhtime 0 camperiod 400 xanhperiod 400` ≤ 430 ms; `camtime 6000 xanhtime 6000 caminc 100 xanhinc 100` ≤ t/4 + 130 ms; `go infinite` + `stop` sau 200 ms: `bestmove` ≤ 100 ms sau `stop`; `go depth 6`: có `info` depth 6; `go nodes 100000`: nodes cuối ≤ 110 000 (1 luồng) / ≤ 120 000 (4 luồng). Mỗi ca đúng **một** `bestmove`, nước hợp lệ theo `ref/gui` | Script giao thức |
| B7 | `--a` = `release/Kijin_v1-5a.exe` (bench = build sạch HEAD) hoặc build sạch HEAD nếu không phát hành; `--b release/Kijin_v1-5.exe --threads 4 --hash 256 --concurrency 1 --openings data/openings/ladder.txt --seed <s>`; **đúng** 200 / 40 / 20 ván ở `150` / `1000` / `6000+400b`. **0 sự cố Kijin** theo G3 | `match.py` |
| B8 | (a) `bench 5` 3 lần, cả 3 = bench HEAD đã ghi; (b) giao thức `clp 1`, `Threads 4`, `Hash 256`: 20 × `go movetime 200` cùng thế + 20 lần trên ≥ 3 thế khác; (c) 50 × `go infinite` rồi `stop` sau trễ ngẫu nhiên 0–50 ms; (d) đổi Threads 1 → 4 → 2 → 4 giữa các `go`; (e) `quit` khi đang search ⇒ thoát ≤ 2 s. 0 crash, đúng một `bestmove` mỗi `go`, nước hợp lệ theo `ref/gui` | `run_checks.py` |
| B9 | (Nếu sửa mã engine) build `build-asan`: clang-cl `/MD -fsanitize=address,undefined -fno-sanitize-recover=undefined`, chạy với `PATH` có `C:\Program Files\LLVM\lib\clang\23\lib\windows`. Chạy perft 4, `selfcheck 500`, 3 thế `search 1000`, và một lần giao thức Threads=4 `go movetime 1000` + `go infinite`/`stop` + `quit`. Log không có `ERROR: AddressSanitizer` và `runtime error:`; mọi tiến trình thoát mã 0 | Log |
| B10 | Trước trận: sao `Homei_v4-7.exe` vào `opponents/` (SHA-256), thăm dò bằng `tools/probe_engine.py` và một ván `--light`, ghi tham số (`--b-nnue` hay không — nếu cần thì `opponents/homei_v46_gen1.nn`, **giả định**; `OwnBook=1`). Trận Kijin sau sửa vs v4-7, `--threads 4 --hash 256 --concurrency 1 --openings data/openings/ladder.txt --seed <s>`, **đúng** 60 / 20 / 20 ván ở `150` / `1000` / `6000+400b`. Hợp lệ theo G3; **0 sự cố Kijin** | `match.py` |

### C. Hiệu năng và sức mạnh (không hồi quy)
| Mã | Tiêu chí | Kiểm chứng |
| :--- | :--- | :--- |
| C1 | Áp dụng **khi và chỉ khi** `bench 5` build sạch clang HEAD = 1 373 505; khi đó `bench 6` cũng phải = 5 850 788 (đã đo lại trên build `cf68e29`) và `bench 5` build MSVC HEAD = `bench 5` build MSVC `cf68e29`. Bất kỳ số nào khác ⇒ áp dụng C2 | `bench 5`, `bench 6` |
| C2 | Đúng 200 ván, điều kiện như B7 ở 150 ms (trận 150 ms của B7 dùng chung nếu đúng điều kiện). LOS = `los` trong `summary.json`. **LOS ≤ 0,05 ⇒ TRƯỢT**; LOS > 0,05 ⇒ ĐẠT (nếu < 0,95, báo cáo ghi "không chứng minh được không hồi quy, chấp nhận vì là sửa lỗi"). Evaluator build lại mọi commit mà `bench 5` đổi so với commit trước, xác nhận nó thuộc đúng `F-nn` | `match.py`, log bench theo commit |
| C3 | So **cùng loại build**: clang sạch `cf68e29` vs HEAD (cùng `build.bat`); nếu phát hành thì thêm `release/Kijin_v1-5a.exe` vs `release/Kijin_v1-5.exe`. Chạy xen kẽ B, H, B, H, B, H trong một phiên, máy không có việc nặng (ghi tải CPU trước khi đo). Trung bình NPS(H) / trung bình NPS(B) **≥ 0,97** cho mỗi cặp. **Một loạt duy nhất**, không đo lại để chọn | `bench 5` ×6 mỗi cặp |
| C4 | Kijin sau sửa vs `opponents/Homei_v4-1.exe`, `--threads 4 --hash 256 --tc 150 --openings data/openings/ladder.txt --seed <s> --concurrency 1`, **đúng** 40 ván. `score` ≥ **0,48** (baseline 0,63 ở `reports/2026-11-30_lo2_G0.md` − 0,15) | `match.py` |
| C5 | Baseline: Evaluator chạy `release/Kijin_v1-5.exe` vs v4-7 **trước commit sửa đầu tiên**, đúng 60 ván, 150 ms, điều kiện như B10 với hạt giống §11; lưu `S1_evidence/C5_baseline/`; ghi hạt giống, tham số v4-7, SHA-256 hai exe vào §11. Sau sửa: cùng thông số. Cả hai hợp lệ theo G3. Điểm sau sửa ≥ điểm baseline − 0,10 | Hai `summary.json` |

### D. Chất lượng mã
| Mã | Tiêu chí | Kiểm chứng |
| :--- | :--- | :--- |
| D1 | Build sạch bằng `tools\build.bat clang` và `msvc` với cờ hiện tại (`/W4 /permissive-` cả hai). Evaluator ghi số cảnh báo baseline `cf68e29` (khóa `tệp:dòng:mã`, bỏ trùng) vào §11 **trước khi sửa**. HEAD: không khóa mới; tổng không tăng. Không hạ mức cảnh báo, không thêm `#pragma`/cờ tắt cảnh báo | Log build |
| D2 | Commit nhỏ, một việc, thông điệp nêu `F-nn`; test và sửa tách commit; không commit thay đổi không liên quan | `git log --stat cf68e29..HEAD` |
| D3 | Comment code tiếng Anh, tài liệu tiếng Việt; không đổi tên/giao diện công khai ngoài cần thiết | `git diff` |
| D4 | `git diff --name-only cf68e29..HEAD` chỉ gồm: tệp ở §2, tệp mới trong `engine/tests/`, `tools/run_checks.py` và script test mới trong `tools/`, `reports/**`. Không có `Kijin.md`, `CLAUDE.md`, `.claude/**`, `ref/**`, `data/**`, đường dẫn ngoài Kijin | Lệnh |
| D5 | `tools/run_checks.py` chạy test **lần lượt** (test riêng được dùng Threads=4 khi tiêu chí yêu cầu: B6, B8), tổng < 15 phút; gồm mọi test A5, B3, B4, B5, B6, B8; in PASS/FAIL mỗi test; mã thoát ≠ 0 nếu có FAIL. Evaluator chạy `run_checks.py` của HEAD trên exe baseline `cf68e29`: phải có FAIL và mã thoát ≠ 0 | Chạy, đo giờ |

## 8. Quy trình
1. **Chuẩn bị (Evaluator, trước commit sửa đầu tiên):** build baseline `cf68e29` (G1); đo `bench 6`, số cảnh báo D1; sao và thăm dò v4-7 (B10); chạy baseline C5; ghi các số vào §11.
2. Generator đọc mã, nộp `code_review_<ngày>.md` (chưa sửa). Evaluator kiểm A1, A2, rút mẫu và chạy A3.
3. Generator viết test → commit, sửa → commit (A5, D2), ghi `bench 5` sau mỗi commit sửa.
4. Evaluator nghiệm thu đủ §7, ghi `S1_result.md` (ĐẠT/TRƯỢT + lệnh + số liệu + log).
5. TRƯỢT ⇒ Generator chỉ sửa đúng mục TRƯỢT, không đổi tiêu chí, nghiệm thu lại. Tối đa **3 vòng**; quá 3 vòng ⇒ dừng, báo người dùng.

## 9. Chống hạ chuẩn
- Tiêu chí chỉ đổi qua §12 với lý do + người dùng duyệt.
- Báo cáo Generator không thay `S1_result.md`; Evaluator không dựa lời Generator.
- Evaluator chọn hạt giống và mẫu A3 sau khi Generator nộp; G2 cấm dừng sớm/ghép phần.
- Thước đo (`match.py`) không được nới (G4).

## 10. Tài nguyên và ràng buộc
- Việc nặng (B2 lớn, B7, B10, C2, C4, C5) chỉ khi `tools/window.py` OPEN (T2–T6, 00:01–18:00), ≤ 10 luồng, trận 4 luồng/bên chạy 1 ván một lúc. Trận nào không thể xong trước 18:00 thì không bắt đầu.
- Ước lượng máy: **≈ 9–10 giờ trận + ≈ 1 giờ audit/test**, có thể kéo dài 2 ngày làm việc. Đọc + sửa: ước lượng 5–11 giờ. Chỉ là ước lượng.
- Chỉ ghi trong `CLP_engine\Kijin`. Không push GitHub. Không mở `Homei` (trừ sao `All engine release\Homei_v4-7.exe`), không dùng Ryuugin.

## 11. Thông số ghi trước khi sửa (Evaluator điền ở bước chuẩn bị)
| Mục | Giá trị |
| :--- | :--- |
| SHA-256 `release/Kijin_v1-5.exe` | `A3DBED62FF9A19761B2EC7DFDD69E59C11FA44645B2C0275A6BD9F8F335025F9` |
| SHA-256 build clang / MSVC `cf68e29` | clang `87B162B7B16828F0D6CA0CDE779DA1A968B85AD6D96307A59BA01A61E013392C` / MSVC `BDFCA568657437A3A459B1889195845A36C5F9E88066121873E1E9BEB6A43597` (build tại `S1_evidence/src_cf68e29/build-{clang,msvc}`, 2026-11-30 15:08) |
| `bench 6` build clang `cf68e29` | **5 850 788** (khớp kỳ vọng); `bench 5` clang = 1 373 505 |
| `bench 5` build MSVC `cf68e29` | **1 373 505** |
| Số cảnh báo D1 `cf68e29` (clang / MSVC) | **3 / 4** (khóa duy nhất `tệp:dòng:mã`). clang: `main.cpp:284/285/318:-Wdeprecated-declarations`; MSVC: `main.cpp:284/285/318:C4996`, `search.cpp:436:C4701`. Danh sách: `S1_evidence/warnings_{clang,msvc}_cf68e29.txt` |
| SHA-256 `opponents/Homei_v4-7.exe`; tham số NNUE | `88CB295BD748C254D94FDCA22E8199354DAF2B93DB72633B65DC271CBCC590EC` (trùng bản gốc `All engine release`). **Không truyền `--b-nnue`** (chạy được không cần mạng: probe + 2 ván `--light` bình thường; option `UseNNUE` mặc định 1, `NNUEFile` mặc định rỗng, `match.py` không gửi hai option này); `OwnBook=1` (mặc định `match.py`), Threads 4, Hash 256 |
| Hạt giống C5 | **813014** (`secrets.randbelow(10**6)`) |
| Kết quả baseline C5 (W-L-D, score) | **14-46-0, score 0,2333** (Elo −206,7, CI95 [−336; −115], LOS 0,0); hợp lệ G3: 0 startup failure, mọi ván plies > 0, 0 sự cố bên A và bên B; max_ms A = 143,1 ms. `S1_evidence/C5_baseline/summary.json` |

## 12. Ghi chú cho người dùng và lịch sử thay đổi
- **Lưu ý B6 (byoyomi 6 s + 0,4 s ≤ 500 ms ở thế đầu):** theo Evaluator, giới hạn cứng của bộ quản lý thời gian ở điều kiện này ≈ 1,9 s (soft ≈ 585 ms); hiện đo được 360 ms. Nếu bản baseline trượt ngưỡng này thì đó là hành vi thiết kế quản lý thời gian; sửa nó là đổi tham số search (ngoài phạm vi §1) ⇒ **dừng và đưa người dùng quyết**, không tự đổi ngưỡng.
- **2026-11-30, quyết định người dùng về B6:** "Giữ 500, sửa sau". Ngưỡng B6 **không đổi** (≤ 500 ms ở thế đầu, 6 s + 0,4 s). Đo được 979 ms (HEAD) / 710 ms (build `cf68e29`) / 638 ms (`release/Kijin_v1-5.exe`) ở 1 luồng ⇒ B6 sẽ **TRƯỢT** trong S1; việc chỉnh quản lý thời gian chuyển sang sprint sau (ngoài phạm vi §1 của S1).
- 2026-11-30: `S1_contract.md` bản 1 (Generator) → bản 2 (gộp 5 quyết định người dùng) → `S1_evaluator_review.md` (32 đề xuất) → bản chốt này (Generator chấp nhận cả 32).
