# Kế hoạch tuần 1 theo bước — mốc 1 (vượt Homei v3-2)

Cập nhật 2026-11-30. Không chia theo ngày. Mỗi bước ghi: người thực hiện (agent), mô hình, mức nỗ lực, thời gian dự kiến, và việc nào cần bạn duyệt trước khi chạy.

Quy ước: việc **nhẹ** (đọc, viết code, build, perft, audit ngẫu nhiên ≤ 1 000 thế) làm ngay. Việc **nặng** (gate SPRT, bậc thang, sinh dữ liệu, audit toàn bộ HvH) chỉ chạy khi bạn duyệt từng lô, và trong khung 00:01–18:00 thứ 2–6, tối đa 10 luồng.

## Bảng tổng quan

| Bước | Việc | Agent | Mô hình | Nỗ lực | Thời gian (code / máy) | Cần duyệt |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| B1 | mate1ply + lọc root bằng qsearch | kijin-engine-dev | Opus | high | 3 h / 0 | không |
| B2 | Cảnh báo chiếu hết qua null-move; không prune khi best là bị mate | kijin-engine-dev | Sonnet | medium | 1 h / 0 | không |
| B3 | Audit luật sau B1–B2 | kijin-rules-auditor | Sonnet | medium | 0.5 h / 0.1 h (1 000 thế ngẫu nhiên) | không |
| B4 | Gate B1–B2 vs Kijin_v1-2 | kijin-match-referee | Haiku | low | 0.2 h / 1.5 h | **có** |
| B5 | SEE đúng cho chồng; continuation history (có hướng) | kijin-engine-dev | Opus | high | 4 h / 0 | không |
| B6 | Audit luật sau B5 | kijin-rules-auditor | Sonnet | medium | 0.5 h / 0.1 h | không |
| B7 | Gate B5 vs bản B4 | kijin-match-referee | Haiku | low | 0.2 h / 1.5 h | **có** |
| B8 | Texel: fit hệ số sigmoid K trên gen0; tune HCE nhỏ bằng elmo loss | kijin-nnue-trainer | Sonnet | high | 2 h / 1 h (CPU) | **có** |
| B9 | Gate B8 | kijin-match-referee | Haiku | low | 0.2 h / 1.5 h | **có** |
| B10 | Bậc thang từ v3-2, 200 ván @150 ms | kijin-match-referee | Haiku | low | 0.2 h / 1 h | **có** |
| B11 | Pruning nông đầy đủ + LMR 1/1024 có chặn moveCount | kijin-engine-dev | Opus | high | 3 h / 0 | không |
| B12 | Gate B11 | kijin-match-referee | Haiku | low | 0.2 h / 1.5 h | **có** |
| B13 | Correction history; singular extension + multi-cut | kijin-engine-dev | Opus | high | 4 h / 0 | không |
| B14 | Audit + gate B13 | kijin-rules-auditor, kijin-match-referee | Sonnet, Haiku | medium, low | 0.5 h / 1.5 h | **có** (gate) |
| B15 | Bậc thang lại v3-2 (và v3-3 nếu đã qua) | kijin-match-referee | Haiku | low | 0.2 h / 1–2 h | **có** |
| B16 | Báo cáo tuần 1 | kijin-report | Sonnet | medium | 0.5 h / 0 | không |

**Tổng:** nỗ lực viết code ≈ 18 giờ (B1, B2, B5, B11, B13 và audit); máy ≈ 10–12 giờ, tất cả trong khung T2–T6. Thời gian là ước lượng, chưa đo.

**Điều kiện chuyển bước:** một thay đổi được giữ khi SPRT đạt H1 (LOS ≥ 95 %). Thay đổi không đạt bị bỏ và ghi vào `reports/rejected.md`. Bước B15 là cổng quyết định: qua v3-2 thì mốc 1 xong; chưa qua thì mở bước lượng giá tiếp, không mở NNUE.

---

## Prompt cho từng bước

### B1 — mate1ply và lọc root
Agent: `kijin-engine-dev` · Mô hình: Opus · Nỗ lực: high
> Trong `E:\all-code\Code1\CLP_engine\Kijin\engine\src`, thêm mate1ply: tìm nước (thả quân, đi quân, xoay tại chỗ) làm bên đối phương hết nước đi và đang bị chiếu. Gọi ở đầu search khi TT miss, và ở đầu qsearch trước stand-pat. Quân bước và nhảy dùng bảng tấn công ngược `step_att`; quân trượt (X, L, P) dùng tia từ Vương. Thử cả Binh (CLP không cấm), thả lên chồng của mình được. Lọc root: chấm mỗi nước gốc bằng `-qsearch`, loại nước để đối phương chiếu hết nếu còn nước khác, và dùng điểm này sắp thứ tự gốc. Tham chiếu `reports/research/gikou_bonanza.md` mục 1 và 3. Không chỉnh sửa gì ngoài `E:\all-code\Code1\CLP_engine\Kijin`. Sau đó build clang-cl (`tools\build.bat clang`), chạy `perft 4` (phải là 26 244), `selfcheck 1500 12 200`, `bench 7`. Báo cáo: file đã đổi, NPS, kết quả bench, điều chưa kiểm chứng.

### B2 — cảnh báo chiếu hết qua null-move; không prune khi best là bị mate
Agent: `kijin-engine-dev` · Mô hình: Sonnet · Nỗ lực: medium
> Trong `engine/src/search.cpp`: (1) khi null-move cho điểm ≤ mated_in(ply+2) thì tắt LMR, LMP và futility cho các nước con ở nút đó; (2) khi best vẫn là điểm bị mate thì không áp dụng các cắt tỉa theo số nước. Tham chiếu `reports/research/gikou_bonanza.md` mục 1.6 và 1.8. Build, `bench 7`, và báo cáo số nút thay đổi so với trước.

### B3 — audit luật sau B1–B2
Agent: `kijin-rules-auditor` · Mô hình: Sonnet · Nỗ lực: medium
> Chạy `py -3.12 -I tools/audit_rules.py build-clang/kijin.exe --random 1000 --seed 91 --cpp build-ref/clp_core_check.exe`. Phải PASS. Không chạy bộ HvH đầy đủ trong bước này (cần duyệt riêng). Báo cáo số thế, số nước, số thế con, số lệch.

### B4 — gate B1–B2
Agent: `kijin-match-referee` · Mô hình: Haiku · Nỗ lực: low
> Chỉ chạy sau khi bạn duyệt. Lệnh: `py -3.12 -I tools/match.py --a release/Kijin_v1-3rc.exe --b release/Kijin_v1-2.exe --tc 150 --games 400 --concurrency 5 --openings data/openings/ladder.txt --stop-los 0.03 --minutes 90 --light --name gate_B1B2`. Cập nhật `Kijin.md`. Báo cáo W/L/D, Elo, LOS, số ván Homei hết giờ.

### B5 — SEE chồng và continuation history
Agent: `kijin-engine-dev` · Mô hình: Opus · Nỗ lực: high
> Trong `engine/src/search.cpp` và `eval.cpp`: (1) SEE tính giá trị cả chồng khi ăn, nhân 2 khi trao đổi (quân vào tay mình), LVA theo đơn vị di chuyển, x-ray của Xa chỉ theo hướng hiện tại; (2) continuation history cho ply −1, −2, −4, −6, index gồm loại quân, hướng và ô đến; (3) capture history. Bỏ killer nếu continuation history chạy tốt. Tham chiếu `reports/research/yaneuraou_search.md` mục 6–9 và `reports/research/apery_elmo.md`. Build và `bench 7`.

### B6 — audit sau B5
Agent: `kijin-rules-auditor` · Mô hình: Sonnet · Nỗ lực: medium
> Như B3, `--random 1000 --seed 92`. Thêm `selfcheck 2000 5 200`.

### B7 — gate B5
Agent: `kijin-match-referee` · Mô hình: Haiku · Nỗ lực: low
> Chỉ chạy sau khi bạn duyệt. Gate bản B5 vs bản B4 đã giữ, cùng cấu hình như B4, `--minutes 90`.

### B8 — Texel K và tune HCE nhỏ
Agent: `kijin-nnue-trainer` · Mô hình: Sonnet · Nỗ lực: high
> Chỉ chạy sau khi bạn duyệt. Dùng `data/selfplay/gen0` (669 988 dòng `lppn|score|result`). (1) Fit hệ số sigmoid K sao cho sigmoid(score/K) khớp kết quả, tối thiểu sai số bình phương, bằng numpy trên CPU. (2) Tune các hằng số HCE (vật chất, hệ số tay, an toàn Vương) bằng elmo loss `(1−λ)(σ(e)−t)+λ(σ(e)−σ(teacher))`, λ = 1/3, trên 1 000 000 thế đầu, không dùng GPU. Tham chiếu `reports/research/yaneuraou_eval_learn.md` mục 1–4 và `reports/research/apery_elmo.md`. Ghi hằng số mới vào `engine/src/eval.cpp`, không đổi hàm lượng giá.

### B9 — gate B8
Agent: `kijin-match-referee` · Mô hình: Haiku · Nỗ lực: low
> Như B4, `--name gate_B8`.

### B10 — bậc thang từ v3-2
Agent: `kijin-match-referee` · Mô hình: Haiku · Nỗ lực: low
> Chỉ chạy sau khi bạn duyệt. `py -3.12 -I tools/ladder.py --kijin release/<bản tốt nhất>.exe --start v3-2 --minutes 60 --light`. Báo cáo từng bậc: W/L/D, LOS, số ván Homei hết giờ, và có qua không.

### B11 — pruning nông và LMR
Agent: `kijin-engine-dev` · Mô hình: Opus · Nỗ lực: high
> Trong `search.cpp`: LMP `(3+d²)/(2−improving)`; history pruning; futility theo lmrDepth + history; SEE pruning cho quiet (`−23·lmrDepth²`) và capture. LMR đơn vị 1/1024 ply, công thức log-log, chặn `min(moveCount, 48)`, doDeeper/doShallower, cutoffCnt. Tham chiếu `reports/research/yaneuraou_search.md` mục 10–13 và `reports/research/stockfish_search.md` mục 5–7. Không bắt chước `r -= moveCount*65`. Build, bench.

### B12 — gate B11
Agent: `kijin-match-referee` · Mô hình: Haiku · Nỗ lực: low
> Như B4, `--name gate_B11`.

### B13 — correction history và singular extension
Agent: `kijin-engine-dev` · Mô hình: Opus · Nỗ lực: high
> Trong `search.cpp`/`eval.cpp`: (1) correction history theo khóa bàn, khóa tay (CLP), và continuation 2/4/6; dùng |cv| trong RFP/LMR/singular. (2) singular extension với double/triple và negative extension (−3), multi-cut; `depth++` khi singular; loại trừ excludedMove khi ghi TT. Tham chiếu `reports/research/yaneuraou_search.md` mục 5, 8, 9 và `reports/research/stockfish_search.md` mục 3–4. Build, bench.

### B14 — audit và gate B13
Agent: `kijin-rules-auditor` (Sonnet, medium) rồi `kijin-match-referee` (Haiku, low)
> Audit như B3 với `--seed 93`. Gate như B4 với `--name gate_B13`. Chỉ gate sau khi bạn duyệt.

### B15 — bậc thang lại v3-2 (và v3-3 nếu qua)
Agent: `kijin-match-referee` · Mô hình: Haiku · Nỗ lực: low
> Như B10, với bản tốt nhất hiện có. Nếu qua v3-2 thì tiếp tục v3-3 trong cùng lô.

### B16 — báo cáo tuần 1
Agent: `kijin-report` · Mô hình: Sonnet · Nỗ lực: medium
> Viết `reports/2026-12-06_tuan1.md` theo `kijin-report`: mục tiêu, từng bước B1–B15 với kết quả, bảng bậc thang, số liệu máy đã dùng, việc chuyển sang tuần 2. Cập nhật `Kijin.md` và commit cục bộ.
