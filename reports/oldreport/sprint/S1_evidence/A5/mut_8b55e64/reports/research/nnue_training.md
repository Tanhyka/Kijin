# Nghiên cứu NNUE cho Kijin: huấn luyện (nnue-pytorch) và suy luận (Stockfish)

Ngày: 2026-11-28/29. Nguồn đọc (chỉ đọc): `external/nnue-pytorch` (bản rất mới, kiến trúc SFNNv20: `Full_Threats+PP_3Wide+K32H3^`, 192 layer stack) và `external/Stockfish/src/nnue`. Mọi tham chiếu `file:dòng` đều tính từ hai thư mục này. Các mục ghi "(kiến thức chung)" là hiểu biết ngoài mã nguồn, chưa kiểm tra lại trên web trong phiên này.

Bối cảnh Kijin lúc viết: lõi luật C++20 tự viết, eval HCE (`engine/src/eval.cpp`: `PV_VALUE = {0,520,480,400,380,950,850,100}` nên Binh = 100, thang cp), `VALUE_MATE = 30000` (`engine/src/search.h:15`). Dữ liệu gen0: **669 988 thế**, text `lppn|score|result`, 87 MB (≈130 B/thế), 912 file `data/selfplay/gen0/part_*.txt`. Điểm và kết quả tính theo bên đi (ví dụ `... c -/- -/- 12|134|-1`). **Không có nước đi tốt nhất trong bản ghi.**

Điều chỉnh về luật so với mô tả trong đề bài (theo `ref/rule.md`): quân xoay được là **T (Tướng, kiểu Kim), S (Sĩ, kiểu Ngân), K (Kị, nhảy), X (Xa, trượt một tia phía trước, kiểu Hương Xa xoay được), B (Binh)**. Quân không xoay là **V (Vương), L (Long = Xe), P (Phượng = Tượng)**; L và P chỉ đến từ dự bị tiền trận (mỗi bên 1 L + 1 P). Kho cố định 40 quân: 2V, 4T, 4S, 4K, 4X, 2L, 2P, 18B. Không có phong cấp. Bản nháp nói Binh trong tay tối đa 10, nhưng thực tế **có thể tới 18**.

---

## Phần A. Huấn luyện: nnue-pytorch

### A1. Hàm loss "SF loss": không gian WDL, pha trộn λ, lũy thừa 2.5
- **Ở đâu:** `model/nnue.py:50-84` (`calculate_sf_loss`); hằng số ở `model/config.py:95-120` (`LossParams`).
- **Cách làm:**
  - Đầu ra của mạng được nhân với `nnue2score = 600` (`nnue.py:435`, `quantize.py:71`).
  - `q = (net − in_offset)/in_scaling`, `qm = (−net − in_offset)/in_scaling`, `qf = 0.5·(1 + σ(q) − σ(qm))`. Đây là kỳ vọng điểm W + D/2 theo mô hình có hòa, dùng hai sigmoid lệch nhau.
  - Nhãn được tính giống hệt từ `score` với `out_offset/out_scaling`, cho ra `pf`.
  - `t = outcome`, trừ khi `outcome > 1` (mẫu lấy từ cây search, không có kết quả ván), khi đó `t = pf` (`nnue.py:70`).
  - `pt = λ·pf + (1−λ)·t`, `loss = |pt − qf|^pow_exp`, với `pow_exp = 2.5` mặc định.
  - Tùy chọn `qp_asymmetry` (phạt thêm khi mạng đánh giá cao hơn nhãn), trọng số `w1/w2` tăng trọng cho các thế không quyết định.
  - Mặc định: `in_offset = out_offset = 270`, `in_scaling = 340`, `out_scaling = 380`, `w1 = 0` (tắt).
- **Vì sao quan trọng:** loss trên WDL bão hòa ở thế thắng/thua rõ, nên không lãng phí năng lực mạng vào việc phân biệt +2000 với +3000. Mũ 2.5 nhấn mạnh sai số lớn hơn MSE thường.
- **CLP:** CLP gần như **không có hòa** (chỉ Điều 5 và luật hòa 600 ply của harness). Vì vậy đặt **`in_offset = out_offset = 0`**: khi đó `qf = σ(net/s)`, đúng là xác suất thắng. **`s` phải fit lại** trên dữ liệu Kijin (xem A12), không dùng 340/380 của SF vì thang điểm khác hẳn. Có thể giữ hai giá trị in/out khác nhau như SF (đầu ra mạng "mềm" hơn nhãn một chút).
- **Chi phí:** không đáng kể. **Ưu tiên: P0.**

### A2. Lập lịch λ (lambda scheduler, jitter, chu kỳ cosine)
- **Ở đâu:** `model/lambda_utils.py:22-104`, `model/config.py:41-91`.
- **Cách làm:** λ nội suy tuyến tính `start_lambda → end_lambda` theo bước (`ratio = step/max_steps`). Tùy chọn cộng thêm một "chu kỳ" cosine (`lambda_cycle_delta`, warmup 30%). Tùy chọn jitter λ theo batch (AR(1) với hệ số `jitter_decay`) và theo từng mẫu. Kết quả kẹp trong [0, 1]. Mặc định λ = 1.0 (chỉ học theo điểm search).
- **Vì sao:** pha đầu học theo điểm (ít nhiễu), pha sau trộn thêm kết quả ván để sửa thiên lệch của teacher.
- **CLP:** teacher gen0 là HCE yếu, nên kết quả ván có giá trị hơn với SF. Nên dùng `start 1.0 → end 0.75` cho gen1, rồi để cổng SPRT chọn giữa {0.6, 0.75, 0.9}. Jitter để P3.
- **Ưu tiên:** P1 (λ tuyến tính), P3 (jitter, chu kỳ).

### A3. Remap điểm mate (tablebase)
- **Ở đâu:** `nnue.py:33-47`. Mặc định base 4000, scale 4000, decay 0.85, `mate_score = 32000`, `max_mate_ply = 245`.
- **Cách làm:** điểm mate trong N ply được đổi thành `±(base + decay^N · scale)`: mate càng xa thì điểm càng thấp, nhưng vẫn rất cao.
- **CLP:** ngưỡng mate của Kijin là `VALUE_MATE = 30000` và `VALUE_MATE_BOUND = 29000`, nên ánh xạ `|score| ≥ 29000` thành `±(2500 + 0.85^N·2500)`. Đơn giản hơn nữa là loại bỏ thế có điểm mate khi ghi dữ liệu. **Ưu tiên: P0** (một dòng code, tránh nhãn cực trị làm hỏng loss).

### A4. Optimizer: Ranger-lite / Ranger21, AdamW, Schedule-free
- **Ở đâu:** `model/optimizers/config.py:9-44`, `rangerlite_wrapper.py:9-56`, `ranger_lite.py:229-260`.
- **Cách làm:** mặc định `rangerlite` = Adam (betas 0.9/0.999, eps 1e-7) + Positive-Negative Momentum + Lookahead (k = 5, α = 0.5) + stable weight decay. LR mặc định **8.75e-4**, weight decay mặc định 0 cho mọi nhóm.
- Có nhóm tham số riêng cho FT, virtual FT, bias, l1 factorized, các tầng dày (`nnue.py:136-260`). Hệ số `ft_bucket_lr_mult` và `threat_lr_mult` cho phép đặt LR khác nhau cho từng nhóm.
- **CLP:** bắt đầu với **Adam(W) thuần, LR 1e-3**, vì dễ viết, dễ debug. Ranger-lite chỉ thử sau, như một thay đổi riêng qua cổng. **Ưu tiên:** P1 (Adam), P3 (Ranger).

### A5. Lịch LR
- **Ở đâu:** `model/optimizers/lr_scheduler.py:7-52`.
- **Cách làm:** mặc định StepLR theo epoch với **γ = 0.992**. Tùy chọn OneCycle (warmup 20%, chia đầu 25, chia cuối 50).
- **CLP:** số epoch của Kijin ít hơn nhiều, nên chọn γ sao cho LR cuối ≈ 5% LR đầu: `γ = 0.05^(1/epochs)`, ví dụ 300 epoch thì γ ≈ 0.990. **P0.**

### A6. Kích thước batch / epoch, gradient clip, SWA
- **Ở đâu:** `config.py:49,61,100` (top-level): `max_epochs = 800`, `batch_size = 16384`, `epoch_size = 100 000 000`. `train.py:427`: `gradient_clip_val = 2.0`. `train.py:412-414` và `trainer/callbacks.py:105-209`: SWA tường minh (AveragedModel từ `swa_start_epoch`).
- **CLP:** batch **16384** (vừa VRAM 6 GB). epoch_size **10 triệu** mẫu (để log và lịch LR mịn hơn). Clip gradient 2.0. SWA ở 20% epoch cuối là tùy chọn P2.

### A7. Lượng tử hóa giả (fake quantization, STE)
- **Ở đâu:** `model/quantize.py:43-66` (kích hoạt làm tròn **xuống** để khớp bitshift ở inference, `+1e-5`; trọng số làm tròn **gần nhất**). Bật/tắt và warmup ở `model/config.py:125-130`. Trong FT là `composed_feature_transformer.py:171-177`, trong layer stack là `layer_stacks.py:99-135`.
- **Cách làm:** forward dùng giá trị đã lượng tử hóa, backward truyền gradient như hàm đồng nhất (straight-through estimator).
- **Vì sao:** loại bỏ sai lệch giữa mạng float lúc train và mạng int lúc chạy engine; parity Python–C++ gần như đạt tới từng bit.
- **CLP:** **P1.** Gen1 có thể train float rồi lượng tử hóa sau, nhưng nên bật fake quant khi chuẩn bị phát hành.

### A8. Kẹp trọng số (weight clipping) theo giới hạn lượng tử
- **Ở đâu:** `quantize.py:177-200`, `model.py:42-86`. Kẹp có tính tới trọng số ảo: giới hạn được dịch đi trừ phần virtual, `k32h3.py:79-94`. Lịch kẹp ở `trainer/callbacks.py:79-102`: tầng ẩn kẹp mỗi bước, FT kẹp cuối mỗi epoch (hoặc mỗi `input_clipping_interval` bước).
- **Giới hạn:** trọng số tầng ẩn `|w| ≤ 127/scale` (l1: 127/128, l2: 127/64, out: 127/128). FT: `±iinfo(dtype).max/256`.
- **CLP: P0.** Nếu không kẹp, xuất int8 sẽ báo lỗi tràn (`_safe_convert` ở `quantize.py:22-40` raise exception) hoặc âm thầm làm sai mạng.

### A9. Factorizer (đặc trưng ảo) cho FT và cho layer stack
- **Ở đâu:**
  - FT: `k32h3.py:39,52-73` (`virtual_weight` 768 hàng, cộng lặp vào 96 bucket), gộp khi xuất (`coalesce`), giải thích ở `docs/nnue.md:745-806`.
  - Layer stack: `stacked_linear.py:168-248` (`FactorizedStackedLinear`: một l1 chung cộng vào mọi stack, chỉ ở tầng 1 vì sau phi tuyến thì phân tích không còn đúng). Group factor (`ls_factors`) chia sẻ theo từng khóa stack: `stacked_linear.py:44-91`, `layer_stacks.py:78-81`.
- **Cách làm:** trọng số thật = W[bucket, f] + V[f]. V được khởi tạo bằng 0, được học chung cho mọi bucket, và gộp vào W khi xuất, nên định dạng mạng không đổi. Theo tài liệu, factorizer chủ yếu giúp ở giai đoạn đầu và với đặc trưng hiếm.
- **CLP: P0**, vì dữ liệu ít (hàng chục triệu thế thay vì hàng tỷ) và có king bucket. Áp dụng factorizer cho cả nhóm quân trên bàn lẫn nhóm chồng quân/tay. Lưu ý từ `docs/nnue.md:2851`: nếu gộp hai mặt phẳng vua (HalfKAv2), phải tách lại khi factorize (`k32h3.py:97-163`).

### A10. Khởi tạo
- **Ở đâu:** FT `input_feature.py:52-55` (uniform ±√(1/N_inputs)); bias FT `composed_feature_transformer.py:61-66`. Các stack được khởi tạo **giống hệt nhau** (`stacked_linear.py:94-99`). Bias đầu ra bằng 0 (`layer_stacks.py:75-76`).
- **CLP: P0** (sao chép y nguyên).

### A11. Layer stack (subnetwork) và bảng remap stack hiếm
- **Ở đâu:**
  - Khóa stack: `training_data_loader.cpp:460-522`. Có 4 khóa: `piececount` 8 trạng thái = (số quân − 1)/4; `queen` 4; `pawnhalf` 3; `manyoffi` 2. Tổng 192 stack (`nnue_architecture.h:49`; `network.cpp:140-157`).
  - Remap: stack có ít hơn `ls_remap_min = 50` mẫu trong dữ liệu dùng stack gần nhất (`modules/config.py:30-40`, `layer_stacks.py:39-50`, `train.py:140-177`).
  - Huấn luyện mọi stack cùng lúc bằng một Linear rộng gấp N lần rồi gather đầu ra (`stacked_linear.py:130-149`, `docs/nnue.md:2896-2957`).
- **CLP:** khóa phải phản ánh đặc thù có thả quân: (a) **dải số quân trên bàn** (≤ 38 quân không phải vua) và (b) **có quân trong tay hay không, cho từng bên**. Chi tiết ở Phần F. **P1.**

### A12. Fit hệ số sigmoid từ dữ liệu
- **Ở đâu:** `perf_sigmoid_fitter.py:11-20,58-91`. Chia điểm thành bucket 16 cp, tính tỷ lệ thắng theo bucket, `curve_fit` hàm `σ(k·x)` với trọng số `1/count`.
- **CLP: P0.** Chạy trên gen0 (sau khi đã lọc) để có `s = 1/k`. Dự đoán HCE của Kijin cho `s` khoảng 250–500 cp, nhưng **phải đo**. Đo lại cho mỗi thế hệ, vì thang điểm của mạng mới sẽ trôi.

### A13. Các tối ưu riêng cho GPU lớn (không áp dụng cho GTX 1060)
- `torch.compile` inductor (`train.py:346-357`) và TF32 (`train.py:302-318`): GTX 1060 là Pascal sm_61, **không có TF32, không có tensor core, FP16 rất chậm**. Inductor/Triton không hỗ trợ chính thức Pascal + Windows (kiến thức chung). Vì vậy chạy **eager FP32**.
- Kernel CuPy fused/tiled cho FT (`feature_transformer/*.py`): thay bằng `torch.nn.functional.embedding_bag(mode="sum")`, hoặc `index_add_` thuần torch. Đủ nhanh với L1 ≤ 512.
- DDP: không cần.
- **CLP:** bỏ qua. Kijin nên tự viết một trainer gọn (GPL-3.0 cho phép tham khảo sát).

### A14. Đếm thế duy nhất (HyperLogLog) và cảnh báo nghẽn loader
- **Ở đâu:** `data_loader/cpp/lib/hyperloglog.h`, `unique_counter.h`; `trainer/callbacks.py` (`UniquePositionLogger`, `DataLoaderBottleneckMonitor`).
- **CLP: P2.** Dùng để báo số thế duy nhất thực sự (sau loại trùng D4, xem Phần E) và để phát hiện GPU phải chờ CPU.

### A15. Sắp xếp lại neuron FT (ftperm) để tăng độ thưa
- **Ở đâu:** `ftperm.py:1-80` (`ZERO_BLOCK_SIZE = 4`). Gom các neuron hay cùng bằng 0 thành khối 4 byte, để `AffineTransformSparseInput` bỏ qua được nhiều khối.
- **Tác dụng:** chỉ tăng tốc, không đổi sức mạnh. **CLP: P3** (chỉ đáng làm khi L1 ≥ 512 và đã có sparse-input L1).

### A16. Công cụ kiểm chứng đi kèm
`cross_check_eval.py` (so eval Python với engine), `serialize.py` / `model/utils/serialize.py` (định dạng .nnue: header, hash, bảng stack `STACK_TABLE_HASH = 0x5A7AB1E5` ở dòng 71), `delete_bad_nets.py`, `run_games.py`. **CLP: P0** cho phần parity (yêu cầu bắt buộc trong bản nháp).

---

## Phần B. Dữ liệu và lọc dữ liệu (data loader C++)

### B1. Định dạng .bin (32 B/thế) và .binpack (chuỗi nước, khoảng 2–3 B/thế)
- **.bin:** `lib/training_data_entry.h:120-171`: 24 B vị trí nén + 2 B nước + 2 B score + 2 B (ply | result << 14) + 2 B rule50.
- **.binpack:** `lib/binpack.h:565-730`: thế đầu chuỗi lưu đủ, các ply sau chỉ lưu (chỉ số quân, chỉ số nước trong danh sách nước của quân đó) bằng số bit tối thiểu `usedBitsSafe`, cộng delta điểm mã hóa VLE (đổi dấu mỗi ply, `m_lastScore = −score`). Tệp chia chunk có header kích thước.
- **CLP:** chồng quân tới 40 quân, 4 hướng, tay 18 Binh nên 32 B là không đủ. Đề xuất bản ghi **cố định 64 B** (Phần G). Kiểu binpack (thế đầu + nước + delta điểm, khoảng 4–6 B/thế) để P3, chỉ khi dung lượng thành vấn đề. Lúc đó cần lõi luật Kijin chạy bên trong loader, việc này khả thi vì loader viết bằng C++ dùng chung code engine.

### B2. Predicate bỏ thế (`make_skip_predicate`)
- **Ở đâu:** `training_data_loader.cpp:914-1170`; tham số ở `data_loader/config.py:9-55`.
- **Cách làm (theo thứ tự):**
  1. **Mẫu cây search** (ply = TREE_SAMPLE_PLY): giữ theo `tree_sample_accept`; loại nếu `score == VALUE_NONE` (`:1038-1040`).
  2. **Loại `VALUE_NONE`** và loại **"điểm 0 giả"**: điểm 0 xuất hiện ngay sau điểm hợp lệ có |score| > 100 trong một ván không hòa (`:1042-1061`).
  3. **Bỏ cứng theo ply sớm** (`early_fen_skipping`, mặc định −1 = tắt).
  4. **Bỏ ngẫu nhiên** với xác suất `n/(n+1)` (`random_fen_skipping`).
  5. **Smart fen skipping:** bỏ nếu **nước tốt nhất là nước ăn quân, hoặc bên đi đang bị chiếu** (`:1071`, mặc định bật).
  6. **Lọc WLD:** bỏ với xác suất `1 − P(kết quả thực | score)` theo win-rate model (`:1074-1080`; mô hình ở `training_data_entry.h:68-103`, bản fit fishtest với `b *= 1.5`, điểm đổi sang cp bằng `100·score/208`, ply cắt ở 240). Mục đích: loại các thế mà điểm search mâu thuẫn với kết quả ván (nhãn nhiễu).
  7. **Thế đã quyết định:** `|score| ≥ 1000` chỉ được giữ với xác suất 0.3 (`:1082-1084`).
  8. **`simple_eval_skipping`** (tắt mặc định): bỏ thế cân bằng vật chất.
  9. **Bỏ mềm theo ply sớm:** nội suy tuyến tính xác suất giữ (ply 0: 0.1, ply 6: 0.15, ply 10: 0.25, ply 18: 0.75, ply 20: 1.0) (`:1093-1100`).
  10. **Cân bằng theo số quân:** spline Hermite 5 điểm (pc 0/8/16/24/32 tương ứng 0/0.4/1/1/0.75) làm phân bố mục tiêu. Hệ số α được cập nhật động với tỷ lệ bỏ tối đa 0.975, lịch sử giảm nửa sau mỗi 10 000 thế (`:1104-1170`).
- **CLP (từng mục):**
  - Mục 5: "ăn quân" gồm ăn cả Đội. Nên coi thêm **thả quân chiếu** là nước không yên tĩnh. **Cần lưu bestmove trong dữ liệu**, gen0 hiện chưa có. Biện pháp tạm: loại thế mà `|qsearch − static eval| > 60 cp` (tính lúc chuyển đổi dữ liệu).
  - Mục 6: dùng `P(thắng | score) = σ(score/s)` với s đã fit ở A12.
  - Mục 9: điều chỉnh theo độ dài ván CLP. Loại hẳn **tiền trận (ply < 4)**, vì quy tắc hàng thả phá đối xứng (Phần E).
  - Mục 10: thay "số quân trên bàn" bằng dải **số quân trên bàn** kết hợp **tổng quân trong tay**.
- **Ưu tiên:** mục 1–2, 5–7 là P0/P1; mục 9–10 là P2.

### B3. Trộn dữ liệu và xáo trộn
- **Ở đâu:** `data_loader/config.py:64-82`. Cửa sổ xáo trộn chung 1 048 576 entry; cân bằng tốc độ đọc giữa các file theo cửa sổ 400 MB; nhiều dataset được trộn ở mức chunk (`config.py:18-19`).
- **CLP:** bản ghi cố định cho phép **xáo trộn toàn cục ngay khi ghi shard** (30 triệu × 64 B = 1.9 GB RAM, vừa). Khi đó loader chỉ cần một cửa sổ xáo trộn nhỏ. Tập kiểm định (val) **tách theo `game_id`** (1% số ván) để tránh rò rỉ giữa các thế cùng ván. **P0.**

### B4. Mục tiêu (target) mỗi mẫu
- **Ở đâu:** `training_data_loader.cpp:643-648`: `outcome = (result+1)/2`, hoặc 2.0 nếu là mẫu cây search; `score` là điểm thô; `is_white` dùng để chọn thứ tự góc nhìn.
- **CLP:** giống hệt, tất cả tính theo bên đi.

### B5. Thực hành sinh dữ liệu (kiến thức chung: Stockfish/YaneuraOu gensfen)
- **Đa dạng khai cuộc:** random move hoặc multi-PV random trong vài ply đầu, cộng sách khai cuộc. Chỉ ghi thế từ ply ≥ 8–16.
- **Nhãn:** dùng số nút cố định (dao động ±20% để đa dạng), không dùng độ sâu cố định. Nhãn = điểm search ở gốc; ghi kèm bestmove.
- **Xử thua sớm (resign)** khi |score| > 3000 trong N ply liên tiếp. CLP không có hòa nên rất phù hợp.
- **Chấm lại (rescore)** dữ liệu cũ bằng mạng mới hoặc search sâu hơn. Thêm thế từ ván Kijin–Homei, ván HvH; **nhãn do Kijin chấm** (đúng ranh giới ở CLAUDE.md).
- **Loại trùng** bằng Zobrist chuẩn tắc D4 (Phần E).
- **Mẫu cây search** (TREE_SAMPLE_PLY trong loader SF mới): lấy thêm thế nằm trong cây search, chỉ có score, không có result. Rẻ và tăng đa dạng; **P3.**

---

## Phần C. Kiến trúc và lượng tử hóa Stockfish (SFNNv20)

### C1. Kiến trúc hiện tại
- **Ở đâu:** `nnue_architecture.h:45-63`, `modules/config.py:10-15`, `layer_stacks.py:59-140`.
- **Cấu trúc:**
  - FT: (K32H3 67 584 + FullThreats 59 808 + PP_3Wide 4 560) → **L1 = 1024 mỗi góc nhìn**.
  - **Nhân cặp (pairwise):** nửa đầu × nửa sau của mỗi góc nhìn, ra 512 u8 mỗi bên, tổng 1024 u8.
  - `fc_0`: 1024 → **L2 = 32**. Hai neuron cuối tạo đường **skip**: `out[30] − out[31]` cộng thẳng vào đầu ra (`nnue_architecture.h:129-131`, `layer_stacks.py:96`).
  - Ghép [SqrCReLU(x), CReLU(x)] ra 64; `fc_1`: 64 → **L3 = 32**; lại ghép [Sqr, CReLU] ra 64.
  - `fc_2` nhận **concat(l1x 64, l2x 64) = 128** → 1. Đầu ra = fc_2 + skip.
  - 192 layer stack.
- **Lịch sử đáng học** (`docs/nnue_architecture_history.md`):
  - v1 HalfKP 256×2-32-32.
  - v5 có PSQT và layer stack (từ 2022).
  - v6–v9 tăng L1 tới 3072.
  - v10 thêm Threats và giảm L1 về 1024.
  - v16 thêm PP_3Wide.
  - **v17 bỏ đường PSQT trực tiếp.**
  - v18 FT int8, 32 stack.
  - v19 K32H3, block "không có Xe/Hậu".
  - v20 có 192 stack kèm remap.
- **Ý nghĩa cho Kijin:** độ rộng FT không phải là tất cả. Đặc trưng tốt hơn (threats) cho phép L1 nhỏ hơn. Các đường skip/concat giúp tầng sau nhận được thông tin tuyến tính.

### C2. Hằng số lượng tử hóa
- **Ở đâu:** `nnue_common.h:59-71`, `quantize.py:69-114`.
- **Kiểu và hằng số:** `BiasType = i16`, `WeightType = i8` (FT), `ThreatWeightType = i8`, accumulator i16. `OutputScale = 16`, `WeightScaleBits = 6`, `FtMaxVal = 255`, `HiddenOneVal = 128`. Trainer: `ft_quantized_one = 256`, `ft_quantized_max = 255`, `hidden_one = 128`, `weight_scale_l1 = 128`, `l2 = 64`, `l_out = 128`, `nnue2score = 600`.
- **Chuỗi số học:**
  - FT: acc i16, kẹp [0, 255], tích cặp `(a·b) >> 9`, ra u8 ≤ 127 với "1.0 = 128" (`nnue_feature_transformer.h:419-428`; bản SIMD dùng `slli 7` + `mulhi` + `packus` ở `:360-368`). Hệ số hiệu chỉnh trong trainer: `256²/512/128 = 1` (`quantize.py:103-107`).
  - fc_0: trọng số i8 scale 128, bias i32 scale 128·128. CReLU dịch `>> 7`; SqrCReLU tính `x² >> (2·7 + 7)` (`sqr_clipped_relu.h:143-145, 236-239`).
  - fc_1: scale 64, nên CReLU `>> 6` và SqrCReLU `>> 19`.
  - Đầu ra: `fwdOut · 600·16 / (128·64·2)`, sau đó chia `OutputScale = 16` để ra Value (`nnue_architecture.h:133-141`, `network.cpp:174-175`).
- **CLP:** sao chép chuỗi này. Kijin v1 có thể dùng **FT i16** (an toàn khi L1 nhỏ) rồi chuyển sang i8 khi đo được nghẽn băng thông bộ nhớ (`docs/nnue.md:2873-2877`). **P0.**

### C3. Đặc trưng K32H3 (HalfKAv2_hm với 3 "block")
- **Ở đâu:** `features/k32h3.h:36-136`, `k32h3.cpp:86-133`, `model/modules/features/k32h3.py`.
- **Cách làm:**
  - Lật dọc theo góc nhìn (`56·perspective`). **Lật ngang sao cho vua mình luôn ở cột e..h** (`OrientTBL`, `nnue_common.h:79-88`). Nhờ vậy chỉ còn 32 bucket vua.
  - Có 11 loại mặt phẳng quân (hai vua gộp chung một mặt phẳng). Block: 0 = không còn Xe/Hậu; 1 = còn, nhưng đối phương không có Hậu; 2 = đối phương có Hậu (`k32h3.cpp:120-122`).
  - Tối đa 32 đặc trưng bật. Chỉ số được tính bằng một bảng offset XOR với ô (`make_index`).
  - **Phải refresh khi vua mình đi hoặc block thay đổi** (`requires_refresh`, `:128-133`).
- **CLP:** chuyển thành "vua mình chuẩn tắc theo D4 với 15 lớp" (Phần E/F). Cơ chế "block" tương tự cho CLP là **"đối phương có quân trong tay hay không"** (khả năng thả quân quanh vua thay đổi hẳn bản chất an toàn vua). Đây là thử nghiệm P2.

### C4. FullThreats và PP_3Wide
- **Ở đâu:** `features/full_threats.h:32-85`, `full_threats.cpp:36-169`; `docs/nnue.md:2859-2895`.
- **Cách làm:** đặc trưng dạng (quân tấn công, ô đi, ô đích, quân bị tấn công), đã định hướng theo góc nhìn và lật ngang.
  - **Khử trùng lặp:** bỏ cặp mà tập tấn công của quân A là tập con của quân B (pb, pq, pk, bq, rq, kq); với hai quân cùng loại, chỉ giữ một chiều (`from < to`); bỏ king–king. Ngoài ra bỏ đe dọa vào vua (v11/v12).
  - Tối đa 256 đặc trưng bật. Bản cập nhật tăng dần dựa trên `DirtyThreats`.
- **CLP:** rất mạnh nhưng đắt: quân trượt, quân xoay, chồng quân, và có rất nhiều cặp. Ước tính khoảng 10 700 tổ hợp (quân, từ, đến) mỗi màu × khoảng 16 mã nạn nhân, tức **khoảng 340 000 đặc trưng**. Cập nhật tăng dần phức tạp, vì xoay một quân làm đổi toàn bộ tia tấn công của nó. **P3**, sau khi bản cơ bản đã vượt HCE. Phiên bản rẻ hơn để thử trước: chỉ tính đe dọa tới **các ô quanh vua** và tới các Đội cao ≥ 2.

### C5. Accumulator, cập nhật tăng dần và Finny table
- **Ở đâu:** `nnue_accumulator.h:43-140`, `nnue_accumulator.cpp:85-1026`.
- **Cơ chế:**
  1. **AccumulatorStack** gồm `MAX_PLY + 1` trạng thái. `push` chỉ ghi `dirtyPiece / dirtyThreats` và block trước nước đi, đánh dấu `computed = false` (**lười**: chỉ tính khi thực sự cần eval) (`:85-94`).
  2. **`find_last_usable_accumulator`** đi ngược từ đỉnh stack tới trạng thái đã tính gần nhất, hoặc trạng thái ngay sau một thay đổi bắt buộc refresh (`:151-172`).
  3. Nếu tìm được trạng thái đã tính: **cập nhật xuôi** qua từng ply (`:174-190`). Nếu cả hai góc nhìn đều tính được thì gộp làm một vòng (`forward_update_incremental_both`, `:211-241`): bắt kịp góc nhìn chậm hơn trước, rồi đi chung phần đuôi.
  4. Nếu không: **refresh bằng Finny table** cho trạng thái mới nhất, rồi **cập nhật ngược** cho các trạng thái trung gian (`backward_update_incremental`, `:192-209`). Nhờ vậy khi search lùi về, các trạng thái đó đã sẵn.
  5. **Finny table** (`AccumulatorCaches`, `nnue_accumulator.h:55-88`): mỗi [block][ô vua][góc nhìn] lưu một accumulator kèm mảng quân và bitboard của lần dùng trước. Refresh chỉ cộng/trừ những ô khác nhau giữa entry và thế hiện tại (`get_changed_pieces` so 64 byte bằng AVX2, `:755-856`; `update_accumulator_refresh_cache`, `:990-1026`). Đặc trưng threats thì tính lại toàn bộ khi refresh.
  6. **Hybrid** khi vua mình đi mà không qua đường giữa bàn, block không đổi, số quân ≥ `MIN_PC_COUNT_HYBRID = 15`, và không phải nhập thành (`:117-147, 894-986`): accNew = entryNew(sau cập nhật) + (accCũ − entryCũ) + điều chỉnh. Cách này giữ lại phần threats đã có trong accCũ.
  7. **SIMD:** chia tile theo số thanh ghi (`SIMDTiling`). Cộng i8 vào i16 theo cặp bằng `maddubs` (`apply_feature_pair`, `:429-453`). `apply_feature_diff` tính "+add − sub" trong một `maddubs` bằng mẹo bias −128 (`:457-476`). Prefetch tile tiếp theo (`:352-360`). Chuyên biệt hóa template theo số lượng 1/2 thêm hoặc bớt (`:597-663`).
- **CLP:** xem chi tiết ở F4. Ý chính:
  - "Dirty" theo **ô** (≤ 3 ô: nguồn, đích, và ô của Đội bị ăn chính là ô đích) cộng delta tay.
  - Đặc trưng của mỗi ô được suy ra từ "mô tả ô" (top, subtop, số quân chôn, chiều cao). Cập nhật = hiệu đối xứng giữa danh sách đặc trưng cũ và mới của ô đó.
  - Finny table so sánh chữ ký 8 B của từng ô, thay cho so 1 byte/ô như SF.
- **Ưu tiên:** P0 (stack lười cộng cập nhật xuôi), P1 (Finny), P2 (cập nhật ngược, gộp cả hai góc nhìn), P3 (hybrid, maddubs pair).

### C6. Biến đổi đầu vào FT (pairwise) và NNZ
- **Ở đâu:** `nnue_feature_transformer.h:263-431`; `nnz_helper.h:73-122`; `layers/affine_transform_sparse_input.h:63-84, 126-340`.
- **Cách làm:** thứ tự [bên đi, bên kia]. Khi ghi u8, đồng thời ghi lại bitset/khối khác 0. fc_0 chỉ nhân các khối 4 byte khác 0 bằng `dpbusd` (giả lập bằng `maddubs` + `madd` trên AVX2).
- **CLP:** i7-8700K có AVX2, không có VNNI, nên dùng `m256_add_dpbusd_epi32`. Sparse input chỉ có lợi khi L1 ≥ 512. **P2.**

### C7. Chọn layer stack lúc chạy
- **Ở đâu:** `network.cpp:140-157` (công thức hỗn hợp cơ số, kèm `layerStackIndex[]` remap đọc từ file mạng ở `:365-389`). Gọi trong `evaluate` (`:159-176`).
- **CLP:** chỉ số tính từ (dải số quân trên bàn, trạng thái tay hai bên). Bảng remap được nhúng trong file .nn.

### C8. Hoán vị trọng số khi nạp mạng
- **Ở đâu:** `nnue_feature_transformer.h:106-194`. Hoán vị khối 128-bit sao cho `packus` cho ra đúng thứ tự.
- **CLP:** P1, cần ngay khi viết SIMD. Phải viết test parity giữa đường scalar và đường AVX2.

---

## Phần E. Đối xứng của CLP: phát hiện quan trọng nhất cho thiết kế

**Mệnh đề.** Ở giai đoạn chính trận (cả hai bên đã hết dự bị), luật CLP **bất biến chính xác dưới cả 8 phép đối xứng của hình vuông (nhóm D4)**, với điều kiện ánh xạ hướng quân tương ứng. Ngoài ra luật còn bất biến dưới phép đổi màu (CAM ↔ XANH).

**Lý do.** Bàn cờ là hình vuông 9×9. Không có phong cấp, không có vùng đặc biệt. Mọi vector đi được định nghĩa tương đối theo `facing`. V, L, P có tập nước đi đối xứng 4 hướng. Tập vector gốc của **mọi** quân xoay được (T, S, K, X, B, xem `rule.md` §3) đều đối xứng trái–phải trong hệ quy chiếu của chính quân đó: T `(-1,0),(-1,±1),(0,±1),(1,0)`; S `(-1,0),(-1,±1),(1,±1)`; K `(-2,±1),(2,0),(2,±2)`; X và B `(-1,0)`. Do đó, với một phản xạ M, ta có M∘R_f = R_{f'}∘M, và mọi nước đi cũng như mọi chiếu tương ứng 1–1. Luật lặp 3 lần, PAT, Điều 5 đều chỉ dựa trên đồng nhất thế cờ, nên cũng bất biến.

**Ngoại lệ duy nhất:** tiền trận. CAM chỉ được thả dự bị vào hàng b, XANH chỉ vào hàng h. Ràng buộc này chỉ bất biến dưới {id, lật trái–phải}, cộng thêm (xoay 180° kèm đổi màu). Tiền trận dài tối đa 4 ply.

**Cách ánh xạ hướng** (0 = lên, 1 = phải, 2 = xuống, 3 = trái):

| Phép biến đổi | Ô (r, c) → | Hướng f → |
| :--- | :--- | :--- |
| Xoay 90° theo chiều kim đồng hồ | (c, 8−r) | f+1 |
| Xoay 180° | (8−r, 8−c) | f+2 |
| Xoay 270° | (8−c, r) | f+3 |
| Lật trái–phải | (r, 8−c) | 1↔3; 0, 2 giữ nguyên |
| Lật trên–dưới | (8−r, c) | 0↔2; 1, 3 giữ nguyên |
| Chuyển vị (đường chéo chính) | (c, r) | 0↔3, 1↔2 |
| Chuyển vị phụ | (8−c, 8−r) | 0↔1, 2↔3 |

(Bảng tính từ quy tắc rotate_cw trong `rule.md` §2, mỗi phép đều phải được kiểm thử như ở dưới.)

**Hệ quả:**
1. **Bucket vua chuẩn tắc theo D4.** Áp Burnside cho 81 ô: (81 + 1 + 1 + 1 + 4×9)/8 = **15 quỹ đạo**. Miền cơ bản là tam giác `0 ≤ r ≤ 4, r ≤ c ≤ 4`. Chỉ số bucket `b = 5r − r(r−1)/2 + (c − r)`, cho ra 0..14, trong đó ô trung tâm (4,4) là bucket 14. Với mỗi góc nhìn, chọn phép g ∈ D4 đưa vua **mình** vào miền cơ bản. Khi vua nằm trên trục đối xứng thì có nhiều g thỏa mãn; chọn theo thứ tự ưu tiên cố định (id, lật trái–phải, lật trên–dưới, xoay 180°, chuyển vị, chuyển vị phụ, xoay 90°, xoay 270°). Như vậy **mạng bất biến D4 theo cấu trúc** mà không phải dùng augmentation, và mỗi thế dữ liệu được dùng hiệu quả như 8 thế.
   - So sánh: chỉ lật trái–phải kiểu SF cho 45 bucket; bản nháp đề xuất ~12 vùng (gộp tay, mất thông tin).
2. **Refresh** xảy ra mỗi khi vua mình đi (bucket và/hoặc g đổi), giống HalfKA. Finny table giữ chi phí refresh thấp.
3. **Loại trùng** bằng Zobrist chuẩn tắc, tức min của khóa trên 8 phép biến đổi (cộng đổi màu). Bước này quan trọng: thế khởi đầu đối xứng trái–phải, nên rất nhiều nhánh khai cuộc là ảnh gương của nhau.
4. **Kiểm thử bắt buộc** (giao cho `kijin-rules-auditor`, P0): với 10 000 thế chính trận ngẫu nhiên, kiểm tra `perft(g·pos, d) = perft(pos, d)` với d ≤ 3 và mọi g ∈ D4, cộng thêm đổi màu. Với thế tiền trận, chỉ kiểm tra {id, lật trái–phải}. Sau khi có mạng: kiểm tra `eval(g·pos) = eval(pos)` bit-exact.
5. **Tiền trận:** không đưa vào dữ liệu train. Trong engine, khi vẫn còn dự bị, chỉ chọn g trong {id, lật trái–phải}; đặc trưng dự bị (4 cái) báo cho mạng biết. Có thể chấp nhận sai số ở 4 ply này, vì đã có sách khai cuộc.

---

## Phần D. Phê bình bản nháp `reports/nnue_design.md`

| # | Bản nháp | Vấn đề | Sửa |
| :--- | :--- | :--- | :--- |
| 1 | Lật 180° cho XANH; gộp trái–phải để có khoảng 12 vùng vua | Bỏ lỡ đối xứng D4 chính xác (Phần E). 12 vùng gộp tay làm mất thông tin, trong khi 15 quỹ đạo D4 là gộp **không mất gì** | Chuẩn tắc D4 theo vua mình, 15 bucket |
| 2 | Quân đỉnh (bên, loại, hướng hiệu dụng, ô): 22 mặt phẳng mỗi bên | Đúng hướng, nhưng hướng phải được **biến đổi theo g**. Vua đối phương bị tách thành một nhóm 81 riêng | Gộp vua đối phương vào mặt phẳng quân như HalfKA: 23 mặt phẳng mỗi bên |
| 3 | Quân chôn (bên, loại, tầng 1 hoặc ≥ 2, ô), bỏ hướng | (a) **Mất hướng của quân ngay dưới đỉnh**, trong khi quân này trở thành quân điều khiển ngay khi quân đỉnh tách đi (`rule.md` §6.1). (b) "Có mặt" không phản ánh **số lượng**: chôn 1 hay 6 Binh như nhau, trong khi ăn cả Đội sẽ chuyển **toàn bộ** vào tay. (c) Đặc trưng "bên" thừa với ô đơn sở hữu | Tách **subtop có hướng** (22 mặt phẳng mỗi bên) và **đếm chôn kiểu nhiệt kế** (≥1, ≥2, ≥4) theo loại |
| 4 | Chiều cao Đội ≥ 2, ≥ 4 | Hơi thô, và gần như trùng với số quân chôn | Giữ ngưỡng ≥ 2/3/5/9 (rẻ) |
| 5 | Tay dạng nhiệt kế, B 1..10 | **B có thể lên tới 18**. T/S/K/X tối đa 4 và L/P tối đa 2 là đúng | B: 1..8, ≥ 10, ≥ 13, ≥ 18 (11 bậc) |
| 6 | ~76k input, 40–80 đặc trưng bật | Hợp lý về quy mô. Tuy nhiên bản nháp không nêu factorizer, nên với vài chục triệu thế các đặc trưng hiếm sẽ không học được | Factorizer ảo (A9) |
| 7 | FT 256, rồi 512 → CReLU/SCReLU → 16 → 32 → 1 | Đã lỗi thời so với SF: thiếu **tích cặp**, thiếu concat [Sqr, CReLU], thiếu skip. Tuy vậy 256 là kích thước hợp lý cho gen1 | Xem F3 |
| 8 | Layer stack theo số quân trong tay, 4–8 bucket | Đúng ý tưởng. Chưa định nghĩa khóa, chưa có remap cho stack hiếm | F3: 8 dải quân × 4 trạng thái tay, kèm remap |
| 9 | Lượng tử FT i16, tầng sau i8 + bias i32, AVX2 | Đúng. Thiếu chuỗi dịch bit chi tiết và thiếu fake quant/kẹp trọng số | C2, A7, A8 |
| 10 | Gen0: 20k nút/nước, 8 ply ngẫu nhiên; λ 0.7–1.0 | 20k nút với HCE khá đắt so với lợi ích. **Thiếu ghi bestmove**, nên không lọc được nước ăn quân/bị chiếu. Thiếu fit sigmoid; offset WDL phải bằng 0 vì không hòa | 5–10k nút có dao động; ghi bestmove, cờ in_check, game_id |
| 11 | Dữ liệu nhị phân khoảng 32 B/thế | **Không đủ** cho chồng tới 40 quân có hướng, tay tới 18 B. Trường hợp xấu nhất cần khoảng 46 B chỉ riêng cho bàn | Bản ghi 64 B cố định (Phần G) |
| 12 | Gen0 ≥ 20–50 triệu; các thế hệ sau ≥ 100 triệu | Hợp lý. Hiện mới có **0.67 triệu** thế, chỉ đủ cho một smoke test pipeline với mạng nhỏ, không đủ cho mạng 76k × 256 | Mục H1 |
| 13 | Parity, kiểm tra cập nhật tăng dần, cổng SPRT | Tốt. Còn thiếu kiểm thử bất biến D4, val tách theo ván, loại trùng D4 | Phần I |
| 14 | Không nhắc | Thiếu cơ chế refresh/Finny, giới hạn số đặc trưng thay đổi mỗi nước (một Đội cao bị ăn có thể đổi tới khoảng 80 đặc trưng), thiếu xử lý tiền trận | F4 |

---

## Phần F. Thiết kế NNUE cải tiến cho Kijin ("KJ-v1")

### F1. Đặc trưng: `KJ15^` (15 bucket vua D4, có factorizer)
Với mỗi góc nhìn p (us = p, them = đối phương), tính g = canon(ô vua của us). Mọi ô và mọi hướng đều được biến đổi qua g.

| Nhóm | Mã hóa | Số đặc trưng mỗi bucket |
| :--- | :--- | ---: |
| **TOP** | (chủ ∈ {us, them}, mã quân đỉnh, ô). Mã: T, S, K, X, B × 4 hướng = 20; L, P = 2; V = 1, tổng 23. Vua của us chỉ xuất hiện ở các ô thuộc bucket nhưng vẫn để chung mặt phẳng | 2 × 23 × 81 = **3 726** |
| **SUB** | (chủ, mã quân ngay dưới đỉnh, ô). 22 mã (không có V) | 2 × 22 × 81 = **3 564** |
| **BUR** | (chủ, loại quân chôn t ∈ {T,S,K,X,L,P,B}, ngưỡng k ∈ {≥1, ≥2, ≥4}, ô). "Chôn" = mọi quân dưới đỉnh, kể cả subtop; không tính hướng | 2 × 7 × 3 × 81 = **3 402** |
| **HGT** | (chủ, chiều cao ≥ 2/3/5/9, ô) | 2 × 4 × 81 = **648** |
| **HAND** | (chủ, loại, nhiệt kế). T/S/K/X mỗi loại 4 bậc, L/P mỗi loại 2 bậc, B 11 bậc, tổng 31 mỗi bên | 2 × 31 = **62** |
| **RSV** | (chủ, L hoặc P còn trong dự bị) | **4** |
| Tổng mỗi bucket | | **11 406** |
| **Tổng input** | 15 bucket × 11 406 | **171 090** |
| Ảo (factorizer) | Cùng 11 406 đặc trưng, không theo bucket | 11 406 (chỉ dùng khi train) |

- **Số đặc trưng bật mỗi góc nhìn:** TOP khoảng 25–38; SUB và BUR khoảng 0–30 (tùy số Đội); HGT khoảng 0–12; HAND khoảng 0–25. Điển hình **khoảng 50–90**, tối đa đặt **`MAX_ACTIVE = 160`**.
- **Phương án gen1 rút gọn** (dữ liệu còn ít): bỏ HGT, BUR chỉ dùng 2 ngưỡng (≥1, ≥3), nên mỗi bucket còn 9 090 đặc trưng, tổng 136k.

### F2. Lý do chọn như vậy
- TOP/SUB có hướng: hướng quyết định tập nước đi, nên là thông tin cốt lõi.
- BUR dạng đếm: giá trị "kho báu" khi ăn được Đội, cộng độ chắc chắn của Đội khi di chuyển.
- HAND dạng nhiệt kế: kinh nghiệm từ shogi (YaneuraOu dùng đặc trưng HalfKP có quân trong tay theo số lượng).
- Đặc trưng HAND không phụ thuộc vào ô, nên không chịu ảnh hưởng của g.

### F3. Mạng và lượng tử hóa
- **KJ-v1 (gen1–gen2):**
  - FT `171 090 → 256` mỗi góc nhìn. Trọng số **i16** (scale 256), bias i16, accumulator i16.
  - Ghép [us 256 | them 256]. Mỗi góc nhìn nhân cặp nửa đầu × nửa sau: `clamp(a, 0, 255)·clamp(b, 0, 255) >> 9`, ra 128 u8. Tổng **256 u8**.
  - `fc_0`: 256 → **16** (i8 scale 128, bias i32), trong đó neuron 14 − neuron 15 là skip. Concat [SqrCReLU(16) >> 21, CReLU(16) >> 7] cho ra 32.
  - `fc_1`: 32 → **32** (i8 scale 64). Concat [Sqr >> 19, CReLU >> 6] cho ra 64.
  - `fc_2`: concat(32 + 64 = 96) → 1 (i8 scale 128). Đầu ra = fc_2 + skip; cp = `out·600·16/2^14/16`.
  - **8 layer stack**, khóa = dải số quân trên bàn không kể vua `(n − 1)/5` → 0..7. Các stack dùng l1 factorized.
  - Kích thước file: FT 171k × 256 × 2 B ≈ **87.6 MB** (i16) hoặc 43.8 MB (i8); các tầng dày < 100 KB.
- **KJ-v2 (khi có ≥ 100 triệu thế):**
  - L1 = 512, L2 = 32, L3 = 32.
  - **32 stack** = 8 dải quân × 4 trạng thái tay (bên đi có hoặc không có quân trong tay × đối phương có hoặc không), kèm **remap** cho stack có ít hơn 5 000 mẫu.
  - FT chuyển sang **i8** (giảm băng thông). Sparse-input `fc_0` kèm ftperm.
  - Thử block "đối phương có tay" theo kiểu K32H3 (thêm ×2 bucket).
- **Tùy chọn:** đầu PSQT (8 giá trị i32 mỗi đặc trưng, mỗi stack một giá trị). Giúp học vật chất nhanh khi dữ liệu ít. SF đã bỏ ở v17 khi dữ liệu dồi dào. Đây là thử nghiệm P2, quyết định qua cổng SPRT.
- **Tốc độ ước tính:** cập nhật khoảng 6–10 hàng × 256 i16 cho mỗi góc nhìn, cộng các tầng dày khoảng 5k MAC. Tổng khoảng 1 µs/eval với AVX2, so với khoảng 2.5 µs/nút hiện tại (0.4 Mnps). Mất khoảng 20–40% nps là chấp nhận được.

### F4. Cập nhật tăng dần cho CLP (chồng quân, đi cả Đội, ăn cả Đội)
- **Mô tả ô** `SqDesc` (8 B): owner, top (5 bit), sub (5 bit), 7 số đếm chôn, height. **Đặc trưng của một ô = hàm thuần của (SqDesc, g, bucket)**, gồm tối đa 1 + 1 + 21 + 4 = **27** đặc trưng.
- **DirtyInfo** mỗi nước gồm tối đa 2 ô (src, dst), mỗi ô có SqDesc cũ và mới, cộng delta tay (loại, số cũ, số mới) và delta dự bị.
  - Đi quân lẻ từ một Đội: src: subtop thành top mới, quân kế tiếp thành subtop mới, BUR của loại subtop cũ giảm 1. Khoảng 4–8 đặc trưng.
  - **Đi cả Đội:** xóa toàn bộ đặc trưng của src (≤ 27), thêm toàn bộ ở dst (≤ 27).
  - **Ăn Đội:** xóa đặc trưng của Đội địch ở dst (≤ 27). Tay tăng theo nhiệt kế; một Đội 10 Binh có thể làm bật thêm tới khoảng 10 đặc trưng.
  - Xoay tại chỗ: 2 đặc trưng. Thả quân: 2–6 đặc trưng ở dst, cộng 1 đặc trưng tay.
- **Thuật toán:** feats(old) và feats(new) đều là danh sách đã sắp xếp. Phần bị xóa = old \ new, phần thêm = new \ old. Tổng trường hợp xấu nhất khoảng 90 thay đổi. **Nếu tổng thay đổi > 48**, refresh bằng Finny thay vì cập nhật (giống ý `MaxActiveDimensions` trong SF).
- **Vua mình đi** thì **luôn refresh góc nhìn đó** (g và bucket đổi). Góc nhìn kia vẫn cập nhật tăng dần: vua đối phương chỉ là một quân TOP.
- **Finny table:** `[81 ô vua][2 góc nhìn]` (khóa theo ô, vì g phụ thuộc ô cụ thể chứ không chỉ quỹ đạo). Mỗi entry có `acc[256] i16` + `SqDesc[81]` + chữ ký tay, khoảng 1.2 KB. Toàn bảng khoảng **200 KB mỗi luồng**. Khi refresh: so 81 SqDesc (AVX2 so 8 B mỗi ô), chỉ tính lại đặc trưng của các ô khác nhau và phần tay.
- **Stack lười + cập nhật xuôi** (C5 bước 1–3) là P0. Cập nhật ngược và gộp hai góc nhìn là P2.
- **Kiểm thử P0:** sau mỗi chuỗi 200 nước ngẫu nhiên (kể cả đi Đội, ăn Đội cao, thả, xoay), so accumulator tăng dần với accumulator tính lại từ đầu, phải khớp bit-exact. Làm giống selfcheck hash hiện có.

---

## Phần G. Định dạng dữ liệu `.kpos` (64 B/thế, little-endian)

| Byte | Nội dung |
| :--- | :--- |
| 0–10 | Bitmap 81 ô có quân (bit `sq = r·9 + c`) |
| 11–45 | Dòng bit theo thứ tự ô: với mỗi ô có quân, 1 bit chủ, rồi với từng quân từ đáy lên đỉnh: loại (3 bit) + hướng (2 bit) + `more` (1 bit, còn quân phía trên hay không). Trường hợp xấu nhất 40 × 6 + 40 = 280 bit = 35 B |
| 46–49 | stm (1 bit), dự bị (4 bit: CAM L, CAM P, XANH L, XANH P), **tay CAM** 21 bit (T, S, K, X mỗi loại 3 bit; L, P mỗi loại 2 bit; B 5 bit). **Tay XANH được suy ra** từ kho cố định 40 quân trừ bàn, dự bị và tay CAM |
| 50–51 | score i16, theo bên đi, đơn vị cp; 32002 = VALUE_NONE |
| 52–53 | ply u16 |
| 54 | result i8 theo bên đi (−1, 0, +1) |
| 55 | flags: in_check, best_capture, best_drop, best_team, best_rotate, tree_sample, prelude |
| 56–58 | bestmove 24 bit: kiểu (2 bit), src (7 bit), dst (7 bit), loại quân thả (3 bit), hướng sau nước đi (2 bit) |
| 59 | depth hoặc số nút (log2) u8 |
| 60–63 | game_id u32 (dùng để tách val và để loại trùng theo ván) |

- **Dung lượng:** 30 triệu thế = 1.9 GB; 100 triệu = 6.4 GB; 300 triệu = 19 GB. Vừa hạn mức 32 GB dữ liệu (và 40 GB cho toàn Kijin), cần xoay vòng thế hệ cũ.
- **Gen0 text 87 MB** chuyển đổi được thành khoảng 43 MB (bestmove ghi là 0, cờ `no_move`). Khi chuyển đổi có thể tính sẵn in_check, cộng một lần qsearch để gắn cờ "không yên tĩnh".
- **Loader:** một DLL C++ dùng **chung header đặc trưng** với engine (`nnue_features.h`), để parity được bảo đảm ngay từ mã nguồn. Gọi qua ctypes, theo mẫu `training_data_loader.cpp` (SparseBatch: offset + index CSR, stm, score, outcome, stack). Dùng 4 luồng giải mã, khoảng 2–4 triệu thế/s, nhanh hơn GPU.
- Định dạng kiểu binpack (thế đầu + nước + delta điểm, khoảng 5 B/thế) để P3.

---

## Phần H. Công thức huấn luyện khả thi trên GTX 1060 6 GB

**Ước lượng thông lượng** (chưa đo, phải bench trước):
- FT 171k × 256 FP32 = 175 MB; trạng thái Adam ×2 = 350 MB; gradient dày 175 MB. Tổng khoảng 0.8 GB VRAM.
- Một bước batch 16384: `embedding_bag` khoảng 16384 × 2 × 80 hàng × 256 float ≈ 2.7 GB đọc, cộng Adam khoảng 1.2 GB. Với băng thông 192 GB/s, mất khoảng 25–40 ms/bước.
- Như vậy khoảng **150–400 nghìn thế/s**; **1 tỷ mẫu mất khoảng 1–2 giờ**.

### H1. Bước 0, ngay bây giờ (0.67 triệu thế gen0): smoke test pipeline, không nhằm tăng Elo
- Chuyển đổi sang .kpos, fit s, loại tiền trận, áp lọc WLD.
- Mạng nhỏ: chỉ TOP + HAND, 1 bucket (vẫn chuẩn tắc D4), L1 = 64, L2 = 8, L3 = 16, 1 stack.
- 40 epoch × 0.6 triệu mẫu, LR 1e-3, γ 0.93, λ 0.8.
- Mục tiêu: kiểm chứng parity Python/C++, cập nhật tăng dần, bất biến D4, đường xuất .nn, và loss val giảm. Có thể chạy cổng SPRT so với HCE để có tín hiệu sớm.

### H2. Gen1 (dữ liệu: **30–50 triệu thế** HCE)
- Sinh dữ liệu 5–10k nút/nước, dao động ±20%, 8–12 ply đầu random hoặc multi-PV, chỉ ghi từ ply 12, resign khi > 3000 trong 6 ply. Ước tính khoảng 1 triệu thế/giờ với 8 luồng, tức khoảng **2–3 ngày làm việc** trong khung 00:01–18:00.
- **Kiến trúc:** KJ-v1 bản rút gọn hoặc đầy đủ, L1 = 256, 8 stack, factorizer bật.
- **Huấn luyện:**
  - batch 16384, epoch_size 10 triệu, **300 epoch** (3 tỷ mẫu, khoảng 4–8 giờ: một phiên trong khung giờ, hoặc chia 2 phiên bằng checkpoint).
  - Adam, LR **1e-3**, γ = 0.990/epoch (LR cuối khoảng 5%), weight decay 0, clip gradient 2.0.
  - **λ: 1.0 → 0.75** tuyến tính. `pow_exp = 2.5`. Offset 0, in/out scaling = s_fit (và 1.05·s_fit cho đầu ra).
  - Fake quant bật từ epoch 5. Kẹp tầng ẩn mỗi bước, kẹp FT mỗi epoch.
  - Val = 1% số ván. Chọn checkpoint theo loss val, rồi **cổng SPRT** so với HCE.
  - SWA từ epoch 240 là tùy chọn.
- **Lọc dữ liệu:** bỏ bestmove ăn quân hoặc bị chiếu; WLD; |score| ≥ 1000 giữ 30%; bỏ ply mềm < 16; loại trùng D4.

### H3. Gen2+ (self-play bằng mạng, mỗi thế hệ **60–100 triệu thế**)
- Sinh dữ liệu bằng Kijin-NNUE với 8–12k nút. Train trên **thế hệ mới (70%) + thế hệ trước (30%)**, chấm lại thế hệ cũ bằng mạng mới nếu còn thời gian.
- Khởi tạo từ mạng trước (fine-tune 100–150 epoch, LR 5e-4) **và** train từ đầu (300 epoch). Giữ bản nào thắng cổng SPRT.
- Lên KJ-v2 (L1 = 512, 32 stack) khi tổng dữ liệu đạt ≥ 100 triệu thế duy nhất.
- λ: 1.0 → 0.85 khi teacher đã mạnh hơn. Fit lại s mỗi thế hệ.
- Đưa thêm thế từ ván Kijin–Homei, ván HvH và ván thua của Kijin, **chấm nhãn bằng Kijin**.

---

## Phần I. Kiểm chứng và thứ tự triển khai

| Ưu tiên | Việc | Chi phí |
| :--- | :--- | :--- |
| P0 | Kiểm thử bất biến D4 bằng perft (rules-auditor) | Nhẹ |
| P0 | Header đặc trưng dùng chung, kèm test "tăng dần = tính lại" sau 200 nước ngẫu nhiên | Vừa |
| P0 | Bộ chuyển đổi text sang `.kpos`; generator ghi bestmove, cờ, game_id | Nhẹ |
| P0 | Fit sigmoid s; loss WDL offset 0; remap mate | Nhẹ |
| P0 | Trainer PyTorch: embedding_bag FT, tích cặp, stack, factorizer, kẹp trọng số, xuất .nn | Vừa |
| P0 | Parity Python (float, có fake quant) vs C++ int trên ≥ 10 000 thế: lệch ≤ 1–2 cp | Nhẹ |
| P1 | Stack accumulator lười, Finny table, SIMD AVX2, hoán vị packus | Vừa |
| P1 | Lọc smart/WLD/decided; loại trùng D4; val tách theo ván | Nhẹ |
| P2 | Cập nhật ngược và gộp hai góc nhìn; sparse-input fc_0; PSQT; block "đối phương có tay" | Vừa |
| P3 | Đặc trưng đe dọa (kiểu FullThreats, bản rút gọn quanh vua); ftperm; Ranger-lite; jitter λ; mẫu cây search; định dạng kiểu binpack | Nặng |

**Nguồn chính (file:dòng):**
- nnue-pytorch: `model/nnue.py:33-84,136-260,400-459`; `model/config.py:41-138`; `model/lambda_utils.py:22-104`; `model/quantize.py:43-200`; `model/modules/layer_stacks.py:12-140`; `model/modules/stacked_linear.py:19-248`; `model/modules/config.py:9-40`; `model/modules/features/k32h3.py:7-163`; `input_feature.py:52-55`; `feature_transformer/composed_feature_transformer.py:61-177`; `double_ft_functions.py:65-78`; `optimizers/*`; `train.py:300-430`; `config.py:49-104`; `trainer/callbacks.py:79-209`; `data_loader/config.py:9-82`; `data_loader/cpp/training_data_loader.cpp:460-648,914-1170`; `lib/training_data_entry.h:47-171`; `lib/binpack.h:565-730`; `perf_sigmoid_fitter.py`; `ftperm.py:69`; `docs/nnue.md:745-806,2841-2957`; `docs/nnue_architecture_history.md`.
- Stockfish: `nnue_architecture.h:45-142`; `nnue_common.h:59-88`; `nnue_feature_transformer.h:99-431`; `nnue_accumulator.h:43-140`; `nnue_accumulator.cpp:85-1026`; `features/k32h3.h/.cpp`; `features/full_threats.h/.cpp`; `network.cpp:140-176,365-410`; `layers/sqr_clipped_relu.h:82-239`; `layers/affine_transform_sparse_input.h:63-340`; `nnz_helper.h:73-122`.
