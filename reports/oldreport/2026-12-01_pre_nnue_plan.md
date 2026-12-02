# Kijin — Rà soát mã toàn bộ và kế hoạch cải tiến trước NNUE (2026-12-01)

Tác giả: Claude (đọc toàn bộ mã `engine/`, đối chiếu với `reports/research_audit_2026-12-01.md` của Antigravity, `reports/code_review_2026-11-30.md`, `reports/sprint/S1_result.md`, `reports/rejected.md`, `reports/2026-11-28_research_summary.md`).

**Giới hạn của báo cáo này:** chỉ đọc mã và log có sẵn. Tôi **không build, không chạy, không đo** gì trong phiên này. Mọi con số về NPS/Elo lấy từ log cũ; mọi "dự kiến tăng" là giả thuyết cần SPRT. Phần Python (`tools/*.py`) chỉ dựa vào kết luận của S1, không đọc lại.

---

## 0. Kết luận ngắn

1. **Báo cáo Antigravity đúng về hai lỗi chính** (tràn số có dấu ở `search.cpp:439`; treo giao thức khi `position`/`setoption`/`newgame` đến trong lúc `go infinite`). Hai sửa này **đang nằm trong cây làm việc, chưa commit** (`git diff` chỉ có 6 dòng ở `protocol.cpp` và `search.cpp`).
2. **Báo cáo Antigravity có 4 điểm sai hoặc không kiểm chứng được** (mục 2.2): ghi "Fixed" cho cảnh báo C4701 nhưng không có thay đổi nào; dùng lại mã `F-01…F-06` đã mang nghĩa khác trong S1; "test commit đã có" cho F-01/F-02 trong khi test đó kiểm lỗi khác; thiếu test cho hai lỗi vừa sửa.
3. **Tôi tìm thêm 17 điểm** (mục 3) mà Antigravity không nêu. Đáng chú ý nhất:
   - `qsearch` gọi `gen_pseudo(ps)` với mặc định `GEN_ALL`, sinh toàn bộ nước thả rồi bỏ đi (`search.cpp:270`). Sửa thành `GEN_BOARD` giữ nguyên số nút, nhiều khả năng tăng NPS rõ.
   - Quản lý thời gian có thể bắt đầu một vòng lặp mới sau khi đã dùng ~50 % `soft`, rồi chạy tới `hard` (~1,9 s ở 6 s + 0,4 s). Đây là nguyên nhân thật của B6, không phải ngẫu nhiên.
   - `go` mà bên đi không có đồng hồ (chỉ gửi giờ của bên kia) → tìm kiếm không giới hạn thời gian.
   - `go` khi đang tìm kiếm cũng treo (cùng họ với F-15).
4. **Kế hoạch** gồm 7 giai đoạn (mục 4), từ dọn nền → thời gian → tốc độ → sức mạnh search → HCE/SEE → hạ tầng dữ liệu → chuẩn bị NNUE. Mỗi bước có test viết trước, cổng chấp nhận và phụ thuộc.
5. **Khoảng cách còn lại** (log `2026-11-30_lo2_G0.md`): Kijin_v1-5 ≈ 2550, Homei v4-9 ≈ 3090–3150, v4-9 thắng 16–4. Cần ≈ +800 Elo. Không thể chỉ nhờ dọn lỗi; các giai đoạn 1–3 là đòn bẩy trước NNUE, NNUE vẫn là bước quyết định.

---

## 1. Phạm vi đã đọc

| Tệp | Dòng | Ghi chú |
| :--- | ---: | :--- |
| `engine/src/search.cpp` / `search.h` | 738 / 137 | đọc 100 % |
| `engine/src/protocol.cpp` | 227 | đọc 100 % |
| `engine/src/core.cpp` / `core.h` | 1071 / 135 | đọc 100 % |
| `engine/src/eval.cpp` | 136 | đọc 100 % |
| `engine/src/main.cpp` | 409 | đọc 100 % (gồm `gensfen`, `features`) |
| `engine/src/json.cpp`, `bitboard.h`, `engine/CMakeLists.txt` | 222 / 53 / 35 | đọc 100 % |
| `reports/*` liệt kê ở đầu | — | đọc phần liên quan |

---

## 2. Đối chiếu báo cáo Antigravity

### 2.1 Từng phát hiện

| # | Antigravity ghi | Tôi kiểm chứng | Kết luận |
| :-: | :--- | :--- | :--- |
| 1 | `search.cpp` L430-439, S0, tràn số có dấu `sc[i] + (1<<30)`; "Fixed" | Đúng. Là **F-14** của Evaluator S1. Dòng 439 hiện là `uint32_t(sc[i]) + (1u << 30)`. Với `sc ∈ [-2^30, 2^30]` phép ánh xạ đơn điệu, thứ tự nước không đổi. **Chưa commit**, chưa có test | **Xác nhận; chưa xong** (thiếu test + commit) |
| 2 | `protocol.cpp` L78-175, S0, treo giao thức; "Fixed" | Đúng. Là **F-15**. `newgame`/`setoption`/`position`/`stop` nay đặt `stop = true` trước `wait_search()` (dòng 78-82). **Nhưng lệnh `go` (dòng 175) vẫn gọi `wait_search()` không đặt `stop`**, cùng họ lỗi. **Chưa commit**, chưa có test | **Xác nhận; sửa chưa đủ** |
| 3 | `protocol.cpp` L138-147, S1, `game_counts.clear()` trước khi kiểm | Đúng (`protocol.cpp:138`). Thêm: nếu lỗi giữa chừng, `have_state_` vẫn `true` với `root` cũ nhưng lịch sử rỗng → engine tìm trên thế cũ không có lặp. `cnt->i` không kiểm kiểu | **Xác nhận, còn mở** |
| 4 | `search.cpp` L633-636, S1, B6 vượt giờ (~1886 ms) | Đúng về số liệu (`S1_result.md`: 467/1343/1886 ms ở T1). Dòng đúng là `search.cpp:631-640`. Antigravity viết "vi phạm G4" — sai mã: là tiêu chí **B6**; G4 là quy tắc "mỗi F-nn có test". Người dùng đã quyết "Giữ 500, sửa sau" | **Xác nhận; sửa ở Giai đoạn 1** |
| 5 | `main.cpp`, S2, `fopen` bị deprecated | Đúng: `main.cpp:295, 296, 329` (clang `-Wdeprecated-declarations`, MSVC C4996) | **Xác nhận, còn mở** (đồng thời là D1 của S1) |
| 6 | `search.cpp` L422-436, S2, biến `s` chưa khởi tạo C4701; "**Fixed** (reordered logic)" | **Sai.** `git diff` không có thay đổi nào ở đó. `warnings_msvc_HEAD.txt` (HEAD 195d990) vẫn có `search.cpp:436:C4701`. Mọi nhánh đều gán `s` (cảnh báo là dương tính giả) nhưng cảnh báo còn nguyên | **Không đúng sự thật; còn mở** |
| 7-9 | Triệu chứng / log của #1, #2 | Là bằng chứng của cùng hai lỗi, không phải phát hiện độc lập; bảng của Antigravity đếm 10 hàng nhưng chỉ có 6 lỗi khác nhau | Gộp vào #1, #2 |
| 10 | Cảnh báo trình biên dịch | Trùng #5, #6 | Gộp |
| — | "`gensfen` thiếu Thiên Nhật Hòa" | Đúng (`main.cpp:369`). Là **D-01**; người dùng **chưa chấp thuận** nợ này | Xác nhận |
| — | "Lỗi UTF-8, lan truyền lỗi ở `match.py`, `run_checks.py`" | Tôi không đọc lại Python; S1 đã có F-08…F-13 cho `match.py`. Không có dòng cụ thể để đối chiếu | **Không kiểm chứng được** |
| — | "503 UNAVAILABLE API" | Không liên quan mã Kijin | Bỏ qua |

### 2.2 Bốn vấn đề của chính báo cáo Antigravity

1. **Cột "Test Commit / Fix Commit" không có thật.** `f01_test`, `f01_fix`, `f02_test`, `f02_fix` không phải commit nào trong `git log`. Phần "đã có trong `run_checks.py`" cũng nhầm: `t_f01` kiểm **race `go`/`stop`** và `t_f02` kiểm **`isready` khi đang tìm kiếm** (hai lỗi S1 khác). **Không có test nào cho tràn số hay cho treo khi `position` đến giữa `go infinite`.** Script tái hiện `obs_position_during_search.py` nằm trong `reports/sprint/S1_evidence/`, chưa được đưa vào `run_checks.py`.
2. **Trùng mã lỗi.** Bảng hành động của Antigravity dùng `F-01…F-06` cho các việc mới, trong khi `code_review_2026-11-30.md` đã dùng `F-01…F-13` (F-01 = race stop, F-02 = isready, F-03 = `lppn` không đối số…). Hai bộ mã khác nghĩa sẽ gây nhầm trong git log. Báo cáo này dùng tiền tố mới `K-` (phát hiện) và `P` (bước kế hoạch).
3. **"Mọi test PASS trên clang và ASan"** (`code_review_2026-12-01.md`) không thể kiểm chứng: không có log đi kèm, và `S1_result.md` ghi 13/14 PASS ở HEAD (B6 trượt). Tôi không chạy lại.
4. **Danh sách kiểm chứng (mục 4 của Antigravity) thiếu**: perft, `audit_rules.py` đủ 3 hạt giống, `bench 5` = 1 373 505, quét cảnh báo theo khóa. Những mục này phải có trước khi coi sửa là xong (bước P0.1 bên dưới).

---

## 3. Phát hiện bổ sung từ việc đọc mã

Mức: **S0** crash/treo/hết giờ/nước sai; **S1** hành vi sai không crash; **S2** chất lượng / hiệu năng. "Ảnh hưởng sức mạnh" là giả thuyết.

| Mã | Vị trí | Mức | Mô tả | Hậu quả / tái hiện |
| :--- | :--- | :-: | :--- | :--- |
| K-01 | `search.cpp:270` | S2 (hiệu năng) | `qsearch` gọi `pos_.gen_pseudo(ps)` mặc định `GEN_ALL` → sinh mọi nước thả (hàng trăm đến ~1800 khi tay đầy) rồi chỉ giữ nước bắt quân. Khi còn tiền trận thì `gen_pseudo` chỉ ra nước thả → không có nước bắt nào (đúng). Ghi chú ở dòng 260 nói mate1ply ở qsearch tốn 30 % NPS — nhưng chi phí sinh nước thả bị bỏ qua | Đổi thành `gen_pseudo(ps, GEN_BOARD)`: tập nước bắt không đổi ⇒ `bench 5` phải **giữ đúng 1 373 505 nút**, chỉ NPS tăng |
| K-02 | `protocol.cpp:175` (`go`) | S0 | `go` gọi `wait_search()` mà không đặt `stop`. Nếu đang có `go infinite`, luồng đọc lệnh treo, `stop`/`quit` không bao giờ được đọc (cùng họ F-15) | GUI gửi `go` hai lần liên tiếp |
| K-03 | `protocol.cpp:138-151` | S1 | Xem #3 ở mục 2.1: xóa lịch sử trước khi kiểm; lỗi để lại trạng thái lẫn | `position` có `entries` hỏng sau một `position` đúng |
| K-04 | `protocol.cpp:161-174`, `search.cpp:631` | S0 | Nếu `go` chỉ có `camtime`/`xanhtime` của bên **kia** (hoặc không có đồng hồ nào và không `infinite`), `lim.time[us] = -1` → `time_limited_ = false` → tìm kiếm tới `depth 100`, không dừng | `go id 1 camtime 5000` khi tới lượt Xanh |
| K-05 | `search.cpp:631-640` | S0 (tiêu chí B6) | Quản lý thời gian: sau mỗi vòng chỉ dừng khi `ms*2 > soft` (dòng 720). Vòng mới bắt đầu ngay khi `ms ≤ soft/2`; vòng đó chạy tới `hard_ms_` = `min(t/4 + inc + b − ov, …)` = 1885 ms ở 6 s + 0,4 s (còn `soft` = 585 ms). Không có ước lượng thời gian vòng kế tiếp, không điều chỉnh theo độ bất ổn | Đây là cơ chế sinh ra 704-1886 ms của B6 |
| K-06 | `search.cpp:709-712` | S1 | Khi `stop` giữa vòng, `best = main.root_best` dù vòng đó có thể chưa hoàn tất nước đầu. `root_best` bị ghi khi `s > alpha` ở ply 0 kể cả trong cửa sổ aspiration chưa được xác nhận | Nước chơi thất thường khi hết giờ giữa vòng |
| K-07 | `search.cpp:727-733` | S2 | Ghi đè nước bằng luồng phụ so `w.completed_score > best_score` — `best_score` là của vòng đã xong của luồng chính, còn `best` có thể đến từ vòng dang dở. Không có bỏ phiếu | Lazy SMP chưa khai thác đủ (1 luồng → 4 luồng thay đổi +226 Elo ở v4-1) |
| K-08 | `search.cpp:107-113` | S2 | Chỉ luồng 0 kiểm giờ, mỗi 1024 nút. Khi mỗi nút đắt (tay đầy, K-01), 1024 nút có thể là hàng chục ms | Rủi ro vượt giờ ở 150 ms; log hiện cho thấy ≤ 143 ms nên chưa vi phạm |
| K-09 | `search.cpp:88-99` | S2 | TT: một ô/khóa, không tuổi (không có `generation`), thay thế chỉ theo độ sâu (`old.depth > depth + 2`). Mục sâu của nước trước tồn tại đến `newgame`. Không prefetch. Không lưu `static_eval`, không bit PV | Giảm hiệu quả TT ở ván dài/1 s; xem bước P3.1 |
| K-10 | `search.cpp:128-134`, `eval.cpp:128` | S2 | `evaluate()` tính lại toàn bộ (81 ô, `targets()` mỗi ô) ở mọi nút, không bộ nhớ đệm, không lưu theo khóa. `evaluate` không bị kẹp: các điều kiện `abs(beta) < VALUE_MATE_BOUND` giả định điểm tĩnh nhỏ hơn 29 000 | Chi phí; rủi ro lý thuyết khi đống quân rất cao |
| K-11 | `eval.cpp:11` vs `EVW` | S2 | `PV_VALUE` (520/480/400/380/950/850/100) dùng cho SEE, `stack_value`, sắp xếp, cắt tỉa; còn eval dùng `EVW` đã tune (401/314/230/184/524/410/111 …). Hai thang khác nhau | SEE/delta-pruning dùng thang không khớp eval |
| K-12 | `core.h:51-55` | S0 (tiềm ẩn) | `MoveList::add` không kiểm biên (4096). Ước lượng S1 "≲ 2 500" là suy luận, không phải đo | Cần chốt bằng đếm tối đa quan sát được + `assert`/kẹp |
| K-13 | `search.cpp:389, 408` | S2 | Mỗi khung `search` giữ `keyed[4096]` (32 KB) + `sc[4096]` (16 KB) + `ml` (16 KB) + `gen_legal` bên trong thêm `pseudo` 16 KB → ~70 KB/ply; 128 ply ≈ 9 MB. An toàn nhờ `/STACK:64 MB` chỉ có trong nhánh MSVC của CMake | Kém ưu thế bộ nhớ đệm; chuyển nền tảng khác sẽ tràn |
| K-14 | `protocol.cpp:49-51, 56` | S2 | Quảng bá `OwnBook` nhưng Kijin chưa có sách; `id name Kijin dev` không mang số phiên bản | Log trận khó truy vết |
| K-15 | `protocol.cpp:106-122`, `search.cpp:60-66` | S1 | `std::atoi` nhận chuỗi rác thành 0 (`MoveOverhead abc` → 0 hợp lệ); `set_hash_mb` dùng `new TTEntry[n]` không bắt `bad_alloc` (Hash 2048) → `terminate` | Lệnh `setoption` xấu làm chết engine giữa ván |
| K-16 | `main.cpp:344-373` (`gensfen`) | S1 (dữ liệu) | Nước ngẫu nhiên đều (thả quân chiếm đa số) không có bộ lọc cân bằng; ván 400 ply hòa nhãn 0 dù thế đã thắng; không có điều đình khi chênh điểm lớn; giữ cả thế mà nước tốt nhất là bắt quân (nhãn nhiễu); Điều 5 bị bỏ qua (D-01); mỗi tiến trình 1 luồng | Chất lượng nhãn gen2/NNUE |
| K-17 | `search.cpp:352-363` | S2 | Null-move: `R = 2 + depth/4`, không kiểm chứng ở độ sâu cao, không theo `static_eval − beta`; phát hiện đe dọa mate chỉ khi `static_eval ≥ beta` | Tham số chưa tune (chưa chạy SPSA) |

Các mục S1 đã biết (F-05, F-12, D-02, D-03) giữ nguyên trạng thái như trong `S1_result.md`; tôi không lặp lại.

---

## 4. Kế hoạch trước NNUE

Quy ước chung (theo `CLAUDE.md` mục 7 và hợp đồng S1):
- **Test viết trước, thấy FAIL ở commit cha, rồi mới sửa.** Mỗi thay đổi một commit; thông điệp nêu mã bước.
- Thay đổi **không đổi hành vi tìm kiếm** ("bit-exact"): cổng = `bench 5` = **1 373 505** nút, `bench 6` = **5 850 788**, perft startpos 18/324/2 916/26 244, `selfcheck`/`mate1check`, so NPS xen kẽ (phương pháp C3 của S1, tỷ lệ ≥ 0,97).
- Thay đổi **đổi hành vi** (số nút khác): cổng = SPRT 4 luồng, Hash 256, so với bản trước, đo cả 150 ms và 1 s (bài học B13). Nếu H0: ghi `reports/rejected.md`.
- Mọi thay đổi chạm movegen / make-unmake / hash / luật / giao thức: `tools/audit_rules.py --cpp build-ref/clp_core_check.exe` + 3 hạt giống trước khi phát hành.
- Việc nặng (SPRT, self-play, đo trận) chỉ chạy khi người dùng duyệt từng lô và trong khung giờ.

### Giai đoạn 0 — Chốt nền (dọn S1; việc nhẹ, vài giờ)

| Bước | Việc | Tệp | Test trước | Cổng |
| :--- | :--- | :--- | :--- | :--- |
| P0.0 | **Người dùng quyết:** chấp thuận hoặc từ chối D-01, D-02, D-03; xếp mức F-05/F-12; có coi sprint S1 là đóng hay mở vòng 2 | — | — | Văn bản trong chat được trích vào báo cáo S1 |
| P0.1 | Commit sửa **F-14** (tràn số) và **F-15** (treo) kèm test mới. Test F-14: chạy bản ASan `search 500` và khẳng định mã thoát 0 (hoặc, không cần ASan: kiểm tra thứ tự nước ổn định bằng cách so `bench` hai biên dịch). Test F-15: đưa `obs_position_during_search.py` vào `run_checks.py` (3 lệnh × `go infinite`, mong `bestmove` ≤ 5 s sau lệnh, `quit` thoát ≤ 2 s) | `tools/run_checks.py`, `search.cpp`, `protocol.cpp` | FAIL ở commit `195d990`, PASS ở HEAD | `run_checks.py` đủ test; `bench 5` = 1 373 505; ASan sạch UBSan |
| P0.2 | **K-02/K-04:** `go` đặt `stop = true` + `wait_search()` (hoặc trả `error BUSY` — kiểm `ref/CLP_ep1.md` trước); `go` không có đồng hồ của bên đi và không `infinite` ⇒ dùng mặc định an toàn (đề xuất `movetime 1000`) và in `error`/cảnh báo | `protocol.cpp` | 2 test mới: `go` kép; `go camtime X` đến lượt Xanh ⇒ có `bestmove` ≤ ~1,2 s | `run_checks.py` |
| P0.3 | **K-03:** `position` dựng bản tạm `game_counts`, kiểm kiểu (`cnt->type == Int`, `entries` là mảng), `swap` chỉ khi mọi thứ hợp lệ; lỗi ⇒ giữ trạng thái cũ | `protocol.cpp` | `state64` hợp lệ rồi `state64` có `entries` hỏng ⇒ thế và lịch sử cũ còn nguyên (kiểm bằng nước đi phụ thuộc lặp) | `run_checks.py` |
| P0.4 | **K-15:** parse số nghiêm (`strtol` + kiểm hết chuỗi); bắt `bad_alloc` trong `set_hash_mb` và trả `error` | `protocol.cpp`, `search.cpp` | `setoption name Hash value abc`, `Hash 2048` trên máy hạn chế | `run_checks.py` |
| P0.5 | **D1:** thay `fopen` bằng `std::ifstream`/`std::ofstream` (`features`, `gensfen`); `int s = 0;` ở `search.cpp:422` (xóa C4701) | `main.cpp`, `search.cpp` | Số cảnh báo clang/MSVC: 3 → 0, 4 → 0 | `bench 5` không đổi; số cảnh báo không khóa mới |
| P0.6 | **K-12:** `assert`/kẹp `MoveList::add`; thêm bộ đếm cỡ danh sách tối đa vào `selfcheck` và in ở cuối; chạy 5 000 ván ngẫu nhiên + toàn bộ HvH để ghi cỡ lớn nhất | `core.h`, `main.cpp` | Kiểm bằng thế dựng cực đoan (tay đầy + nhiều chồng) | Cỡ tối đa quan sát được < 4096 có biên an toàn, ghi vào báo cáo |
| P0.7 | **K-14:** `id name Kijin v<x-y>` lấy từ hằng số build; đổi `OwnBook` mặc định 0 và ghi chú đến khi có sách (hoặc ẩn) | `protocol.cpp` | Test giao thức đọc `id name` | `run_checks.py` |
| P0.8 | **K-10 (an toàn):** kẹp `evaluate()` vào ±(`VALUE_MATE_BOUND − 1`). Hành vi không đổi ở thế bình thường | `eval.cpp` | `bench 5` không đổi | bench |

### Giai đoạn 1 — Quản lý thời gian (đóng B6; ảnh hưởng trực tiếp điều kiện byoyomi)

Mục tiêu đo được: ca 6 s + 0,4 s thế đầu ≤ 500 ms (hiện 467-1886 ms), không tăng số ván Kijin hết giờ ở 150 ms/1 s.

| Bước | Việc | Ghi chú |
| :--- | :--- | :--- |
| P1.1 | Ước lượng thời gian vòng kế tiếp (`last_iter_ms × hệ số`, hệ số tự học theo tỉ lệ vòng trước), không bắt đầu vòng nếu `elapsed + dự báo > soft` (thay cho `ms*2 > soft`) | `search.cpp:720`; bước 16 của lộ trình |
| P1.2 | Tách giới hạn cứng khỏi `t/4`: `hard = min(soft × ~2, …)`; tách quy tắc cho byoyomi thuần (`t = 0`) và đồng hồ chính + byoyomi | `search.cpp:631-640` |
| P1.3 | Điều chỉnh theo bất ổn: thêm giờ khi nước tốt nhất đổi hoặc điểm tụt giữa các vòng; rút giờ khi nước tốt nhất ổn định ≥ N vòng và điểm không đổi | bước 16 |
| P1.4 | Chính sách vòng dang dở (K-06): chỉ tin `root_best` dang dở nếu nước đầu của vòng đã được tìm xong hoặc fail-high đã được xác nhận; ngược lại quay về nước của vòng trước | `search.cpp:709` |
| P1.5 | `check_time` theo ngưỡng nút thích ứng (ví dụ mỗi 256 nút khi `hard < 300 ms`), cho phép luồng phụ kiểm khi luồng 0 chặn (K-08) | `search.cpp:107` |
| P1.6 | `MoveOverhead` riêng cho byoyomi; kiểm lại 386 ms/400 ms | ghi chú hàng đợi §2 của `Kijin.md` |

Cổng: `B6_measure.py` (204 phép kiểm), sau đó SPRT ở 6 s + 0,4 s và 1 s. Giờ kiểm thật phải do người dùng duyệt.

### Giai đoạn 2 — Tốc độ (nhiều bước bit-exact; ưu tiên cao vì rẻ)

Đo trước: profile `bench 5` bằng công cụ lấy mẫu (VerySleepy/WPA) để xếp hạng; không tối ưu theo cảm tính.

| Bước | Việc | Cổng |
| :--- | :--- | :--- |
| P2.1 | **K-01:** `qsearch` dùng `GEN_BOARD` | `bench 5` đúng 1 373 505; NPS xen kẽ tăng |
| P2.2 | Gọi `may_give_check(m)` một lần mỗi nước (hiện gọi ở dòng 434 khi sắp xếp và dòng 454) và dùng cờ lưu | bit-exact |
| P2.3 | SEE chỉ khi cần: ở nút, chỉ tính dấu cho sắp xếp và ngưỡng khi cắt tỉa (`see_ge(m, thr)` kiểu Stockfish) thay vì tính đầy đủ cho mọi nước bắt; bỏ `see_m` tìm tuyến tính | bit-exact nếu cùng ngưỡng |
| P2.4 | Giảm khung (K-13): gộp `sc`/`keyed` thành một mảng 8 byte; giảm `MoveList` xuống số tối đa đã đo ở P0.6 cộng biên; `gen_legal` không cấp `pseudo` thứ hai | bit-exact; kiểm `bench` + cỡ stack |
| P2.5 | TT: `prefetch` bucket khi `make` (khóa mới đã biết) | bit-exact |
| P2.6 | Bộ nhớ đệm eval nhỏ theo khóa (mỗi luồng) để tránh tính lại ở nút lặp/TT | bit-exact nếu bộ nhớ đệm chỉ lưu giá trị đúng |
| P2.7 | PGO + LTO cho bản phát hành (`kijin-build`); thêm vào CMake có điều kiện | NPS xen kẽ; kết quả bench đúng |
| P2.8 | `attacked()` (20 tra cứu `bp` + 8 tia): thử gộp theo `rev_att` kết hợp để giảm vòng; chỉ làm nếu profile cho thấy đáng kể | bit-exact |

### Giai đoạn 3 — Sức mạnh search (đổi hành vi; mỗi bước một SPRT)

Đây là phần lớn công sức để thu hẹp +800 Elo trước NNUE. Thứ tự theo giá trị kỳ vọng và phụ thuộc:

| Bước | Việc | Nguồn / lý do |
| :--- | :--- | :--- |
| P3.1 | **TT:** cụm 3 ô, thay thế theo `depth − 8·tuổi`, bit PV, lưu `static_eval` (tận dụng cache eval), mate lưu `depth+6` (đã có) | K-09; bước 13 |
| P3.2 | Cờ `improving` (cần stack `static_eval[ply]`) + IIR | bước 18; nền cho P3.3/P3.5 |
| P3.3 | **LMR 1/1024** riêng, **không** kèm LMP (B11 gộp nhiều thay đổi nên không biết phần nào làm hỏng); sau đó LMP theo `improving` | `rejected.md` B11: thử từng phần |
| P3.4 | Qsearch: dùng TT, ngưỡng SEE, `moveCount` kiểu YaneuraOu; nếu D-02 được chấp thuận: nhận PAT ở qsearch | bước 14; D-02 |
| P3.5 | Lặp trong search chuẩn: bloom/bảng khóa nhanh; thế trùng bàn nhưng tay ⊇ ⇒ ±`VALUE_SUPERIOR` | bước 15; thay vòng lặp `occurrences` hiện tuyến tính theo ply |
| P3.6 | **Lazy SMP:** chia sẻ history/continuation giữa luồng, bỏ phiếu best-thread `score − min + 14`, xử lý K-07; đo hiệu suất mở rộng (nút/giây, độ sâu hoàn tất) 1 → 2 → 4 luồng | log G0: 1→4 luồng +226 Elo ⇒ đòn bẩy lớn |
| P3.7 | Correction history + singular extension thử lại **ở 1 s và 6 s+0,4 s** (B13 chỉ thử 150 ms nơi độ sâu thường < 6) | `rejected.md` B13 |
| P3.8 | Null-move: `R` theo `static_eval − beta`, kiểm chứng ở độ sâu cao; mate threat ngoài điều kiện `static_eval ≥ beta` | K-17 |
| P3.9 | mate3 kiểu Gikou ở nút non-root và cuối qsearch; ProbCut; aspiration mới | bước 17-18 |
| P3.10 | **SPSA** toàn bộ hằng số search/eval nhẹ (30-60 k ván/lô) — làm sau cùng khi cấu trúc đã ổn | bước 20 |

Cổng mỗi bước: SPRT 4 luồng, Hash 256, 150 ms **và** 1 s; ghi thất bại vào `rejected.md` kèm điều kiện thử lại.

### Giai đoạn 4 — HCE và SEE (làm song song với Giai đoạn 3, ít xung đột)

| Bước | Việc |
| :--- | :--- |
| P4.1 | **K-11:** `PV_VALUE` suy ra từ trọng số đã tune (`EVW` đỉnh + tương quan chồng), dùng chung cho SEE, delta-pruning, sắp xếp. SPRT |
| P4.2 | Mở rộng HCE theo bước 19 (kiểm soát ô theo khoảng cách tới Vương, quân được bảo vệ/bị tấn công, 8 ô quanh Vương theo hai phía) và pha ván; tune lại bằng elmo loss trên dữ liệu mới của Giai đoạn 5 |
| P4.3 | Lấy mẫu đối xứng gương trái-phải khi tune (×2 dữ liệu), kiểm tra tính đối xứng của eval bằng test (`eval(x) == eval(mirror(x))`) |

### Giai đoạn 5 — Hạ tầng dữ liệu (điều kiện tiên quyết cho gen2 và NNUE)

| Bước | Việc |
| :--- | :--- |
| P5.1 | **`gensfen` v2 (K-16):** bộ lọc khai cuộc (loại thế mở đầu có \|điểm\| > ngưỡng sau các nước ngẫu nhiên), nước ngẫu nhiên có trọng số (ưu tiên nước bàn hơn thả), kết thúc sớm khi \|điểm\| lớn kéo dài, hòa thật cho Điều 5 (**cần D-01 được chấp thuận**), bỏ thế mà nước tốt nhất là bắt quân hoặc đang bị chiếu, đa luồng trong một tiến trình |
| P5.2 | Định dạng nhị phân 64 byte (có nước tốt nhất) như `research/nnue_training.md`; trình đọc/ghi C++ và Python; loại trùng theo khóa Zobrist |
| P5.3 | Công cụ `pack`/`unpack` và kiểm khứ hồi LPPN ↔ nhị phân trên ≥ 100 000 thế |
| P5.4 | Chạy gen2 **sau** Giai đoạn 1-3 (nhãn từ search mạnh hơn) và trước NNUE; kiểm hạn mức 40 GB, `tools/window.py` |

### Giai đoạn 6 — Chuẩn bị NNUE (chưa train; vẫn là code Kijin)

| Bước | Việc | Cách chứng minh |
| :--- | :--- | :--- |
| P6.1 | Giao diện bộ lượng giá: `Eval` có `refresh(pos)`, `push(delta)`, `pop()`, `value(stm)`; HCE hiện tại là bản cài đặt đầu tiên, `evaluate(const Position&)` giữ làm vỏ | `bench` không đổi |
| P6.2 | `Position::make` trả **danh sách thay đổi** (`DirtyList`: ô/quân bị gỡ/thêm, thay đổi tay, dự bị) thay vì để bộ lượng giá tự so sánh. Phải bao phủ single, team (≤ 38 quân di chuyển), rotate, drop, bắt cả chồng đối phương, hạ quân xuống chồng mình | Test: sau chuỗi nước ngẫu nhiên, trạng thái tăng dần = tính lại từ đầu (giống `selfcheck` cho khóa) |
| P6.3 | **Dùng HCE làm vật thí nghiệm:** làm `eval_features` tăng dần theo `DirtyList`. Nếu đúng 101 đặc trưng khớp tính lại từ đầu trên hàng triệu nút, cơ chế sẵn sàng cho NNUE | Test tương đương + NPS |
| P6.4 | Một thư viện trích đặc trưng NNUE dùng chung giữa C++ và Python (hoặc Python gọi `kijin features`), kiểm tương đương trên ≥ 10 000 thế (như `nnue_design.md`) | Test parity |
| P6.5 | Bộ nạp mạng thread-safe, kiểm tổng kiểm, `EvalFile` option; engine chạy được khi không có mạng (dùng HCE) | `run_checks.py` |
| P6.6 | Cấu hình CMake: cờ AVX2/FMA tập trung, tùy chọn `KIJIN_NNUE`; `engine/tests/` có ít nhất bài kiểm `bench` signature + `selfcheck` chạy bằng CTest | CI cục bộ |

---

## 5. Thứ tự đề xuất và phụ thuộc

```
P0 (dọn nền, test trước) ──► P1 (thời gian) ─┐
          │                                   ├─► P3 (search) ──► P5.4 (gen2) ──► NNUE
          └──► P2 (tốc độ, bit-exact) ───────┘        ▲
                                P4 (HCE/SEE) ─────────┘
P5.1-5.3 (hạ tầng dữ liệu) ─► P6 (chuẩn bị NNUE) ─────────────────────────► NNUE
```

- P0 và P2.1 có thể làm ngay: ít rủi ro, cổng rõ.
- P1 trước P3: thời gian chuẩn cần cho mọi SPRT ở 6 s + 0,4 s.
- P2 trước P3: NPS cao hơn làm mọi SPRT chạy nhanh hơn.
- P5.4 (gen2) đợi P3 vì nhãn phụ thuộc chất lượng search; P6 có thể song song với P3 vì không đổi hành vi.

## 6. Việc cần người dùng quyết

1. **D-01 / D-02 / D-03:** chấp nhận hay yêu cầu sửa trong lô này (D-01 chặn P5.1; D-02 chặn P3.4 phần PAT).
2. **Hành vi `go` khi bận** (K-02): trả lỗi `BUSY` hay dừng rồi tìm tiếp — cần khớp `ref/CLP_ep1.md` và GUI.
3. **Mặc định khi `go` không có đồng hồ cho bên đi** (K-04): `movetime 1000` có chấp nhận được không.
4. **Giữ quy trình sprint (hợp đồng, Evaluator) cho lô tiếp theo hay chuyển về vòng `kijin-gate` thường.**
5. **Lô SPRT/self-play nào chạy trước:** mỗi lô cần duyệt theo `run approval per batch`.

## 7. Rủi ro

- Giai đoạn 3 có xác suất thất bại cao từng bước (B11/B13 đã thất bại). Giữ kỷ luật 1 thay đổi = 1 SPRT, đo ở nhiều mức giờ.
- Tối ưu tốc độ (P2) có thể làm sai luật nếu chạm `gen_*`/`make`; cổng perft + audit là bắt buộc.
- `Kijin_v1-5` thua v4-9 −241 Elo (20 ván, CI rất rộng: −639…−89). Cần đo lại bằng ≥ 100 ván sau mỗi giai đoạn để biết khoảng cách thật.
- Báo cáo này chưa chạy gì; vài giả thuyết (K-01, K-05) cần được xác nhận bằng profile và `B6_measure.py` trước khi dựa vào.
