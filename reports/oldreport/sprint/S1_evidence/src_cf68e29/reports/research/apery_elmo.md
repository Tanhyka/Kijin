# Apery (C++), apery_rust, elmo — kỹ thuật thu hoạch cho Kijin

Phạm vi: đọc từng dòng `apery-master/src` (search, evaluate, evalList, position/doMove/see/mate1ply/isDraw, hand, movePicker, thread, tt, timeManager, book, usi.cpp phần LEARN), `apery-master/utils/fv38`, và `apery_rust-master/src` (evaluate/kppt.rs, learn.rs, thread.rs, search.rs, movepick.rs, timeman.rs, tt.rs, book.rs, usi.rs).

Đường dẫn gốc: `E:\all-code\Code1\Docs\all reference sources\Shogi engine\`. Ký hiệu `A:` = `apery-master/src/`, `R:` = `apery_rust-master/src/`.

> **Cảnh báo về nguồn elmo.** Thư mục `elmo-main` **không phải** engine shogi elmo. Đó là "Elmo — open-source AI visibility tracking" (ứng dụng web TypeScript về SEO cho AI, README dòng 1–40, không có file nào chứa `sfen`/`shogi`/`将棋`). Phương pháp elmo trong báo cáo này lấy từ:
> (1) cài đặt elmo-loss có trong Apery `A:usi.cpp:892-903`, nơi có chú thích 「目的関数をelmoと同様に変更」 (đổi hàm mục tiêu giống elmo) và 「elmo と同様の配分」 (tỉ lệ phối giống elmo);
> (2) trí nhớ của tôi về learner của YaneuraOu (bản 2017–2020, nơi elmo được phát triển). Bản YaneuraOu-master hiện có trong thư mục tham chiếu đã bỏ learner.
> Web fetch tới tài liệu giới thiệu (appeal) WCSC27 của elmo bị lỗi socket, và WebSearch chạm giới hạn. Các con số đánh dấu **[nhớ]** chưa được kiểm chứng lại trong phiên này.

Các chỗ thích nghi cho CLP đã được đối chiếu với `Kijin/ref/rule.md`: chồng quân một phe; ăn = bắt cả chồng; đi cả Đội; xoay tại chỗ; thả lên chồng mình; ai tạo lần lặp thứ 3 thì thua (xét trước mate); PAT thua.

Mức ưu tiên: **A** = làm ngay, lợi lớn; **B** = nên làm sau khi A ổn; **C** = để sau hoặc chỉ là ý tưởng.

---

## 0. Tóm tắt điều quan trọng nhất cho Kijin

1. **Loss kiểu elmo** (A): `g = (1−λ)(σ(e)−t) + λ(σ(e)−σ(s_teacher))`, với σ(x)=1/(1+e^(−x/600)) và λ=1/3 (`A:usi.cpp:897-903`). Đây là gradient theo logit của cross-entropy trộn giữa kết quả ván và điểm của teacher. CLP không có hòa nên t∈{0,1}, và tín hiệu kết quả ván rất sạch.
2. **Đặc trưng "mỗi quân vật lý một ô danh sách"** (A cho KPP/NNUE): danh sách cố định 38 phần tử. Quân trong tay được mã hóa *tích lũy* (`hand_X + i`, i=1..n). Nước đi chỉ đổi 1 phần tử, ăn quân đổi 2 phần tử → cập nhật vi sai O(N) (`A:evalList.cpp`, `A:position.cpp:365-468`). Với CLP cần tổng quát lên k phần tử, vì ăn một chồng là lấy cả chồng.
3. **mate1ply ở mọi nút** (A), kể cả qsearch (`A:search.cpp:385-386`, `A:search.cpp:868-878`). Với luật thả tự do của CLP, mate 1 nước bằng thả quân rất hay gặp.
4. **SEE và futility theo "giá trị ăn = 2× giá trị quân"** (A): `CapturePieceScore = 2·PieceScore` (`A:pieceScore.hpp`). Với CLP: ăn chồng = Σ(giá trị trên bàn + giá trị trong tay) của mọi quân trong chồng.
5. **Phát hiện lặp ưu thế/kém thế** (B): cùng bàn cờ nhưng tay cờ ⊇ thì trả điểm "thắng gần chắc" (`A:position.cpp:1864-1867`). Phép so tay chỉ là một lệnh trừ và một mask borrow (`A:hand.hpp`).
6. **Sinh teacher**: vị trí gốc cộng nước ngẫu nhiên quanh vua, bỏ thế lệch, tự chơi depth 8 với cửa sổ đầy, xử thua khi |score|>ngưỡng, tối đa 400 ply, mỗi bản ghi 42 B (`A:usi.cpp:305-500`, `R:learn.rs:40-252`).
7. **Quản lý thời gian khi có byoyomi** (A cho điều kiện 6 s + 0.4 s): Apery C++ cộng byoyomi vào optimum/maximum khi ply ≥ 20 (`A:timeManager.cpp:93-104`). apery_rust **lùi bước**: byoyomi thành movetime, tắt hẳn quản lý thời gian (`R:usi.rs:56-63`).

---

## 1. Lượng giá Apery: KPPT (KPP + KKP có thành phần lượt đi)

### 1.1 Bảng chỉ số đặc trưng (EvalIndex) — `A:evaluate.hpp:36-71`
- Phần tay cờ trước, mỗi loại quân có hai khối f_ (quân ta) và e_ (quân địch), kích thước = số tối đa + 1: pawn 19, lance/knight/silver/gold 5, bishop/rook 3. Tổng `fe_hand_end = 90`.
- Phần bàn cờ: 9 loại quân (pawn, lance, knight, silver, gold — gộp cả 4 loại quân phong cấp đi như gold —, bishop, horse, rook, dragon) × 2 màu × 81 ô. `fe_end = 90 + 18·81 = 1548`.
- Chỉ số "0 quân trong tay" tồn tại nhưng không bao giờ được tham chiếu (di sản Bonanza, chú thích ở dòng 34-35). Có thể nén lại cho vừa cache.
- **Mã hóa tay cờ tích lũy** (`A:evalList.cpp` hàm `set`): có n quân X trong tay thì sinh n đặc trưng `f_hand_X+1 … f_hand_X+n`. Như vậy "quân thứ k trong tay" là một đặc trưng riêng, và lợi ích biên của quân thứ k được học tự động.
- **Danh sách cố định `ListSize = 38`** (40 quân trừ 2 vua). Mỗi quân vật lý luôn chiếm đúng một ô danh sách, dù đang ở trên bàn hay trong tay. Ánh xạ hai chiều `listToSquareHand[]` và `squareHandToList[]` cho phép tìm ngay ô danh sách khi đi hoặc thả quân.
- Hai góc nhìn `list0` (từ quân đen) và `list1` (ô lật bằng `inverse(sq)`, màu đảo). Kết quả là chỉ cần **một** bảng KPP dùng cho cả hai vua.

**Vì sao hiệu quả:** vòng lặp có độ dài cố định, cập nhật vi sai chỉ đụng 1–2 phần tử, và không phải xử lý trường hợp tay cờ trống.

**CLP (đã đối chiếu `Kijin/ref/rule.md`):**
- Tổng luôn là 40 quân; trừ 2 Vương còn **N = 38 ô danh sách**, trùng đúng con số của shogi.
- Loại quân: V (vua); T, S, K, X, B xoay được (4 hướng); L, P không xoay. Không có phong cấp.
- Mỗi quân vật lý giữ một ô danh sách cố định.
- Chỉ số trên bàn = (loại, màu, **hướng**, ô, **vị trí trong chồng**). Một chồng luôn thuộc **một phe** (rule §5); chỉ quân đỉnh điều khiển; quân bị đè chỉ "lộ ra" khi quân đỉnh đi lẻ (§6.1). Hướng của quân bị đè vẫn có nghĩa.
- Đề xuất: top = (5×4 + 2) loại-hướng × 81 ô × 2 màu = **3564** đặc trưng; quân bị đè dùng khối riêng (loại-hướng × ô × màu, độ sâu 1 và "sâu hơn" gộp làm một) ≈ thêm 3564.
- Kho **Reserve** (prelude, chỉ có L và P) và kho **Prisoners** là hai khối tay riêng, cả hai mã hóa tích lũy.
- **Ăn = bắt cả chồng địch** (rule §7): k quân cùng lúc vào Prisoners. **Đi cả Đội** (§6.2) làm đổi ô của k quân. Thả quân lên chồng mình làm đổi vị-trí-trong-chồng của quân cũ (nếu chỉ số phân biệt đỉnh/bị đè).
- Vì vậy ChangedLists phải chứa tới `k_src + k_dst` phần tử (Apery chỉ có 2, `A:position.hpp:53-61`). Vi sai O(k·N); nếu k lớn (chồng cao tới 38) thì refresh toàn bộ còn rẻ hơn.
- **Gain/cost:** lợi rất lớn khi lên KPP/NNUE; công sức trung bình (2–3 ngày). **Ưu tiên A** (làm cùng lúc với việc thiết kế đặc trưng).

### 1.2 Công thức điểm — `A:evaluate.hpp:398-402`, `A:evaluate.cpp:297-361`
- Mỗi phần tử là `s16[2]` = (board, turn). Ba tổng: `p[0]` = KPP nhìn từ vua đen; `p[1]` = KPP nhìn từ vua trắng (dùng `KPP[inverse(wk)]` trên `list1`); `p[2]` = KKP[bk][wk][list0[i]] cộng thêm `material·FVScale` (FVScale=32).
- `scoreBoard = p0[0] − p1[0] + p2[0]`; `scoreTurn = p0[1] + p1[1] + p2[1]`; `eval = (c==Black ? board : −board) + turn`, sau đó chia FVScale.
- Thành phần "turn" là một giá trị thưởng cho bên đang đi: cùng đặc trưng nhưng có trọng số phụ thuộc lượt đi (KPPT, xuất phát từ Apery/elmo 2016–2017). Nó học được "tempo" theo ngữ cảnh: quân bị tấn công mà mình đang có lượt thì đỡ nguy hiểm hơn.
- Vật chất tách riêng (`pos.material()`, giá trị ở `A:pieceScore.hpp`: Pawn 90, Lance 315, Knight 405, Silver 495, Gold 540, Bishop 855, Rook 990, Horse 945, Dragon 1395). KPP chỉ học phần dư.
- Kích thước: KPP = 81×1548×1548×2×2 B ≈ **776 MB**; KKP = 81×81×1548×4 B ≈ 40 MB.

**CLP:** F (số đặc trưng trên bàn) ≈ 3564 (đỉnh) + 3564 (bị đè) ≈ 7.1k, cộng với tay cờ (Prisoners + Reserve tích lũy). **KPP đầy đủ 81×F² là bất khả** (≥3 GB, và dữ liệu quá thưa). Xem đề xuất ở §6: KP + PP nhỏ hoặc factorized, hoặc đi thẳng tới NNUE HalfKP. Ý tưởng "turn component" thì **rẻ và nên giữ (B)**: nhân đôi mỗi trọng số thành (board, stm).

### 1.3 Cập nhật vi sai — `A:evaluate.cpp:163-264`, `R:kppt.rs:361-590`
- Quân thường đi (không ăn): `diff = doapc(new) − doapc(old)`. `doapc` cộng KKP và KPP(idx, mọi phần tử) cho cả hai góc nhìn. Trước khi gọi `doapc(old)`, phần tử trong list được tạm đặt lại giá trị cũ để cặp (new, old) không bị đếm sai.
- Có ăn quân (2 phần tử đổi): `+doapc(new0) + doapc(new1) − KPP(new0,new1)` (trừ phần đếm đôi), rồi `−doapc(old0) − doapc(old1) + KPP(old0,old1)`.
- Vua đi: chỉ tính lại toàn bộ KPP của **phía vua vừa đi** (khoảng 703 lần tra) và KKP; phía còn lại vẫn dùng vi sai (nếu nước vua ăn quân thì dùng `doablack`/`doawhite`).
- Cờ hiệu `ScoreNotEvaluated` trong `staticEvalRaw.p[0][0]`. Vì vậy search **luôn gọi evaluate ở mọi nút, kể cả khi bị chiếu** (`A:search.cpp:881`, chú thích 「評価関数の差分計算の為に、常に評価関数を呼ぶ」), để chuỗi vi sai không bị đứt.
- Null move: chép `staticEvalRaw` sang con (`A:search.cpp:924`), vì chỉ lượt đi thay đổi, mà KPPT đã giữ cả hai thành phần.

**CLP:** đúng mô hình "accumulator" của NNUE. Bài học: (a) luôn đánh giá dọc đường để vi sai không gãy; (b) với nước vua dùng "refresh một phía". **Ưu tiên A** khi có KP/PP.

### 1.4 Eval hash không phụ thuộc lượt — `A:evaluate.cpp:433-455`, `A:evaluate.hpp:438-472`
- Khóa là `getKeyExcludeTurn()`. Một entry phục vụ cả hai bên, vì `sum(turn)` chỉ được tính ở cuối.
- Kỹ thuật lockless: `key ^= data[0]^data[1]^data[2]`, giải mã bằng cách XOR lại. Với AVX2 thì entry 32 B được chép nguyên tử. Kích thước `0x400000` entry (134 MB).
- Phải xóa eval hash sau mỗi lần cập nhật trọng số khi học (`A:usi.cpp:965`).

**CLP:** HCE của Kijin rẻ, nên eval hash chỉ đáng làm khi lượng giá đắt (KP/PP/NNUE). **B**. Thủ thuật XOR-key áp dụng được cho mọi bảng chia sẻ giữa các luồng: **gem**.

### 1.5 Chuyển đổi fv38 (gộp KP vào KKP, vi sai tay cờ) — `apery-master/utils/fv38/main.cpp:197-450`
- Chuyển định dạng Bonanza (có KP và chỉ số "0 quân trong tay") sang định dạng 38 phần tử cố định:
  - cộng mọi số hạng "0 quân" vào bảng KK;
  - biến KP thành các chênh lệch theo số lượng tay cờ (`KBN −= KB(N−1)`);
  - gộp KP vào KKP, để khi chạy không phải tra KP riêng.
- Bài học: **khi suy luận, gộp mọi số hạng có hạng thấp hơn (K, KP, KK) vào bảng có hạng cao hơn**. Khi học, giữ chúng tách riêng để dùng làm "factorizer" (chia sẻ thống kê).

**CLP:** học với các factor riêng (P, KP, PP), xuất ra bảng đã gộp. **B**.

### 1.6 Chia sẻ trọng số đối xứng — `A:evaluate.hpp:194-216`, `A:evaluate.hpp:258-306`
- `minKPPIndex`: KPP[k][i][j] và KPP[k][j][i] dùng chung một ô (chọn địa chỉ nhỏ hơn). `sumMirror()` gom gradient về ô đại diện trước khi cập nhật, sau đó `copyEvalToInteger` rải lại giá trị.
- Bỏ các cặp vô nghĩa: i==j; KKP khi hai vua trùng ô; quân đứng trên ô vua; chỉ số "0 quân".
- Có khung cho mã chỉ số âm (cùng ô nhưng đổi dấu), dùng cho đối xứng ngược dấu; ở đây không thực sự dùng.
- Bảng khởi tạo `inverseFileIndex…` (`A:evaluate.hpp:123-146`) chuẩn bị cho đối xứng gương trái–phải (chưa dùng trong learner này).

**CLP:** đối xứng trái–phải tồn tại nếu luật đối xứng, nhưng phải gương cả **hướng** (Đông↔Tây). Điều này giảm tham số khoảng 2× và tăng dữ liệu hiệu dụng khoảng 2×. **A** cho mọi cấp độ học, kể cả Texel HCE: tham số PST nên được chia sẻ qua gương.

---

## 2. Learner của Apery (elmo-style, tối ưu kiểu Bonanza bằng điểm lá qsearch) — `A:usi.cpp:233-984`

### 2.1 Sinh teacher: `make_teacher` — `A:usi.cpp:305-529`
- Gốc: các thế cờ (HuffmanCodedPos 34 B) lấy từ kỳ phổ. Mỗi ván chọn ngẫu nhiên một gốc, rồi gọi `randomMove`:
  - 50%: vua đi ngẫu nhiên tới một ô kề; sau đó 50% đối thủ đi một nước hợp lệ ngẫu nhiên;
  - 50%: cả hai bên mỗi bên đi một nước hợp lệ ngẫu nhiên.
  - Sau đó chuyển sang SFEN và nạp lại, để cắt lịch sử. Thứ được khuyến khích là **"玉の移動を多めに"** (đi vua nhiều hơn), nhằm phủ được các thế vua lệch.
- Search depth 4 trước; nếu |score| > 4000 thì bỏ gốc này (thế đã lệch, không có ích cho học).
- Tự chơi bằng `go depth 8` với **cửa sổ đầy** (chế độ LEARN đặt α/β = ±ScoreMaxEvaluate, không aspiration: `A:search.cpp:554-556`), Threads 1, Hash 256 MB, MultiPV 1, không book.
- Mỗi thế lưu: hcp, `eval` = **static eval của lá PV** (đi hết PV rồi gọi `evaluate`, đổi về góc nhìn gốc), bestMove16, endPly, gameResult. Hai giá trị cuối được ghi lại cho cả ván khi ván kết thúc.
- Kết thúc ván: |score| > 10000 → bên thua xin thua; không có bestMove → bên đi tuyên bố thắng (nhập vương); một khóa xuất hiện lần thứ 2 → hòa (coi như 千日手); 400 ply → hòa.
- Định dạng 42 B mỗi thế (`A:position.hpp:180-188`), "100万局面で42MB" (1 triệu thế ≈ 42 MB).

**apery_rust `generate_teachers`** (`R:learn.rs:94-266`) — các thay đổi:
- lưu **điểm search của gốc** (`rm.score`) thay vì eval của lá PV;
- ngưỡng xử thua 4000 (thay vì 10000); bỏ ván nếu ngay thế đầu đã vượt ngưỡng;
- depth là tham số; Hash 1024 MB mỗi luồng cộng EvalHash 256 MB.
- apery_rust **không có learner**.

**CLP:**
- Kijin đã có self-play generator. Thêm vào: (a) đi ngẫu nhiên đầu ván, thiên về nước vua, để đa dạng; (b) bỏ thế đã lệch (|s| > ~3000 cp-equivalent); (c) adjudicate thua khi |s| > ngưỡng; (d) **lặp lần 3 thì thua, hết nước đi thì thua** — nhãn kết quả rõ ràng, không có hòa; (e) lưu cả điểm search gốc **và** điểm qsearch/eval tĩnh nếu muốn thử cả hai loại target.
- **A**.

### 2.2 Học: `use_teacher` — `A:usi.cpp:808-984`
1. Với mỗi thế teacher: chạy **qsearch cửa sổ đầy** từ thế đó (`A:usi.cpp:278-302`), lần theo PV trong TT tới lá yên tĩnh, rồi lấy `eval = evaluate(leaf)` đổi về góc nhìn gốc (`A:usi.cpp:886-891`). Gradient được áp vào **các đặc trưng của lá**, không phải của gốc. Đây là cách học dọc theo đường quiescence; nó tránh được việc học thế "đang ăn dở".
2. Gradient (`A:usi.cpp:893-905`):
   ```
   evalWinRate    = σ(eval)          σ(x) = 1/(1+exp(-x/600))   (Ponanza dùng 600)
   teacherWinRate = σ(teacherEval)
   t = 1 nếu bên đi ở gốc thắng, 0 nếu thua, 0.5 nếu hòa
   L = 1/3                                  // "elmo と同様の配分"
   dsig = (1-L)*(evalWinRate - t) + L*(evalWinRate - teacherWinRate)
   dT = { rootColor==Black ? -dsig : dsig,          // thành phần board (có dấu theo màu)
          rootColor==leafColor ? -dsig : dsig }     // thành phần turn (có dấu theo lượt ở lá)
   ```
   Không nhân với σ′, vì đây đúng là gradient của cross-entropy theo logit; hằng số 1/600 được hấp thụ vào tốc độ học.
3. `incParam` (`A:evaluate.hpp:234-255`): cộng nguyên tử `dinc/FVScale` vào mọi KKP(list0[i]) và KPP cặp (i, j<i), góc nhìn trắng mang dấu ngược ở thành phần board.
4. Mỗi **iteration = 30 000 000 thế** (`NodesPerIteration`, `A:usi.cpp:709`). Đây là một minibatch khổng lồ; không có hệ số học suy giảm theo batch.
5. Cập nhật (`A:usi.cpp:657-668`): "gần như AdaGrad": `msGrad += g²`; `v += 30·g/√(msGrad+1e-6)`; thành phần turn dùng lr/8. `FVPenalty = 0.001/FVScale` được định nghĩa nhưng **không dùng**, tức là **không có regularization**.
6. Sau mỗi iteration: `sumMirror` → update → làm tròn về int16 (`copyEvalToInteger`) → xóa eval hash. Lưu file mỗi 1000 iteration. Hai buffer luân phiên với một luồng đọc riêng. Thứ tự file teacher được xáo (xáo theo từng bản ghi nằm ở `utils/shuffle_teacher`). Loss **không được tính** (biến `loss` bỏ trống).

**Vì sao hiệu quả:** target là hỗn hợp: tín hiệu dày (điểm search sâu) và tín hiệu không thiên lệch nhưng nhiễu (kết quả ván). Phần kết quả ván sửa các sai lệch hệ thống mà search nông không thấy, ví dụ thế "trông tốt nhưng thua". Đây chính là đóng góp nổi tiếng của elmo (xem §4).

**CLP:**
- Áp dụng nguyên si công thức gradient cho Texel HCE (Kijin) và sau này cho NNUE. Không có hòa nên t∈{0,1}.
- Học ở lá qsearch là **bắt buộc** khi tuning HCE từ thế self-play: thế trong self-play thường có quân đang bị ăn; nếu học thẳng eval của gốc thì nhiễu.
- Nên tính loss thật (để theo dõi và early-stop) và thêm L2.
- Batch 30M chỉ hợp lý với hàng tỉ thế; với vài chục triệu thế hãy dùng minibatch 16k–1M (§6).
- **A**.

### 2.3 Gem trong learner
- `go(pos, depth, move)` dạng nhẹ: không parse chuỗi khi phải search hàng triệu lần (`A:usi.cpp:216-231`).
- `Searcher` là đối tượng theo luồng (`USE_GLOBAL` bị tắt khi LEARN, `A:ifdef.hpp`): mỗi luồng có TT riêng, nên N search độc lập chạy song song không có tranh chấp. Kijin nên có "search context" độc lập để gen/learn chạy 10 luồng × 1 search, thay vì Lazy SMP.
- `extractPVFromTT` dừng khi lặp (`isDraw(20)` sau ply 6) và kiểm tra pseudo-legal ở mỗi bước (`A:usi.cpp:246-276`).
- `check_teacher`: kiểm tra dữ liệu có hỏng không bằng cách giải mã từng bản ghi (`A:usi.cpp:986-1022`). Chú thích nói "教師データがたまに壊れる" (dữ liệu teacher thỉnh thoảng bị hỏng): khi ghi nhiều luồng phải có checksum hoặc kiểm tra.

---

## 3. Search của Apery

### 3.1 Apery C++ (dựa trên Stockfish ~7–8) — `A:search.cpp`
| Kỹ thuật | Vị trí | Hằng số / hành vi |
|---|---|---|
| Lặp: draw/win/lose/superior/inferior | 756-764 | `isDraw(16)` chỉ quét 16 ply; ưu thế → `ScoreMateInMaxPly`, kém thế → `ScoreMatedInMaxPly` (trừ ply 2) |
| Mate distance pruning | 768-771 | chuẩn |
| TT cutoff kèm cập nhật stats | 791-808 | bonus d²+2d−2; phạt quiet TT move của ply trước d²+4d+1 |
| mate1ply trước static eval | 868-878 | lưu TT với BoundExact, depth = depth |
| Luôn gọi evaluate | 881 | để giữ chuỗi vi sai |
| Static eval sau null move | 892-895 | `−(ss−1)->staticEval + 2·Tempo` (Tempo=20) |
| Razoring | 900-911 | d<4, không có ttMove; margin {483,570,603,554}; d≤1 thì gọi qsearch luôn |
| Reverse futility | 913-921 | d<7, `eval − 75·d ≥ β`, eval < KnownWin |
| Null move | 923-956 | điều kiện `staticEval ≥ β − 35(d−6)` hoặc d≥13; `R = (823+67d)/256 + min((eval−β)/Pawn, 3)`; verify khi d≥12 |
| ProbCut | 958-964 | d≥5, `rβ = β+200`, depth d−4, chỉ nước ăn có SEE > rβ−staticEval |
| IID | 966-978 | d≥6, không có ttMove, (PV hoặc staticEval+256≥β); `d′ = 3d/4 − 2` |
| Singular extension | 994-1046 | d≥8; tte depth ≥ d−3; `rβ = tt − 2d`; search ở depth d/2 |
| Check extension | 1027-1032 | chỉ khi SEE≥0 và không bị move-count-prune |
| Move count pruning | 1355-1358 (init) | `FMC[0][d] = 2.4 + 0.773·d^1.8`; `FMC[1][d] = 2.9 + 1.045·(d+0.49)^1.8` |
| Prune theo countermove history | 1068-1072 | lmrDepth<3 và cả cmh/fmh/fmh2 < 0 |
| Futility ở nút cha | 1074-1078 | lmrDepth<7: `staticEval + 256 + 200·lmrDepth ≤ α` |
| SEE prune | 1080-1088 | quiet: `< −35·lmrDepth²`; tactical (d<7): `< −35·d²` |
| LMR | 1103-1137, 1333-1347 | `r = round(ln d · ln mc / 2)` (bỏ nếu < 0.8); PV: r−1; !improving & r≥2: +1; cutNode +2; `rHist = (hist+cmh+fmh+fmh2+fromTo − 8000)/20000`; nước ăn r−1 |
| Aspiration | 557-596 | từ depth 5, δ=18, `δ += δ/4 + 5`; fail-low thì β=(α+β)/2 |
| Lazy SMP | 529-533, 146-170 | helper bỏ depth theo bảng `HalfDensity` 20 hàng |
| Chọn luồng tốt nhất | 1430-1442 | `completedDepth >` **và** `score >` của luồng main |
| Ngẫu nhiên hóa | 98-117 | `Max_Random_Score_Diff`: chọn ngẫu nhiên trong các nước MultiPV cách nước tốt nhất ≤ diff, chỉ tới ply `Max_Random_Score_Diff_Ply` |

**qsearch** (`A:search.cpp:330-460`):
- TT depth: QChecks=0, NoChecks=−1; chỉ còn recapture khi depth ≤ −5 (`A:tt.hpp:32-34`, `A:movePicker.cpp:38-50`).
- **mate1ply ở mọi nút qsearch không bị chiếu.**
- futilityBase = best + 128; futility dùng `capturePieceScore(to)` + giá trị phong cấp; SEE≤0 cũng bị prune khi `futilityBase ≤ α`.
- evasionPrunable: bị chiếu, không phải nước ăn, bestScore không phải bị mate → prune nếu SEE<0.
- Nước thả quân chỉ xuất hiện trong qsearch như nước tránh chiếu (chú thích 「駒打ちは王手回避のみ」).

**History** (`A:thread.hpp:50-89`):
- `Stats::update`: bỏ qua nếu |s| ≥ 324; `t −= t·|s|/324` (CounterMove dùng /936); `t += 32·s`.
- `FromToStats[color][from + drop][to]`: kích thước `from` = 81 + PieceTypeNum, để **nước thả quân có "from" riêng theo loại quân**. Đây là **gem** cho CLP: chỉ số from của nước thả = 81 + loại (+ hướng).
- Ngoài ra có history[piece][to], counterMoves, counterMoveHistory 1/2/4 ply.

**MovePicker** (`A:movePicker.cpp`):
- TT → nước ăn tốt (SEE≥0, xếp theo MVV − LVA với `LVATable` riêng cho shogi) → killer 1/2 → countermove (chỉ khi ô đích trống) → quiet (tách hai pha sinh: nước đi trên bàn trước, **nước thả sau**, cùng chấm điểm bằng history) → nước ăn xấu.
- Ở depth < 3: chỉ sắp xếp các quiet có điểm > 0.

**CLP:**
- (A) mate1ply trong search và qsearch; check extension có SEE; thả quân trong qsearch chỉ khi tránh chiếu.
- (A) from-index riêng cho nước thả theo (loại, hướng) trong butterfly/from-to history.
- (B) hằng số razoring/futility của Apery tính theo Pawn=90; Kijin cần thang đo riêng và tune bằng SPRT.
- (A, lưu ý) **Move count pruning với nhánh 1000–2000**: công thức `2.4 + 0.773·d^1.8` (≈ 9 nước ở d=3) cực kỳ hung hãn khi có 1500 nước. Sinh thả quân sau, và sắp xếp quiet theo history thật tốt, là điều kiện tiên quyết. Nên tune FMC theo log(số nước) hoặc theo số nước đã có history > 0.
- (B) Bước nhảy `HalfDensity` cho helper của Lazy SMP thì Kijin đã có SMP; cách chọn luồng tốt nhất bằng vote của apery_rust (§3.2) tốt hơn.

### 3.2 apery_rust (port Stockfish ~12–13) — `R:thread.rs`, `R:search.rs`
- Reductions: `R[i] = 21.9·ln i`; `r = (R[d]·R[mc] + 534)/1024 + (!improving && r>904)` (`R:search.rs:246-264`). FMC = `(3 + d²)/(2 − improving)` (`R:search.rs:242-244`). `stat_bonus = 6d² + 229d − 215` (d≤14), còn lại 73.
- RFP d<9, 75·d. NMP: điều kiện `staticEval ≥ β − 20d − 22·imp + 168·ttPv + 177`; `R = min((eval−β)/205, 3) + d/3 + 4`; có verification theo `null_move_pruning_min_ply`.
- ProbCut: β+209−44·imp (raised: 176−49·imp); thử qsearch trước rồi mới search; tối đa 2+2·cutNode nước. In-check probcut β+409.
- IIR: PV, d≥6, không có ttMove → depth −2; cutNode d≥9 → −1.
- Singular d≥7: `sβ = tt − 2d`, depth (d−1)/2; double extension nếu < sβ−93 (tối đa 3); multicut.
- Extension khi chiếu: d>6 và |staticEval|>100.
- **Điểm riêng cho shogi** (`R:thread.rs:906-918`, chú thích "This process is not done by Stockfish"): futility ở nút cha chỉ prune khi thêm điều kiện tổng cont-history (1, 2, 4, 6/3) < 28255. Nghĩa là quiet có history rất tốt thì không bị futility prune. Với thả quân trong CLP (nhiều nước "yên tĩnh" nhưng chết người), điều kiện này **đáng thử: A/B**.
- qsearch: futilityBase +155; **`move_count > 2` → bỏ** các nước không chiếu ngoài 2 nước đầu (`R:thread.rs:1323-1326`); prune theo countermove trong qsearch; không kiểm tra lặp trong qsearch (vì chỉ có nước ăn, phong cấp và tránh chiếu: CLP cũng vậy, tay cờ luôn đổi).
- Butterfly history chỉ số bằng **16 bit thấp của Move** (`R:movepick.rs:30-49`), gravity /13365. LowPlyHistory ×6 cho ply<4. CaptureHistory [piece][to][captured].
- `value_draw = ±1` theo nodes (chống "blindness" ở thế lặp): CLP không có hòa, nhưng ý tưởng dùng cho các thế có điểm 0 đối xứng. **C**.
- Lazy SMP: `SKIP_SIZE`/`SKIP_PHASE` (`R:search.rs:266-267`). LMR ở gốc khác nhau giữa các luồng (`idx % 4 != 3`). **Chọn luồng bằng vote**: `votes[move] += (score − minScore + 14)·completedDepth`; điểm mate thì ưu tiên trực tiếp (`R:thread.rs:1819-1858`). **B** cho Kijin 4 luồng.

**Cải tiến của apery_rust so với C++:** search hiện đại hơn rất nhiều (ttPv, double extension, IIR, capture history, vote). Lượng giá **giữ nguyên** KPPT. Learner bị bỏ, generator được giữ và sửa (lưu score gốc, ngưỡng 4000). Book chuyển sang JSON với trọng số winrate². **Điểm lùi:** time management khi có byoyomi (§5).

### 3.3 TT — `A:tt.hpp`, `R:tt.rs`
- Entry 10 B (key16, move16, score16, eval16, genBound8, depth8); 3 entry mỗi cluster cộng 2 B padding = 32 B.
- Chỉ ghi đè khi: key khác, hoặc `depth > old − 4`, hoặc EXACT; move được giữ lại nếu lần save mới không có move.
- Chỉ số cluster là các bit thấp của khóa; key16 là các bit cao (`posKey >> 48`).
- Rust: thay thế theo "relative age" kiểu Stockfish.

**Zobrist cộng cho tay cờ** (`A:position.cpp:356-357, 412`): `handKey += zobHand(hp, us)` khi ăn, `−=` khi thả. Khóa tay cờ = Σ count·Z, nên số lượng nào cũng hash được chỉ bằng một phép cộng. Lượt đi nằm ở bit thấp (`boardKey ^= zobTurn`), nên `keyExcludeTurn` có sẵn. **Gem A** cho CLP (tay cờ + quân dự bị).

**CLP:** mã hóa nước đi:
- from 7 bit (81 ô + 7 loại thả T/S/K/X/L/P/B = 88) + to 7 bit + hướng/rotate_after 2 bit = 16 bit;
- cộng **1 bit single/team** (§6.1 và §6.2 đều có thể đi từ chồng size ≥ 2) = 17 bit;
- xoay tại chỗ = from==to cộng rotate_after ∈ {1, 3}.
Lưu TT bằng 32 bit, hoặc dùng 16 bit cộng xác minh pseudo-legal. Chỉ số history dùng (from, to, hướng) làm 16 bit; bỏ bit team, hoặc dùng mảng [2]. **A**.

### 3.4 Lặp ván và superior/inferior — `A:position.cpp:1837-1872`, `A:hand.hpp`, `R:position.rs:1480-1521`
- Chỉ so các thế cách 4, 6, … ply, tối đa 16 ply (hoặc `pliesFromNull`).
- Cùng khóa → bên đang chiếu liên tục thua (`continuousCheck`). Cùng bàn cờ nhưng tay cờ của bên đi ⊇ trước đó → Superior (trả về +MateInMaxPly); ⊆ → Inferior.
- So tay cờ ⊇ chỉ cần một phép trừ: `((a − b) & BorrowMask) == 0`, vì giữa các trường đếm có chừa 1 bit trống (`A:hand.hpp`).

**CLP (rule §8.2):**
- **Bên tạo ra lần xuất hiện thứ 3 (count ≥ 3) thua ngay**, và luật này xét **trước cả chiếu hết**.
- Search phải đếm số lần xuất hiện qua lịch sử ván cộng đường đi trong cây. Nước tạo ra count ≥ 3 → `matedIn` cho bên vừa đi, **kể cả khi nước đó chiếu hết**: kiểm tra lặp trước khi trả mate, và kiểm tra cả trong mate1ply.
- Cách "bi quan" (khuyên dùng, giống Apery coi lần lặp đầu tiên là kết quả): lần lặp **đầu tiên trong cây** (count = 2 tính cả cây) coi như thua cho bên vừa đi. Như vậy engine không dựa vào việc đối thủ lặp tiếp. Kiểm chứng bằng SPRT so với cách "đếm đúng 3".
- Gem chiến thuật: khi đang thua, ép đối thủ vào tình thế mà mọi nước giữ lợi thế đều tạo lặp lần 3.
- Khóa lặp gồm cả Reserve, Prisoners và lượt đi. Superior/inferior phải so **Prisoners** (Reserve chỉ còn trong prelude), cùng bàn cờ **kể cả thứ tự chồng và hướng**.
- **B**: lợi ở các thế lặp vòng quanh; rẻ. Riêng kiểm tra "lặp trước mate" là **A** (đúng luật).

### 3.5 SEE — `A:position.cpp:648-725`, `R:position.rs:1294+`
- Dùng `capturePieceScore` (= 2× giá trị, vì quân bị ăn rời bàn **và** vào tay). Tính phong cấp: `+promotePieceScore`. Nếu vua là attacker cuối và đối phương vẫn còn attacker thì thêm `CaptureKingScore`. Có `asymmThreshold`.
- `seeSign`: nếu giá trị quân ăn ≤ giá trị quân bị ăn thì trả 1 ngay (đường tắt).
- Thả quân: swapList[0]=0, quân bị đe dọa là quân vừa thả.

**CLP:**
- Giá trị ăn = Σ(giá trị trên bàn + giá trị tù binh) của **mọi quân trong chồng địch**.
- Sau khi ăn, ô đích chứa đúng **ô/chồng của bên ăn**. Nếu đi cả Đội tới ăn thì "quân bị ăn lại" là cả Đội. Chuỗi SEE vẫn tuyến tính, nhưng giá trị "quân đang đứng ở ô" là cả chồng.
- **Quân lộ ra theo chiều đứng:** attacker đi lẻ khỏi một chồng (§6.1) làm lộ quân bên dưới. Quân đó có thể là attacker mới vào ô đích, hoặc mở ra một tia trượt. SEE phải coi "ô nguồn còn quân" như x-ray.
- Lựa chọn attacker: đi lẻ quân đỉnh (giá trị nhỏ) hay đi cả Đội (giá trị lớn, nhưng để lại ô trống). Giá trị nhỏ nhất thường là đi lẻ.
- **A**.

### 3.6 mate1ply — `A:position.cpp:831-1562`
- Thả trước, theo thứ tự trội:
  - rook thả kề hàng/cột vua (chỉ chiếu tiếp xúc; chiếu xa để cho mate 3 nước). Nếu có rook trong tay thì **bỏ hẳn lance** (`else if`: rook không mate thì lance cũng không);
  - bishop thả chéo kề;
  - gold: nếu có rook thì bỏ ô "đuôi" (尻金);
  - silver: nếu có gold thì chỉ xét chéo sau; nếu có thêm bishop thì bỏ hẳn;
  - knight: không cần được bảo vệ;
  - pawn không xét (luật cấm mate bằng thả tốt).
- Điều kiện mỗi ô: có quân mình bảo vệ ô thả (`attackersToIsAny(US, to)`), `!canKingEscape` (vua không chạy được, xét cả tầm tấn công của quân vừa thả), `!canPieceCapture` (quân khác không ăn được, có xét quân bị ghim qua `dcBB_betweenIsThem`).
- Sau đó là nước đi trên bàn (dragon, horse, …) với xử lý chiếu mở, và kiểm tra quân bị ghim.

**CLP:**
- Thả tự do với **mọi hướng** (T, S, K, X, B; L và P chỉ có một hướng). Thứ tự trội phải tính lại theo tập tầm tấn công của từng (loại, hướng). Cách làm: tạo trước bảng "(A, hA) trội (B, hB)" nếu attack(A, hA) ⊇ attack(B, hB) **xét trong vùng 3×3 quanh vua**. Ví dụ L ⊇ X theo mọi hướng của X; T(h) ⊇ B(h).
- K (Kị) nhảy xa 2 ô, nên chiếu bằng K không cần được bảo vệ, giống knight.
- Được thả lên chồng của chính mình. Quân thả trở thành đỉnh nên tầm tấn công là của nó; ô đó vẫn được các quân khác bảo vệ như bình thường.
- **Vương không đi vào chồng và không có quân nào chồng lên Vương**, nhưng Vương có thể ăn một chồng địch (cả chồng vào tù binh).
- Không có luật cấm mate bằng thả Binh, nên xét mọi loại quân.
- **Lặp lần 3 xét trước mate**: nước mate mà tạo ra count ≥ 3 thì là nước thua.
- Hết nước (PAT) cũng thua, nên mate1ply chỉ tìm chiếu hết; PAT 1 nước để cho search.
- **A**: lợi lớn ở qsearch; công sức trung bình. Phải kiểm chứng bằng perft và so với trọng tài.

### 3.7 Book
- C++ (`A:book.cpp`): khóa Zobrist riêng, **cố định seed** (độc lập với TT); file đã sắp xếp, tìm nhị phân trên đĩa; entry {key, move16, count, score}. Chỉ ghi **nước của bên thắng**; xác suất chọn ∝ count; lọc `Min_Book_Score` (−180); độ sâu book ngẫu nhiên trong [Min_Book_Ply, Max_Book_Ply]. Tùy chọn `MAKE_SEARCHED_BOOK` chấm điểm từng nước bằng search 1 s.
- Rust (`R:book.rs`): JSON {sfen: {move: {value, win, lose}}}; trọng số **winrate²**.

**CLP:** book cho prelude (giai đoạn thả quân dự bị) có thể rất có ích, vì không gian khai cuộc hẹp hơn giữa ván. Xây từ self-play bằng winrate², đếm tối thiểu N ván. **C/B** (sau khi có eval tốt).

---

## 4. Phương pháp elmo ("elmo式")

**Nội dung (tổng hợp từ Apery và [nhớ] về YaneuraOu learner):**
- elmo (Takizawa Makoto) vô địch WCSC27 (5/2017), dùng search của YaneuraOu và lượng giá KPPT cùng định dạng Apery.
- Đóng góp chính: thay vì chỉ hồi quy điểm lượng giá nông theo điểm search sâu (bootstrapping kiểu Ponanza/Apery 2016), elmo **trộn thêm kết quả ván thật** vào hàm mục tiêu:
  ```
  p = σ(shallow)   (thường là eval ở lá qsearch)
  q = σ(deep)      (điểm search sâu của teacher)
  t = kết quả ván (1 thắng / 0 thua / 0.5 hòa)
  grad = λ·(p − q) + (1 − λ)·(p − t)
  ```
  Đây là gradient (theo logit) của loss `λ·CE(q, p) + (1−λ)·CE(t, p)`.
- **λ = 0.33** [nhớ: hằng `ELMO_LAMBDA 0.33` trong YaneuraOu]. Giá trị này **khớp đúng** với `L = 1/3` trong Apery, và chú thích của Apery khẳng định phân bổ là "giống elmo". Theo cài đặt này, kết quả ván chiếm trọng số 2/3.
- [nhớ] YaneuraOu sau đó có thêm `lambda_limit` (mặc định 32000) và `lambda2`: khi |deep| vượt ngưỡng thì dùng λ khác. Có thêm `winning_probability_coefficient` (1/600 với thang shogi).
- [nhớ] gensfen của YaneuraOu thời elmo: search depth khoảng 6–8 khi sinh; `random_move_count` khoảng 5 nước ngẫu nhiên trong ply 1–24; `eval_limit` 3000 (adjudicate); `write_minply` 16; `write_maxply` 400; khử trùng lặp thế bằng hash. Learn: batch khoảng 1M, `eta` cỡ 1 với AdaGrad, `mirror_percentage`, newbob decay.
- [nhớ] Dữ liệu của elmo ở quy mô **hàng tỉ thế** (khoảng 5×10⁹) sinh trên máy nhiều lõi. Con số chính xác chưa kiểm chứng được.

**Vì sao hiệu quả:**
1. Điểm search nông hay sai có hệ thống (horizon, an toàn vua dài hạn); kết quả ván không thiên lệch nên kéo các lỗi đó về đúng hướng.
2. Điểm search sâu giảm phương sai so với nhãn kết quả thuần túy (vốn nhiễu, nhất là ở đầu ván).
3. Cả hai cùng thang σ, nên trộn tuyến tính là tự nhiên.

**CLP:**
- Không có hòa nên t sạch; luật lặp và stalemate đều cho kết quả thắng/thua quyết định. Kết quả ván vì vậy càng giàu thông tin. Có thể thử λ thấp hơn (0.25–0.5); chọn bằng SPRT.
- Với các thế đầu ván, kết quả rất nhiễu; có thể cho λ tăng theo khoảng cách tới cuối ván (λ cao ở đầu ván). **B**: thí nghiệm.
- **A** cho Kijin.

---

## 5. Quản lý thời gian

### Apery C++ — `A:timeManager.cpp`, `A:search.cpp:640-666`, các tùy chọn ở `A:usi.cpp:100-124`
- Kiểu Stockfish 7: `moveImportance(ply) = (1 + e^((ply − 58.4)/7.64))^(−0.183)`; MoveHorizon 50; MaxRatio 7.09; StealRatio 0.35.
- Thử mọi giả định movesToGo từ 1 tới horizon, lấy min. `Draw_Ply` giới hạn horizon (dùng hết thời gian trước mốc hòa).
- **Slow_Mover theo giai đoạn**: ply <10 → 10; <16 → 20; <20 → 40; <30 → 40; <40 → 40; còn lại 89. Nghĩa là khai cuộc đi rất nhanh.
- Move_Overhead 30, Minimum_Thinking_Time 20, Byoyomi_Margin 500, Time_Margin 4500. Có ponder thì optimum ×1.25.
- **Byoyomi**: khi ply ≥ 20, nếu optimum/max < byoyomi thì nâng lên `min(time, byoyomi)`, rồi **cộng thêm byoyomi** vào cả hai. Tức là dùng thời gian còn lại cộng toàn bộ byoyomi. Trước ply 20 thì chỉ dùng phần tính từ thời gian còn lại.
- Điều kiện dừng: `elapsed > optimum·(1 + bestMoveChanges)·improvingFactor/628`, với `improvingFactor = clamp(357 + 119·failedLow − 6·(best − prevScore), 229, 715)`; bestMoveChanges ×0.505 mỗi iteration.
- easyMove: PV ổn định 6 lần, bestMoveChanges < 0.03, elapsed > optimum·5/42. Chỉ có một nước hợp lệ → dừng ngay. `checkTime` gọi mỗi 4096 node, dừng tại maximum − 10 ms.

### apery_rust — `R:timeman.rs`, `R:thread.rs:283-322`
- opt: movesToGo 50, overhead 10; `opt = min((0.8 + ply/128)/50, 0.8·time/timeLeft)·timeLeft`; `max = min(0.8·time − 10, 6.3·opt)`.
- Dừng kiểu SF12: `fallingEval = clamp((318 + 6Δprev + 6Δiter)/825, 0.5, 1.5)`; timeReduction 1.92 nếu best move không đổi trong 9 depth, ngược lại 0.95; `reduction = (1.47 + prevTR)/(2.32·TR)`; `instability = 1.073 + max(1, 2.25 − 9.9/d)·ΣBMC/threads`. Chỉ một nước hợp lệ → ≤ 500 ms.
- **Lùi bước**: `byoyomi` được map thành movetime = byoyomi − 500, và `use_time_management()` = false (`R:usi.rs:56-63`, `R:search.rs:63-67`). Bank time bị bỏ qua hoàn toàn.

**CLP (điều kiện 6 s + 0.4 s byoyomi, 150 ms, 1 s):**
- (A) Lấy mô hình Apery C++: thời gian còn lại cộng byoyomi, với các hệ số dừng kiểu SF12. Với byoyomi 0.4 s, phải giữ margin nhỏ (khoảng 30–60 ms, không phải 500) và **luôn dùng ≥ 85–90% byoyomi** khi bank đã hết.
- (B) Slow_Mover theo ply: prelude/khai cuộc đi nhanh hơn và để dành bank cho trung cuộc; tune bằng SPRT.
- (A) Chỉ một nước hợp lệ → dừng ngay (≤ vài ms). Ở CLP chuyện này hiếm, nhưng xảy ra khi bị chiếu.

---

## 6. Đề xuất cụ thể: Kijin học HCE / KPP-like từ self-play (10 luồng CPU + GTX 1060)

### 6.1 Đặc trưng theo ba nấc
- **Nấc 1 — Texel/elmo cho HCE hiện có** (khoảng 1–3k tham số). Gồm: vật chất bàn/tay (giá trị biên theo thứ tự quân thứ k trong tay — mã hóa tích lũy giống Apery), PST theo (loại, hướng) với chia sẻ gương, mobility, king-zone danger, các hạng chồng quân (bonus/penalty theo độ cao và loại quân bị đè), và tempo theo lượt (thành phần "turn" của KPPT).
- **Nấc 2 — "KP-lite" tuyến tính**: KKP-style `W[ownK][f]` và `W[oppK][f]` (f = (loại, màu, hướng, ô, top/under) hoặc một ô tay tích lũy), cộng **PP thưa** chỉ cho các cặp trong vùng 5×5 quanh mỗi vua, hoặc chỉ cặp (quân tấn công, quân phòng thủ) theo **độ lệch tương đối**. Khoảng 0.5–3M tham số, tính vi sai theo mô hình §1.3.
- **Nấc 3 — NNUE HalfKP-like.** Cùng đặc trưng như nấc 2, đây là con đường đã có của Ryuugin-style. Kijin để sau.

### 6.2 Dữ liệu
- Self-play bằng Kijin:
  - 10 luồng × 1 search độc lập mỗi luồng (không SMP), Hash 64–128 MB mỗi luồng;
  - **giới hạn theo node** (5k–20k node/nước) thay vì depth, cho ổn định với nhánh 1000–2000;
  - khai cuộc: prelude ngẫu nhiên có trọng số, cộng 4–8 nước ngẫu nhiên (thiên về nước vua và thả quân với hướng ngẫu nhiên) trong 24 ply đầu, hoặc `Max_Random_Score_Diff` khoảng 50–100 cp với MultiPV 4 trong 20 ply đầu;
  - adjudicate thua khi |s| > 3000 trong 4 ply liên tiếp; tối đa 400 ply; lặp lần 3 / stalemate theo luật thật.
- Ghi lại: thế cờ (định dạng nén), điểm search gốc, nước tốt nhất, ply, kết quả. Lọc: bỏ ply < 8 (hoặc giữ nhưng giảm trọng số), bỏ thế bị chiếu, bỏ thế có nước tốt nhất là nước ăn (hoặc thay bằng lá qsearch như Apery), khử trùng lặp bằng hash.
- **Kích thước:**
  - Nấc 1: 5–20M thế là đủ (tham số ít; ~3k tham số cần > 1M thế).
  - Nấc 2: 100–500M thế.
  - Ước tính throughput: nếu Kijin đạt khoảng 300k nps/luồng → 3M nps tổng; với 10k node/nước → khoảng 300 thế/s ≈ 1M thế/giờ ≈ 25M/ngày. Nấc 1 cần chưa tới một ngày; nấc 2 cần 1–3 tuần, hoặc dùng mức node thấp hơn (3k) cho các thế giữa ván.

### 6.3 Loss và target
- `L = λ·CE(σ(s_teacher/K), σ(e/K)) + (1−λ)·CE(t, σ(e/K))`, với t∈{0,1}.
- `e` = eval **tại lá qsearch** của thế teacher (làm như Apery: tính lá ở bước tiền xử lý trên CPU, lưu đặc trưng của lá). Như vậy GPU chỉ cần một lượng giá tuyến tính hoặc thưa.
- **K**: fit trước bằng Texel. Cố định eval hiện tại, tìm K tối thiểu hóa CE(t, σ(e/K)) bằng golden-section; Apery dùng 600 với Pawn=90 (tức ≈ 6.7 pawn). Giữ K cố định trong suốt quá trình học.
- **λ**: bắt đầu 0.5 (theo elmo/Apery là 0.33). Thử {0.25, 0.33, 0.5, 0.75} và chọn bằng SPRT (theo ryuugin-gate). Tùy chọn: λ cao hơn ở 30% đầu ván.

### 6.4 Tối ưu
- **Nấc 1 (CPU là đủ, 10 luồng):** Adam (lr 1e-3 trên tham số chuẩn hóa theo pawn) hoặc AdaGrad kiểu Apery; batch 16k–64k; L2 1e-5 hướng về giá trị khởi tạo (không phải về 0); 20–50 epoch hoặc dừng sớm theo loss của 5% validation. Mỗi epoch: tính lại lá qsearch khi tham số đã đổi nhiều (mỗi 5 epoch), vì lá phụ thuộc eval — đúng như Apery chạy qsearch lại trong mỗi iteration.
- **Nấc 2 (GPU GTX 1060 6 GB, PyTorch EmbeddingBag/sparse):** 1–3M tham số fp32 vừa thoải mái; Adam lr 1e-3 → cosine về 1e-5; batch 16k; weight decay 1e-6 (trọng số dày) và L1 nhỏ cho PP thưa; mỗi thế học với **gương trái–phải** ở xác suất 50% (hoặc gộp trọng số như sumMirror). Factorizer: P chung + KP + PP, gộp lại khi xuất. Khoảng 10–20 epoch trên 200M thế. Thông lượng GPU dự kiến 0.5–2M thế/s với đặc trưng thưa, nên mỗi epoch vài phút; nút cổ chai là sinh dữ liệu.
- Lượng tử hóa: làm tròn về int16 với FVScale 32 như Apery (hoặc theo thang của Kijin), sau đó kiểm tra parity giữa Python và C++.

### 6.5 Vòng lặp và số lần lặp
1. Gen0: 10–20M thế bằng HCE hiện tại → học nấc 1 → SPRT với bản cũ.
2. Gen1–3: sinh lại dữ liệu bằng eval mới (mỗi gen 20–50M; trộn 50% dữ liệu gen trước) → học tiếp (warm start) → SPRT. Thường 3–5 thế hệ thì bão hòa.
3. Khi nấc 1 bão hòa, chuyển sang nấc 2 với 100–300M thế tích lũy từ các gen tốt nhất.

### 6.6 Kiểm soát
- Theo dõi CE trên validation tách theo giai đoạn ván.
- Kiểm tra parity giữa eval học được (Python) và eval của engine trên 10k thế.
- **Luôn SPRT** mỗi gen (mục tiêu cuối là thắng Homei, nhưng mỗi bước chỉ cần chứng minh tốt hơn bản trước).
- Kiểm tra dữ liệu hỏng (`check_teacher`).

---

## 7. Gem nhỏ (gom lại)
1. Mã hóa tay cờ tích lũy (`f_hand_X + i`): học được giá trị biên của quân thứ k; tổng số quân trong danh sách cố định. (A)
2. Zobrist cộng cho số lượng trong tay; bit lượt ở bit 0 để có `keyExcludeTurn`. (A)
3. So tay cờ ⊇ bằng một phép trừ và BorrowMask. (B)
4. Giá trị ăn = 2× giá trị quân; với CLP là cả chồng. Dùng chung cho SEE, futility, xếp MVV. (A)
5. `from` của nước thả = 81 + loại (+ hướng) trong butterfly history. (A)
6. Static eval sau null move = −prev + 2·Tempo, không tính lại. (B)
7. Luôn gọi evaluate ở mọi nút để không gãy chuỗi vi sai. (A, khi lên KP/NNUE)
8. Eval hash dùng XOR-key, không cần khóa. (B)
9. Search context theo luồng cho gen/learn (USE_GLOBAL off). (A)
10. Teacher: bỏ gốc có |score| > 4000 ngay từ depth 4. (A)
11. qsearch chỉ thử 2 nước không chiếu đầu tiên sau futility (`R:thread.rs:1323`). (B: test)
12. Không kiểm tra lặp trong qsearch (chỉ có nước ăn, tránh chiếu); tay cờ đổi nên không lặp được. (A)
13. Futility ở nút cha không prune nước có cont-history rất cao (`R:thread.rs:906-918`). (B)
14. Book chọn với trọng số winrate², chỉ ghi nước của bên thắng. (C)
15. Vote chọn luồng: `(score − min + 14)·depth`. (B)
16. Thứ tự trội trong mate1ply (rook ⊇ lance, gold trừ ô đuôi khi có rook, …): bỏ việc thử các nước bị trội. (A, dựng lại bảng trội theo (loại, hướng) cho CLP)
17. Xóa TT/eval hash khi chế độ lượng giá đổi (inaniwa) hoặc sau cập nhật trọng số. (A khi học online)
18. `Max_Random_Score_Diff` (chọn ngẫu nhiên trong các nước gần tốt nhất, giới hạn theo ply) cho self-play đa dạng. (A cho gen)
19. Inaniwa / BishopInDanger / nhập vương: các mẹo dành riêng cho shogi hoặc cho người chơi, không dùng cho CLP. (C)
