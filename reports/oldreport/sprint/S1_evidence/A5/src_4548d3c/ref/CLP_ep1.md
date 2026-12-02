# ĐẶC TẢ GIAO THỨC `CLP-EP v1` (`clp-ep 1`)

- **Nguồn chuẩn thực thi:**
  - GUI / Validator: `E:\all-code\Code1\ColongphuongGUI\engine\protocol.py`
  - Engine C++20: `E:\all-code\Code1\CLP_engine\Homei\HomeiEngine\src\clp_ep.cpp`
- **Cập nhật:** `2026-11-26`

---

## 1. Bắt Tay & Khởi Tạo (`Handshake`)

1. GUI gửi `clp` (qua `stdin`).
2. Engine trả lời định danh, danh sách tùy chọn và kết thúc bằng `clpok`:
   - `id name <Tên Engine>`
   - Các dòng `option name <Tên> type <spin|string> default <giá trị> ...`
   - `clpok`
3. GUI gửi `isready` $\rightarrow$ Engine khởi tạo bảng băm / sách / mạng NNUE và trả lời `readyok`.
4. Kết thúc phiên: `quit`.

### Các `setoption` chuẩn đang hỗ trợ trên `Homei`
| Option | Kiểu | Mặc định | Miền giá trị | Ý nghĩa |
| :--- | :---: | :---: | :---: | :--- |
| `Depth` | `spin` | `32` | `1..32` | Độ sâu tìm kiếm tối đa |
| `Nodes` | `spin` | `50000000` | `1..50000000` | Giới hạn số nút (bỏ trần ở `go infinite`) |
| `MultiPV` | `spin` | `1` | `1..5` | Số nhánh biến chính trả về song song |
| `Threads` | `spin` | `1` | `1..32` | Số luồng Lazy SMP |
| `Hash` | `spin` | `64` | `1..2048` | Dung lượng Transposition Table (MB) |
| `OwnBook` | `spin` | `1` | `0..1` | Bật/tắt sách khai cuộc nội bộ |
| `BookDepth` | `spin` | `18` | `0..32` | Số ply tối đa tra sách |
| `BookRandom` | `spin` | `1` | `0..1` | Chọn nước trong sách có trọng số ngẫu nhiên |
| `BookFile` | `string` | `""` | Đường dẫn | Nạp sách ngoài (`.clpbook` / `.json`) |
| `UseNNUE` | `spin` | `1` | `0..1` | Bật/tắt lượng giá NNUE |
| `NNUEFile` | `string` | `""` | Đường dẫn | Nạp file trọng số `.nn` |

---

## 2. Định Dạng Dữ Liệu Thế Cờ & Nước Đi (`clp.state/1`, `clp.move/1`)

- **`position state64 <base64url>`:** GUI mã hóa JSON **`clp.state/1`** bằng `base64url`:
  - Trường bắt buộc: `schema` (`"clp.state/1"`), `position` (bàn cờ 9×9, chồng quân, `reserve`, `prisoners`, `side`), `ply` (`0..1000000`), `repetition` (`complete: true`, `entries` `1..4096` kèm `count` `1..3`), `result` (`ongoing` hoặc `terminal` với `reason ∈ {checkmate, pat, repetition3, resign, max_plies}`), `notation`.
  - Lưu ý: `thien nhat hoa` / `maximum plies` ánh xạ sang `reason='max_plies', winner=None, loser=None`; `repetition3` (Điều 4 Thiên Nhật Thủ) xử `winner=side.name` (người vừa tạo lặp 3 thua).
- **`clp.move/1`:** Gồm `kind` (`single`, `team`, `drop`, `rotate`), `src`, `dst`, `ptype`, `facing`, `rotate_after`, và `notation` (`Move.canonical_notation`).

---

## 3. Lệnh Tìm Kiếm & Phản Hồi (`go`, `info64`, `bestmove`, `stop`)

- **Bắt đầu tìm kiếm:** `go id <req_id> <infinite | movetime <ms> | ...>` (`req_id > 0`).
- **Phản hồi tiến trình:** `info64 <base64url>` giải mã thành **`clp.info/1`**:
  - Trường bắt buộc: `schema` (`"clp.info/1"`), `id` (`== req_id`), `depth` (`0..1024`), `nodes`, `time_ms`, `multipv` (`1..requested`), `score` (`kind ∈ {cp, mate, value_milli}`, `value`, `perspective='root'`), `bound` (`exact|lower|upper`), `pv` (danh sách `clp.move/1`, tối đa `256` nước).
  - GUI có thể kiểm chứng nhanh `pv` qua `clp_fast_core.dll` (`validate_pv_lppn`) hoặc fallback Python.
- **Dừng & Trả nước tốt nhất:**
  - GUI gửi `stop id <req_id>` $\rightarrow$ Engine dừng nhanh (`~1 ms` trên `Homei_v4-4`+) và trả `bestmove id <req_id> ...`.
- **Lệnh kiểm tra nội bộ trên `Homei`:** `bench [depth] [movetime_ms]`, `nnuetest`.
