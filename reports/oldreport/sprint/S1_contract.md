# Sprint S1 — Hợp đồng: rà soát toàn bộ mã và sửa lỗi

- **Trạng thái:** BẢN CUỐI TRÌNH DUYỆT (2026-11-30, bản 2): đã gộp quyết định của người dùng về 5 câu hỏi (§10). Chờ người dùng duyệt; sau duyệt mới tạo `kijin-evaluator` để phản biện lần cuối và chốt `S1_agreed.md`. **Chưa viết dòng code nào của sprint.**
- **Generator:** vai `kijin-engine-dev`. Ghi chú: hồ sơ agent này nằm trong `.claude/agents/` nhưng không có trong danh sách agent mà phiên hiện tại gọi được, nên bản đề xuất do phiên chính viết thay; khi chạy sprint nếu agent gọi được thì dùng agent.
- **Evaluator:** `kijin-evaluator` (chưa tạo; tạo sau khi người dùng duyệt contract). Evaluator phản biện vào `S1_evaluator_review.md`, hai bên chốt `S1_agreed.md`, kết quả vào `S1_result.md`.
- **Baseline (đo trước sprint, `release/Kijin_v1-5.exe`, commit `cf68e29`):** perft 4 = 26 244; `bench 5` = 1 373 505 nút (NPS ≈ 0,77 M, dao động theo máy); `engine/tests/` rỗng (không có test đơn vị); build clang-cl, cờ `-Wall -Wextra`.

## 1. Mục tiêu
Đọc lại **toàn bộ** mã của Kijin, tìm lỗi (đúng luật, độ vững, thời gian, tương tranh luồng, công cụ), sửa, và để lại test tái hiện để lỗi không quay lại. Không thêm tính năng sức mạnh, không đổi lượng giá, không đổi tham số search. Mọi thay đổi chỉ nhằm sửa lỗi.

## 2. Phạm vi
**Trong phạm vi (đọc 100 %, sửa nếu có lỗi):**
`engine/src/core.cpp`, `core.h`, `bitboard.h`, `search.cpp`, `search.h`, `eval.cpp`, `protocol.cpp`, `json.cpp`, `json.h`, `main.cpp`; `engine/CMakeLists.txt`; `tools/match.py`, `ladder.py`, `gensfen.py`, `tune_hce.py`, `audit_rules.py`, `window.py`, `make_openings.py`, `probe_engine.py`, `texel_material.py`.

**Ngoài phạm vi:** NNUE; thay đổi lượng giá/trọng số; pruning/LMR/singular mới; sách khai cuộc mới; mọi thứ trong `CLP_engine\Homei`, `Ryuugin`; push GitHub; ghi `Engineimproving.*` (người dùng nói khoan cập nhật).

## 3. Sản phẩm bàn giao
1. `reports/code_review_<ngày>.md`: bảng phát hiện (mã `F-nn`, `file:dòng`, mức S0/S1/S2, mô tả, cách tái hiện, trạng thái sửa) và **bảng bao phủ** (mỗi tệp trong phạm vi + từng mục danh sách ở §4: "đã kiểm — không lỗi — bằng chứng" hoặc "lỗi F-nn").
2. Các commit sửa lỗi (mỗi lỗi một commit, thông điệp nêu `F-nn`).
3. Test tái hiện: `engine/tests/` (lệnh dev của `kijin`, hoặc script `tools/`) cho mọi lỗi S0/S1, chạy bằng một lệnh duy nhất `tools/run_checks.py` (do sprint tạo) in PASS/FAIL từng test.
4. `release/Kijin_v1-5a.exe` (bản sau sửa) nếu có thay đổi mã engine; nếu không có lỗi engine nào, nêu rõ và không phát hành.
5. Cập nhật `reports/rejected.md` cho sửa lỗi bị bỏ; báo cáo `reports/YYYY-MM-DD_S1.md`.

## 4. Danh sách rà soát bắt buộc (từng mục phải có kết luận trong bảng bao phủ)
- **R1 Luật:** sinh nước single/team/rotate/drop/tiền trận; Đội; thả quân (kể cả hàng cấm, quân cuối tay); chồng ≤ 38; chiếu và `in_check` khi thiếu Vương; make/unmake hoàn nguyên đúng mọi trường (`h`, `stk`, `pris`, `res`, `ksq`, `occ`, key).
- **R2 Hash:** Zobrist tăng dần = Zobrist tính lại từ đầu sau mọi nước (kể cả tiền trận, xoay, thả); khóa gồm đủ thành phần (§Kijin.md "khóa = 81 chồng quân + reserve + prisoners + lượt").
- **R3 LPPN:** parse/format khứ hồi; đầu vào hỏng/thiếu trường/chồng quá cao không làm crash, trả lỗi rõ.
- **R4 Lặp & kết thúc:** Điều 4, Điều 5, PAT; `occurrences`/`game_counts` nhất quán giữa search và trọng tài; lịch sử `position ... moves` dài; nước duy nhất còn lại gây lặp.
- **R5 Search:** `tt_store/tt_probe` điều chỉnh điểm mate theo ply; biên mảng (`keys_`, `killers_`, `cidx_`, `cont_`, `caphist_`) ở ply gần `MAX_PLY`; qsearch giới hạn độ sâu; `see`/`see_rec` hoàn nguyên bàn cờ; `mate1_score` không trả mate sai khi lặp; root filter khi không còn nước; xử lý thế không có nước hợp lệ; null move trong thế nguy hiểm.
- **R6 Đa luồng:** race trên `root_best`, `completed_*`, `nodes`, TT khóa xor; dừng luồng phụ; `set_threads` đổi giữa ván; không rò luồng khi `stop`/`quit`.
- **R7 Thời gian & giao thức:** `go` với `movetime`, `camtime/xanhtime/caminc/xanhinc/camperiod/xanhperiod`, `infinite`, `depth`, `nodes`; `move_overhead_ms`; không vượt giờ ở 150 ms, 1 s, 6 s + 0,4 s (đo trong trận); `stop` trả nước hợp lệ; `isready`, bắt tay `clp 1`; lệnh lạ không làm crash.
- **R8 Lượng giá & dữ liệu:** `eval_features` ↔ `EVW` (số chiều/thứ tự, đối xứng hai bên: lật màu cho cùng điểm); `gensfen`/`features` (định dạng cũ 3 trường và mới 5 trường); `tune_hce.py` ↔ NAMES.
- **R9 Công cụ:** `match.py` (tính giờ và dung sai, đếm hết giờ, khai cuộc, LPGF, đồng thời, tổng hợp Elo/LOS), `ladder.py` (điều kiện qua bậc, tham số truyền cho `match.py`), `window.py` (khung giờ), `audit_rules.py`.
- **R10 Xây dựng:** build clang-cl và MSVC sạch cảnh báo; không phụ thuộc vào đường dẫn tuyệt đối cứng của máy trong mã engine.

## 5. Phân loại lỗi
- **S0:** crash, nước bất hợp lệ, sai luật, sai hash, hết giờ, deadlock/race gây sai kết quả.
- **S1:** hành vi sai nhưng không crash (mate sai, lặp sai, thống kê công cụ sai, đọc/ghi dữ liệu sai).
- **S2:** chất lượng mã/độ rõ (tên, comment, cảnh báo, mã chết).
Yêu cầu: **mọi S0 và S1 tìm được đều phải sửa**, trừ **lỗi thiết kế** (không thể sửa gọn trong sprint này, ví dụ `gensfen` bỏ qua Điều 5): lỗi thiết kế được ghi vào mục **"Nợ kỹ thuật"** của `code_review_<ngày>.md` (mô tả, hậu quả, đề xuất sửa, ước lượng) và chỉ được coi là hợp lệ khi **người dùng chấp thuận bằng văn bản trong chat**; lỗi crash/sai luật/hết giờ (S0) không được đưa vào nợ kỹ thuật. S2 sửa nếu rẻ và không đổi hành vi.

## 6. Tiêu chí nghiệm thu
Mọi tiêu chí **cứng**; một tiêu chí TRƯỢT hoặc KHÔNG CHẠY ĐƯỢC = sprint TRƯỢT. Evaluator tự chạy lệnh trong cột "Kiểm chứng", từ bản build sạch của chính nó, lưu log vào `reports/sprint/S1_evidence/`.

### A. Độ sâu và mức hoàn thiện
| Mã | Tiêu chí | Kiểm chứng |
| :--- | :--- | :--- |
| A1 | `code_review_<ngày>.md` có bảng bao phủ: **mỗi** tệp ở §2 và **mỗi** mục R1–R10 có kết luận, không để trống | Evaluator đối chiếu danh sách tệp (`git ls-files engine tools`) với bảng |
| A2 | Mỗi phát hiện có `file:dòng`, mức, cách tái hiện, commit sửa (hoặc lý do + chấp thuận của người dùng) | Đọc bảng; kiểm 100 % S0/S1 |
| A3 | **Kiểm mẫu độc lập:** Evaluator chọn ngẫu nhiên ≥ 8 mục "đã kiểm — không lỗi" và tự viết/chạy một kiểm chứng (fuzz, lệnh dev, test) cho từng mục; ≥ 8/8 xác nhận không lỗi, nếu có mục sai → sprint TRƯỢT và mục đó thành phát hiện mới | `S1_result.md` ghi mục chọn, hạt giống, bằng chứng |
| A4 | Không có TODO/FIXME/mã chết mới do sprint thêm | `git diff <baseline>..HEAD` + `grep -rn "TODO\|FIXME\|XXX"` |
| A5 | Mọi sửa lỗi S0/S1 có test tái hiện ở `engine/tests/` hoặc `tools/` chạy qua `tools/run_checks.py`; test đó **FAIL trên mã baseline** và **PASS trên mã sau sửa** | Evaluator chạy test trên `cf68e29` (đúng baseline) và trên HEAD |
| A6 | Báo cáo `reports/YYYY-MM-DD_S1.md` đủ: lỗi tìm được/sửa, số liệu đo, việc chưa làm; `rejected.md` cập nhật nếu có thay đổi bị bỏ | Đọc tệp |

### B. Khả năng hoạt động
| Mã | Tiêu chí | Kiểm chứng |
| :--- | :--- | :--- |
| B1 | perft 1–4 = 18 / 324 / 2 916 / 26 244 trên bản sau sửa | `echo x/perft N` qua stdin (dòng đầu "x" vì BOM) |
| B2 | `audit_rules.py` **0 lệch**: ≥ 3 hạt giống mới (chưa dùng 91, 92) × ≥ 1 000 thế ngẫu nhiên, + 4 thế mate, + `--hvh` toàn bộ 238 ván | `py -3.12 -I tools/audit_rules.py build/kijin.exe --random 1000 --seed <s> --hvh` và với `--cpp build-ref/clp_core_check.exe` |
| B3 | `selfcheck 2000` và `mate1check` PASS (không in lỗi, mã thoát 0) | `kijin.exe` lệnh dev |
| B4 | Zobrist: sau mỗi nước ngẫu nhiên (≥ 200 000 nước, nhiều hạt giống) key tăng dần = key tính lại; có test riêng | test của sprint (nằm trong `run_checks.py`) |
| B5 | Fuzz đầu vào: ≥ 10 000 chuỗi LPPN hỏng/biên và ≥ 2 000 dòng lệnh giao thức ngẫu nhiên → 0 crash, 0 treo (> 5 s), tiến trình thoát sạch | test của sprint |
| B6 | Giao thức: các ca `go movetime 150`, `go movetime 1000`, `go camtime 6000 xanhtime 6000 camperiod 400 xanhperiod 400`, `go infinite` + `stop`, `go depth 6`, `go nodes 100000`; mỗi ca trả **một** `bestmove` hợp lệ, đúng thời gian (movetime ≤ giới hạn + 30 ms, byoyomi nước đầu ≤ 0,5 s trong thế đầu), Threads = 1 và 4 | script giao thức của sprint, đo bằng đồng hồ ngoài |
| B7 | ≥ 200 ván Kijin vs Kijin_v1-5 (4 luồng, Hash 256, 150 ms) và ≥ 40 ván ở 1 s, ≥ 20 ván ở 6 s + 0,4 s: **0 crash, 0 nước bất hợp lệ, 0 hết giờ của bên Kijin sau sửa** | `tools/match.py --a <mới> --b release/Kijin_v1-5.exe …` |
| B8 | Chạy `bench 5` 3 lần liên tiếp và `Threads=4` 20 lần `search 200` cùng một thế: 0 crash/0 nước lạ; nước trả về luôn trong tập hợp lệ | script của sprint |
| B9 | (Nếu sửa mã engine) chạy với sanitizer (clang `-fsanitize=address,undefined`) trên perft 4, `selfcheck 500`, 3 thế `search 1000` ở 1 luồng: 0 báo lỗi | build riêng `build-asan`; log |
| B10 | **Đối thủ ngoài (Homei v4-7):** ≥ 60 ván bản sau sửa vs `Homei_v4-7.exe`, 4 luồng, Hash 256, 150 ms, `ladder.txt`, 1 ván một lúc: **Kijin 0 crash, 0 nước bất hợp lệ, 0 hết giờ**. Ngoài ra ≥ 20 ván ở 1 s và ≥ 20 ván ở 6 s + 0,4 s với cùng điều kiện, cùng ba chỉ tiêu 0 sự cố | `tools/match.py --a <mới> --b opponents/Homei_v4-7.exe …` |

### C. Hiệu năng và sức mạnh (không hồi quy)
| Mã | Tiêu chí | Kiểm chứng |
| :--- | :--- | :--- |
| C1 | Nếu sửa **không** đổi hành vi search: `bench 5` nút **bằng đúng** baseline 1 373 505 | `bench 5` (nút tất định ở 1 luồng) |
| C2 | Nếu `bench 5` đổi (do sửa lỗi hành vi): mỗi chênh lệch phải gắn với một `F-nn` đã được ghi trước và gate vs `Kijin_v1-5` (4 luồng, Hash 256, 150 ms, `ladder.txt`, ≥ 200 ván) cho **LOS > 0,05** (không hồi quy); nếu 0,05 < LOS < 0,95 vẫn chấp nhận (sửa lỗi) nhưng phải ghi trong báo cáo | `tools/match.py` |
| C3 | NPS trung bình 3 lần `bench 5` ≥ 97 % baseline (≥ 0,745 M trên cùng máy, đo ngay trước và sau, cùng điều kiện, không có tiến trình nặng khác) | `bench 5` ×3 trước/sau |
| C4 | Kijin vs Homei v4-1 ở 4 luồng, 150 ms, ≥ 40 ván: điểm không thấp hơn 0,50 − 0,15 so với baseline (33–19 ≈ 0,63; ngưỡng ≥ 0,48) — chỉ để phát hiện hồi quy lớn, không phải thước đo sức mạnh | `match.py` |
| C5 | **Không hồi quy vs Homei v4-7:** đo **baseline** `release/Kijin_v1-5.exe` vs `Homei_v4-7.exe` (≥ 60 ván, 4 luồng, Hash 256, 150 ms, cùng `ladder.txt`, cùng `--seed`) **trước khi sửa code**; sau sửa đo lại cùng điều kiện. Điểm bản mới ≥ điểm baseline − 0,10 (khoảng sai số của 60 ván rộng, nên ngưỡng chỉ bắt hồi quy lớn) | `match.py`, hai `summary.json` |

### D. Chất lượng mã
| Mã | Tiêu chí | Kiểm chứng |
| :--- | :--- | :--- |
| D1 | Build clang-cl `-Wall -Wextra` và MSVC `/W4`: **không cảnh báo mới** so với baseline; số cảnh báo cũ không tăng | `tools\build.bat clang` / `msvc`; log |
| D2 | Mỗi commit sửa lỗi nhỏ, một việc, thông điệp nêu `F-nn`; không commit thay đổi không liên quan | `git log --stat <baseline>..HEAD` |
| D3 | Comment code tiếng Anh, tài liệu tiếng Việt; không đổi tên/giao diện công khai ngoài cần thiết | Đọc `git diff` |
| D4 | `git diff` chỉ chạm tệp trong §2 (không chạm `Homei`, `Ryuugin`, `Engineimproving.*`) | `git diff --name-only <baseline>..HEAD` |
| D5 | `tools/run_checks.py` chạy < 15 phút ở 1 luồng, in bảng PASS/FAIL, mã thoát ≠ 0 nếu có FAIL | chạy và đo giờ |

## 7. Quy trình
1. Generator đọc mã, ghi phát hiện vào `code_review_<ngày>.md` (chưa sửa), chuyển cho Evaluator kiểm bảng bao phủ (A1–A3).
2. Generator sửa từng lỗi + test (A5), commit nhỏ (D2).
3. Evaluator nghiệm thu: build sạch từ commit HEAD, chạy mọi lệnh ở §6, ghi `S1_result.md` (ĐẠT/TRƯỢT + lệnh + số liệu + đường dẫn bằng chứng).
4. TRƯỢT → Generator chỉ sửa đúng mục TRƯỢT, **không đổi tiêu chí**, nghiệm thu lại. Tối đa 3 vòng; hết 3 vòng vẫn trượt → dừng và báo người dùng.

## 8. Chống hạ chuẩn
- Tiêu chí ở `S1_agreed.md` không được xóa, nới ngưỡng, hoặc đổi cách đo sau khi bắt đầu code; muốn đổi phải ghi lý do vào phần "Lịch sử thay đổi" của `S1_agreed.md` và **được người dùng duyệt**.
- Báo cáo của Generator không thay thế `S1_result.md`; Evaluator không dựa vào lời Generator.
- "Không chạy được", "chưa đo", "mẫu quá nhỏ" = TRƯỢT.
- Chọn mẫu ở A3 do Evaluator quyết định sau khi bảng bao phủ đã nộp (Generator không biết trước mục nào bị kiểm).

## 9. Tài nguyên và ràng buộc
- Việc nặng (B7, B10, C2, C4, C5, audit lớn) chỉ trong khung `tools/window.py` (T2–T6, 00:01–18:00), ≤ 10 luồng, 1 ván một lúc cho trận so với Homei; trận Kijin vs Kijin 4 luồng ⇒ 8 luồng/ván nên chạy 1 ván một lúc.
- Ước lượng: đọc + ghi phát hiện ≈ 3–5 giờ; sửa + test ≈ 2–6 giờ (tùy số lỗi); nghiệm thu máy ≈ 3–4 giờ. Chỉ là ước lượng.
- Chỉ ghi trong `CLP_engine\Kijin`. Không push GitHub.

## 10. Quyết định của người dùng về 5 câu hỏi (2026-11-30) — đã gộp vào contract
1. **A3 giữ ≥ 8 mục** kiểm mẫu: "đã đủ".
2. **C3 giữ NPS ≥ 97 %** (trung bình 3 lần): "không [quá chặt], vậy là ổn".
3. **Thêm đối thủ ngoài Homei v4-7:** B10 (0 sự cố, 3 mức thời gian) và C5 (không hồi quy so với baseline cùng điều kiện).
4. **Tương tranh: B8 + B9 đủ**; không yêu cầu ThreadSanitizer.
5. **Lỗi thiết kế → "Nợ kỹ thuật"** có chấp thuận của người dùng (§5); không đưa S0 vào nợ.

### Chuẩn bị cho B10/C5 (làm ở đầu sprint, trước khi sửa code)
- `Homei_v4-7.exe` **chưa có** trong `opponents/` (đang có v1…v4-6_nnue và v4-9). Có trong `CLP_engine\All engine release\Homei_v4-7.exe` (nguồn của `opponents/` theo `CLAUDE.md`). Sao chép nguyên file vào `opponents/` — chỉ sao chép exe, không mở thư mục Homei khác.
- Mạng NNUE của v4-7: **chưa biết**. Trước khi đo, Evaluator thăm dò bằng `tools/probe_engine.py` / `setoption` để xem tùy chọn `UseNNUE`/`NNUEFile` và hành vi khi không truyền mạng. Nếu cần mạng thì dùng `opponents/homei_v46_gen1.nn` (**giả định, chưa xác nhận**) và ghi rõ vào `S1_result.md`; nếu chạy được không cần mạng (như v4-9) thì dùng mặc định. Điều kiện này phải **giống nhau** ở baseline và sau sửa (C5).

## 11. Lịch sử thay đổi
- 2026-11-30 (bản 1): đề xuất đầu tiên của Generator.
- 2026-11-30 (bản 2): gộp quyết định người dùng: thêm B10, C5, chuẩn bị Homei v4-7; sửa §5 (nợ kỹ thuật); §10 thành bản ghi quyết định. Số tiêu chí: A 6, B 10, C 5, D 5 = **26**.
