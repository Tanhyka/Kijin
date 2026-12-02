# Rà soát mã Kijin — Sprint S1 (Generator, 2026-11-30)

- Baseline: commit `cf68e29`. Theo `reports/sprint/S1_agreed.md`. Đọc 100 % các tệp ở §2 của contract. Bảng nộp ở commit `7769e4a` (trước mọi sửa); cột commit điền sau khi sửa. Test của F-01…F-10 nằm trong `tools/run_checks.py` (commit test `7769e4a`, chỉnh thông báo `02447a9`); trên commit test cả 9 test đều FAIL đúng triệu chứng (log ở `reports/sprint/`).
- Ký hiệu mức: S0 (crash, nước sai, sai luật, hết giờ, deadlock), S1 (hành vi sai không crash), S2 (chất lượng).

## 1. Bảng phát hiện

| Mã | Tệp:dòng | Mức | Mô tả | Cách tái hiện | Commit test | Commit sửa | bench 5 sau sửa |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| F-01 | `engine/src/protocol.cpp:180`, `engine/src/search.cpp:621` | **S0** | Race `go`/`stop`: `think()` đặt `stop = false` **bên trong luồng tìm kiếm**. Nếu `stop` đến trước khi luồng chạy tới dòng đó, lệnh dừng bị xóa; với `go infinite` engine tìm mãi, `stop` chờ `join` mãi ⇒ treo (deadlock giao thức) | `clp 1`, `position …`, `go infinite`, `stop` ngay (trễ 0 ms), lặp 50 lần: có lần không có `bestmove` | 7769e4a | 54dfaaf | 1 373 505 |
| F-02 | `engine/src/protocol.cpp:75` | S1 | `isready` trong lúc đang tìm kiếm chờ `join`; với `go infinite` không bao giờ trả `readyok` (giao thức yêu cầu trả lời ngay) | `go infinite` rồi `isready`: không có `readyok` trong 5 s | 7769e4a | 9e75813 | 1 373 505 |
| F-03 | `engine/src/main.cpp:202`, `engine/src/main.cpp:212` | **S0** | Lệnh dev `lppn` / `child` không có đối số: `line.substr(find+5)` / `substr(6)` vượt độ dài ⇒ `std::out_of_range` ⇒ crash | stdin `lppn` (đúng 4 ký tự) ⇒ tiến trình chết, mã thoát ≠ 0 | 7769e4a | 4548d3c | 1 373 505 |
| F-04 | `engine/src/main.cpp:151` | **S0** | `randpos/selfcheck/mate1check n seed maxply` với `maxply ≤ 0`: `rnd() % 0` ⇒ chia cho 0 ⇒ crash | stdin `selfcheck 5 1 0` | 7769e4a | 8b55e64 | 1 373 505 |
| F-05 | `engine/src/main.cpp:158`, `:395` | S2 (đề xuất; xem Q1) | `selfcheck`/`mate1check`/`randpos` in `FAIL …` nhưng chương trình vẫn thoát mã 0 ⇒ script tự động coi là PASS | không tạo được FAIL trên mã đúng; kiểm bằng đọc mã `random_walk` → `return` + `main` `return 0` | — | 0220a41 | 1 373 505 |
| F-06 | `engine/src/core.cpp:187-277` | S1 | `set_lppn` không nguyên tử: gọi `clear()` rồi mới kiểm, lỗi giữa chừng để lại thế dở (bàn trống / bitboard lệch); lệnh dev `lppn` hỏng làm các lệnh sau chạy trên thế rác | `lppn lppn1 9/9/9/9/9/9/9/9/9 z -/- -/-` (lượt sai) rồi `print`: thế cũ đã bị xóa | 7769e4a | a08cdea | 1 373 505 |
| F-07 | `engine/src/core.cpp:700-747` | S1 | `set_json` (giao thức) không kiểm như `set_lppn`: chồng lẫn màu, Vương nằm trong chồng (cao > 1), hai Vương cùng màu; thế không hợp lệ được nhận, `ksq` trỏ vào chồng | `position state64` với một chồng `[VUONG CAM, BINH CAM]` ⇒ `positionok` thay vì `error` | 7769e4a | 0d3a878 | 1 373 505 |
| F-08 | `tools/match.py:117-120`, `:279`, `:206` | **S0** (công cụ) | Lỗi khởi động engine trả dict thiếu `a_is_cam`, `max_ms` ⇒ vòng in kết quả `g['max_ms']` và `summarize` ném `KeyError` ⇒ **trọng tài crash**; đồng thời ván bị tính **hòa** | `--b` trỏ tới exe không tồn tại, `--games 2 --light` ⇒ traceback `KeyError` | 7769e4a | a7c87b7 | — (công cụ) |
| F-09 | `tools/match.py:72-82` | S1 | `until()` chỉ kiểm hạn giờ **sau khi** đọc được một dòng; engine treo im lặng làm trọng tài đứng mãi (không ghi được thua do treo) | engine giả: đọc stdin và không in gì sau `go` ⇒ `until` không trả về | 7769e4a | 9266632 | — (công cụ) |
| F-10 | `tools/match.py:208-210` | S1 | Bộ đếm `timeouts/illegal/crashes` gộp **cả hai bên**; `returned no move` không vào bộ đếm nào; không có số `startup failure` | đọc `summarize()`; test với kết quả giả | 7769e4a | 89bee4f | — (công cụ) |
| F-11 | `tools/match.py:17` | S2 | Docstring hứa `--resume` nhưng không có tham số này | `--help` | — | eae3935 | — (công cụ) |
| F-12 | `tools/match.py:86` | S2 | `go()` bỏ qua dòng `error` sau `position`: engine tìm trên thế **cũ** và nước bị tính là nước sai của engine | engine nhận state hỏng | — | a731813 | — (công cụ) |
| F-13 | `tools/audit_rules.py:126-128`, `:200` | S2 | Thế bị trọng tài cpp bỏ qua (`legal` trả `None`) không được đếm/in; chỉ thấy gián tiếp qua `cpp_checked` | thế kết thúc trong mẫu | — | 46f4cdc | — (công cụ) |

Ghi chú F-05: với mã đúng, `selfcheck` không bao giờ in `FAIL`, nên không viết được test A5 "FAIL trên baseline" mà không cấy lỗi vào mã. Generator đề xuất xếp lại thành **S2** (thông báo `FAIL` vẫn in ra, chỉ mã thoát sai) — cần Evaluator kiểm mức (§5 contract), xem Q1.

## 2. Nợ kỹ thuật (cần người dùng chấp thuận trong chat trước khi coi là hợp lệ)

| Mã | Tệp:dòng | Mức | Mô tả | Hậu quả | Đề xuất | Ước lượng |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| D-01 | `engine/src/main.cpp:353` (gensfen) | S1 (thiết kế) | Self-play bỏ qua Điều 5 (Thiên Nhật Hòa): khi mọi nước đều lặp lần 3, ván vẫn tiếp và bên đi bị xử thua theo Điều 4 | Nhãn kết quả sai ở một số rất nhỏ ván (hiếm) | Dùng cùng logic `non_rep` của search để xử hòa | 1 giờ + sinh lại dữ liệu (không cần ngay) |
| D-02 | `engine/src/search.cpp:263` (qsearch) | S2 (thiết kế) | qsearch đứng yên (stand pat) không nhận ra PAT (không còn nước hợp lệ khi không bị chiếu = thua) | Điểm sai ở lá hiếm gặp; search chính xử đúng | Giữ nguyên (engine cờ thường bỏ qua ở qsearch); đổi sẽ đổi bench ⇒ thuộc sprint sức mạnh | — |
| D-03 | `engine/src/search.cpp:356` | S2 (thiết kế) | Khóa sau null move được ghi vào `keys_` nên có thể tạo lặp "giả" qua null move | Không đáng kể; giống Stockfish/YaneuraOu | Giữ nguyên | — |

## 3. Câu hỏi cho Evaluator
- **Q1 (F-05):** đồng ý xếp S2 (sửa: biến `failed` trong `main`, mã thoát 1 nếu có `FAIL`; không có test A5 vì không tạo được FAIL trên mã đúng), hay giữ S1 và chỉ định cách test?

## 4. Bảng bao phủ

### 4a. Theo tệp (`git ls-files engine tools` tại `cf68e29`, trừ `.gitkeep`)
| Tệp | Đã đọc | Kết luận |
| :--- | :--- | :--- |
| `engine/CMakeLists.txt` | 100 % | không lỗi (cả hai trình biên dịch đi nhánh `/W4`; `/STACK:64 MB` áp cho mọi luồng std::thread vì CRT dùng kích thước mặc định của PE) |
| `engine/src/bitboard.h` | 100 % | không lỗi (`pop_lsb` có tiền điều kiện `any()`; mọi chỗ gọi đều kiểm) |
| `engine/src/core.h` | 100 % | không lỗi (MoveList 4096; số nước hợp lệ tối đa ước ≲ 2 500: 7 loại × 4 hướng × ≤ 79 ô + nước bàn) |
| `engine/src/core.cpp` | 100 % | F-06, F-07 |
| `engine/src/eval.cpp` | 100 % | không lỗi |
| `engine/src/json.h` | 100 % | không lỗi (`get` trên kiểu không phải object trả `nullptr` vì `obj` rỗng) |
| `engine/src/json.cpp` | 100 % | không lỗi (độ sâu ≤ 64; surrogate lỗi chỉ sinh UTF-8 lạ, không crash) |
| `engine/src/main.cpp` | 100 % | F-03, F-04, F-05; D-01 |
| `engine/src/protocol.cpp` | 100 % | F-01, F-02 |
| `engine/src/search.cpp` | 100 % | F-01; D-02, D-03 |
| `engine/src/search.h` | 100 % | không lỗi |
| `tools/audit_rules.py` | 100 % | F-13 |
| `tools/build.bat` | 100 % | không lỗi (build tăng dần là thiết kế; G1 yêu cầu xóa thư mục khi nghiệm thu) |
| `tools/build_ref.bat` | 100 % | không lỗi |
| `tools/gensfen.py` | 100 % | không lỗi (`kijin_bytes` quét toàn thư mục mỗi lần mở tiến trình: chậm nhưng đúng) |
| `tools/ladder.py` | 100 % | không lỗi (kế thừa F-08/F-10 qua `match.py`) |
| `tools/make_openings.py` | 100 % | không lỗi |
| `tools/match.py` | 100 % | F-08, F-09, F-10, F-11, F-12 |
| `tools/probe_engine.py` | 100 % | không lỗi (công cụ chẩn đoán; `until` không có hạn giờ — chấp nhận cho công cụ tay) |
| `tools/texel_material.py` | 100 % | không lỗi (công cụ cũ, không dùng trong quy trình hiện tại) |
| `tools/tune_hce.py` | 100 % | không lỗi |
| `tools/window.py` | 100 % | không lỗi |

### 4b. Theo ý con R1–R10
| Dòng | Ý con | Kết luận | Bằng chứng / cách kiểm |
| :--- | :--- | :--- | :--- |
| R1.1 | sinh nước single | đã kiểm — không lỗi | `gen_pseudo` core.cpp:415-449; audit 22 788 thế 0 lệch (2026-11-28) + seed 91/92 |
| R1.2 | team | đã kiểm — không lỗi | core.cpp:442-448, make/unmake :533-549/:596-611; audit |
| R1.3 | rotate | đã kiểm — không lỗi | core.cpp:450-453, :507-514; audit |
| R1.4 | drop | đã kiểm — không lỗi | core.cpp:387-412; staged check trong `verify_node` |
| R1.5 | tiền trận | đã kiểm — không lỗi | core.cpp:375-385; startpos perft 18/324 |
| R1.6 | Đội (quân chồng di chuyển cùng) | đã kiểm — không lỗi | = R1.2 |
| R1.7 | thả quân hàng cấm / quân cuối tay | đã kiểm — không lỗi | không có hàng cấm trong luật hiện hành (ngoài tiền trận ở `drop_row`); `pris_add(-1)` đúng; audit |
| R1.8 | chồng ≤ 38 | đã kiểm — không lỗi | `own_drop` h < MAXH; `single_ok` h[d] < MAXH (mate1ply); `set_lppn`/`set_json` kiểm |
| R1.9 | chiếu | đã kiểm — không lỗi | `attacked` core.cpp:341-358; audit in_check |
| R1.10 | `in_check` khi thiếu Vương | đã kiểm — không lỗi | `ksq < 0` ⇒ false (core.h:96) |
| R1.11 | make/unmake hoàn nguyên | đã kiểm — không lỗi | `verify_node` so LPPN + key sau unmake mọi nước |
| R2.1 | Zobrist tăng dần = tính lại | đã kiểm — không lỗi | `verify_node` so `compute_key()` sau mỗi nước |
| R2.2 | khóa đủ thành phần | đã kiểm — không lỗi | `compute_key` core.cpp:159-170: chồng (xoay theo tầng), prisoners (theo số), reserve, lượt |
| R3.1 | LPPN khứ hồi | đã kiểm — không lỗi | audit so LPPN thế con với GUI |
| R3.2 | LPPN hỏng không crash | **lỗi F-03, F-06** | |
| R4.1 | Điều 4 | đã kiểm — không lỗi | search.cpp:479-487, qsearch :239-243, root :667 |
| R4.2 | Điều 5 | đã kiểm — không lỗi (search); gensfen: D-01 | search.cpp:552-555, qsearch :257 |
| R4.3 | PAT | đã kiểm — không lỗi (search); qsearch: D-02 | search.cpp:551 |
| R4.4 | `occurrences`/`game_counts` nhất quán với trọng tài | đã kiểm — không lỗi | protocol.cpp:136-145 + search.cpp:191-199 |
| R4.5 | lịch sử dài qua `state64` | đã kiểm — không lỗi | vòng `entries` không giới hạn |
| R4.6 | nước duy nhất còn lại gây lặp | đã kiểm — không lỗi | `non_rep == 0` ⇒ hòa; root filter giữ khi không có nước an toàn |
| R5.1 | TT điều chỉnh mate theo ply | đã kiểm — không lỗi | search.cpp:32-41, :95, :331 |
| R5.2 | biên mảng gần `MAX_PLY` | đã kiểm — không lỗi | `ply >= MAX_PLY` trước mọi ghi `keys_[ply+1]`, `killers_[ply]`; mảng cỡ MAX_PLY+8 |
| R5.3 | qsearch giới hạn độ sâu | đã kiểm — không lỗi | `qd >= 10` / `qd >= 6` khi bị chiếu |
| R5.4 | `see`/`see_rec` hoàn nguyên | đã kiểm — không lỗi | make/unmake đối xứng, `n >= 12` |
| R5.5 | `mate1_score` khi lặp | đã kiểm — không lỗi | search.cpp:201-213 |
| R5.6 | root filter khi không còn nước | đã kiểm — không lỗi | `ml.n == 0` ⇒ MOVE_NONE; `any_safe` |
| R5.7 | thế không có nước hợp lệ | đã kiểm — không lỗi | `legal_total == 0` ⇒ thua |
| R5.8 | null move trong thế nguy hiểm | đã kiểm — không lỗi | cấm khi bị chiếu / tiền trận / điểm mate |
| R6.1 | race `root_best`/`completed_*`/`nodes` | đã kiểm — không lỗi | `nodes` atomic; `completed_*` đọc sau `join` |
| R6.2 | TT khóa xor | đã kiểm — không lỗi | search.cpp:76-99 |
| R6.3 | dừng luồng phụ | đã kiểm — không lỗi | `stop = true` rồi `join` (search.cpp:725-726) |
| R6.4 | `set_threads` giữa ván | đã kiểm — không lỗi | protocol chờ search xong trước khi đổi |
| R6.5 | rò luồng khi `stop`/`quit` | **lỗi F-01** | |
| R7.1 | `go movetime` | đã kiểm — không lỗi | search.cpp:628-631 |
| R7.2 | `camtime…xanhperiod` | đã kiểm — không lỗi | search.cpp:632-643 |
| R7.3 | `infinite` | **lỗi F-01** | |
| R7.4 | `depth` | đã kiểm — không lỗi | `lim.depth` |
| R7.5 | `nodes` | đã kiểm — không lỗi | `check_time` mỗi 1 024 nút (vượt tối đa ~1 024 × số luồng) |
| R7.6 | `move_overhead_ms` | đã kiểm — không lỗi | |
| R7.7 | không vượt giờ | đã kiểm — không lỗi | G0: 0 hết giờ ở 3 mức (2026-11-30) |
| R7.8 | `stop` trả nước hợp lệ | **lỗi F-01** | |
| R7.9 | `isready` | **lỗi F-02** | |
| R7.10 | bắt tay `clp 1` | đã kiểm — không lỗi | protocol.cpp:56-66 |
| R7.11 | lệnh lạ không crash | đã kiểm — không lỗi (giao thức); dev: F-03, F-04 | |
| R8.1 | `eval_features` ↔ `EVW` | đã kiểm — không lỗi | `EVAL_NW = 101`, `tune_hce.py` assert `len(w) == len(NAMES)` |
| R8.2 | đối xứng màu | đã kiểm — không lỗi | đặc trưng tính theo `sgn(c)` và hàng tương đối |
| R8.3 | `gensfen`/`features` 3 và 5 trường | đã kiểm — không lỗi | thử 2026-11-30 trên gen1 cũ + dữ liệu mới |
| R8.4 | `tune_hce.py` ↔ NAMES | đã kiểm — không lỗi | 101 tên |
| R9.1 | `match.py` tính giờ/dung sai | đã kiểm — không lỗi (phần đo); treo: F-09 | |
| R9.2 | `match.py` đếm sự cố | **lỗi F-08, F-10** | |
| R9.3 | `match.py` khai cuộc/LPGF/đồng thời | đã kiểm — không lỗi | |
| R9.4 | `match.py` Elo/LOS | đã kiểm — không lỗi | công thức chuẩn |
| R9.5 | `match.py` docstring `--resume` | **lỗi F-11** | |
| R9.6 | `ladder.py` | đã kiểm — không lỗi | |
| R9.7 | `window.py` | đã kiểm — không lỗi | |
| R9.8 | `audit_rules.py` | **lỗi F-13** | |
| R10.1 | build sạch cảnh báo | chờ số liệu D1 của Evaluator | |
| R10.2 | build tăng dần | đã kiểm — không lỗi (thiết kế) | |
| R10.3 | đường dẫn tuyệt đối trong engine | đã kiểm — không lỗi | `grep` không có `E:\` trong `engine/src` |

## 5. Tệp mới (sẽ tạo trong sprint)
`tools/run_checks.py`; `engine/tests/` (script Python test giao thức/dev).
