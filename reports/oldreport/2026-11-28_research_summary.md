# Báo cáo tổng hợp nghiên cứu engine cờ — tinh túy áp dụng cho Kijin

- **Ngày:** 2026-11-28 → 29 · **Nguồn:** 8 báo cáo chi tiết trong `reports/research/` (tổng ≈ 3 640 dòng, có `file:dòng`, hằng số chính xác, cách thích ứng CLP, ưu tiên A/B/C):

| Báo cáo | Engine | Trọng tâm |
| :--- | :--- | :--- |
| [yaneuraou_search.md](research/yaneuraou_search.md) | YaneuraOu | Search, MovePicker, history, TT, thời gian, SMP — 30 mục checklist |
| [yaneuraou_eval_learn.md](research/yaneuraou_eval_learn.md) | YaneuraOu (+Apery, python-dlshogi2) | HCE Lv1→Lv9, NNUE, elmo loss, sách khai cuộc, mate1ply, df-pn |
| [stockfish_search.md](research/stockfish_search.md) | Stockfish | search.cpp đầy đủ, correction/continuation history, singular, quy trình SPRT/SPSA |
| [nnue_training.md](research/nnue_training.md) | nnue-pytorch + SF NNUE | Huấn luyện, lượng tử hóa, cập nhật tăng dần, phản biện thiết kế NNUE của Kijin |
| [fairy_stockfish_drops.md](research/fairy_stockfish_drops.md) | Fairy-Stockfish | Biến thể có thả quân, giá trị quân trong tay, luật lặp-thua trong search |
| [apery_elmo.md](research/apery_elmo.md) | Apery, apery_rust (elmo qua Apery) | KPP/KKP, sinh dữ liệu teacher, elmo loss, SEE ×2 |
| [gikou_bonanza.md](research/gikou_bonanza.md) | Gikou, Bonanza | mate1ply/mate3 rẻ, lọc root, an toàn Vương, phương pháp Bonanza |
| [pikafish_dlshogi.md](research/pikafish_dlshogi.md) | Pikafish, dlshogi | Cách chuyển Stockfish sang cờ khác hẳn; policy/value, trộn nhãn |

> **Lưu ý độ tin cậy:** mọi con số Elo trong các báo cáo là **ước lượng** của người đọc (từ cờ vua/shogi), chưa đo trên Kijin. Một số tham số có nhãn **[mem]/[nhớ]** là nhớ lại, chưa đối chiếu nguồn. Thư mục `elmo-main` trong bộ tham khảo **không phải** mã elmo (là một web app); bản YaneuraOu trong bộ tham khảo **đã gỡ** `learn/` (gensfen/learner) — phần học được dựng lại từ Apery và python-dlshogi2.

---

## 1. Bài học lớn nhất (cách Pikafish thắng: giữ khung Stockfish, sửa đúng chỗ luật khác)

Pikafish giữ gần như nguyên search của Stockfish, **chỉ** (a) bỏ phần riêng của cờ vua, (b) đưa luật kết thúc ván riêng (chiếu dai, đuổi dai) vào **mọi nút search**, (c) tinh chỉnh lại **toàn bộ** hằng số bằng fishtest/SPSA, (d) thiết kế lại đặc trưng NNUE cho bàn cờ của mình, và (e) sức mạnh chủ yếu đến từ **dữ liệu**. Kijin đi đúng con đường đó: lõi luật riêng đã đúng 100%, giờ là ghép **search YaneuraOu/Stockfish hiện đại** + sửa đúng các điểm CLP khác shogi:

| Điểm CLP khác | Hệ quả bắt buộc khi port |
| :--- | :--- |
| 1 000–2 000 nước (thả × 4 hướng) | Không chép `r -= moveCount*65` của YaneuraOu (triệt tiêu LMR) → chặn `min(moveCount, 48)`; bảng reduction / `MAX_MOVES` ≥ 4 096; sinh thả quân **lười** + partial sort |
| Ăn quân = ăn **cả chồng** | MVV/SEE dùng tổng giá trị chồng; trao đổi tính **×2** (quân vào tay mình — Apery/Gikou); SEE phải lộ quân dưới chồng, x-ray của Xa chỉ theo hướng |
| Quân xoay được | History/continuation index phải gồm **hướng** (Fairy gộp loại quân là điểm yếu cần tránh); nước xoay tại chỗ có thể **chiếu** → phải sinh trong mate1 |
| Lặp lần 3: bên tạo lặp **thua**, xét **trước** chiếu hết; hòa chỉ khi mọi nước đều lặp (Điều 5 — trọng tài GUI có, `rule.md` chưa ghi) | Kiểm tra lặp trong make-move (Pikafish dùng bloom filter 16 KB; YaneuraOu chỉ nhìn ≤16 ply vì xa hơn mất ~40 Elo); không lưu điểm phụ thuộc đường đi vào TT như mate thường (lỗi của Fairy); không reset cửa sổ lặp khi ăn quân (quân quay lại bằng thả) |
| Không có hòa tự nhiên | SPRT với biên rộng hơn fishtest ([0, 5] hoặc [0, 10]) là đủ; WDL sigmoid offset 0 |
| Bàn cờ **đối xứng D4** sau tiền trận (xoay 4 góc × lật, đổi hướng quân tương ứng) | ×8 dữ liệu huấn luyện, chuẩn hóa thế để loại trùng, 15 king bucket không mất thông tin — **cần perft kiểm chứng trên thế đã biến đổi trước khi dùng** |
| Tiền trận 4 ply cố định | Sách khai cuộc prelude (72×72) search sẵn |

---

## 2. Lộ trình theo 4 mốc của người dùng

Nguyên tắc: **mỗi mục = 1 thay đổi + 1 SPRT**, giữ khi đạt. Theo nhắc nhở của người dùng: Homei v4-4/v4-5 đạt sức mạnh **không cần NNUE**, chỉ với phương pháp YaneuraOu → mốc 1–3 dựa vào search + HCE; NNUE dành cho mốc 4.

### Mốc 1 — vượt Homei v3-2 *(hiện: 99–101, trên bàn cờ còn thua)*
Lý do thua hiện tại: **bị chiếu hết bằng thả quân** (cả 8 ván thua v1 đều là chiếu hết ở nước 50–80). Gói "an toàn trước thả quân" (Gikou/Bonanza/YaneuraOu):
1. **mate1ply rẻ** (Bonanza trước: chỉ thử thả sát Vương ở ô bên tấn công đã khống chế + thả Kị + nước đi chiếu sát; sau đó bảng cover 8 ô của Gikou + quan hệ trội giữa quân trong tay). Gồm thả Binh (CLP không cấm), thả lên Đội mình, **xoay tại chỗ chiếu**. Gọi ở main search **và** qsearch, chỉ khi TT miss, lưu TT depth+6. *(YaneuraOu đo +35 Elo ở shogi)*
2. **Lọc root bằng qsearch** (Bonanza): xóa nước dẫn tới bị mate nếu còn nước khác.
3. **Null-move mate threat**: nếu bỏ lượt mà bị mate → tắt LMR/LMP/futility ở nút đó.
4. **Không prune khi best vẫn là bị mate**; check extension chỉ khi SEE ≥ 0; giới hạn extension theo `ply > 2·depth`.
5. **SEE đúng cho chồng và thả quân** (nền cho mọi pruning).
6. **Continuation history** (ply −1, −2, −3/−4, −6; piece gồm hướng) + **capture history**, rồi thử bỏ killer. *(lớn nhất: ước +40–80)*
7. **HCE**: thưởng tay theo từng loại (Fairy: bước/nhảy +70/+20, trượt +35/+10; Binh trong tay ≈ 2,6× Binh trên bàn, Long ≈ 1,07×) thay cho ×1,12 đồng đều; an toàn Vương 8 ô × (tấn công 0..3, phòng thủ 0..3) × quân trên ô × loại quân trong tay đối phương (Gikou); số ô thả chiếu hiệu quả của đối phương; ô thả an toàn ở nửa sân địch (Fairy +10).
8. **Fit thang sigmoid K** trên 669 988 thế gen0 (Texel), rồi tune HCE bằng **elmo loss** `(1−λ)(σ(e)−t) + λ(σ(e)−σ(teacher))` với λ ≈ 1/3–1/2, nhãn/gradient ở **lá qsearch PV** (Apery/YaneuraOu).

### Mốc 2 — vượt Homei v4-1
9. **Gói pruning nông đầy đủ** (YaneuraOu §13 / Stockfish): LMP `(3+d²)/(2−improving)`, history pruning, futility theo lmrDepth + history, SEE pruning cho quiet và capture.
10. **LMR đầy đủ** đơn vị 1/1024 ply (~15 thành phần: statScore, cutNode, ttPv, cutoffCnt, doDeeper/doShallower) — có chặn moveCount.
11. **Correction history** (khóa theo Binh, T/S/K/X, phi-Binh từng bên, **khóa tay** cho CLP, continuation 2/4/6). *(ước +30–80 với eval tay)*
12. **Singular / double / negative extension + multi-cut**; sau đó SPRT bỏ check extension.
13. **TT**: cụm 3 ô, thay thế `depth − 8·age`, bit pv, ghi eval sớm; mate lưu depth+6; kiểm tra lại cutoff ở depth ≥ 7 (quan trọng với luật lặp-thua).
14. **Qsearch kiểu YaneuraOu** (futilityBase, `moveCount > 2`, SEE −74, trộn fail-high).
15. **Lặp trong search đúng chuẩn**: bloom filter (Pikafish), thế trùng bàn nhưng tay ⊇ → ±VALUE_SUPERIOR (YaneuraOu/Apery).
16. **Quản lý thời gian** cho 6 s + 0.4 s: fallingEval, instability, bestMoveEffort, đẩy dùng hết byoyomi; 1 nước hợp lệ → trả nhanh. Lazy SMP chia sẻ continuation/correction history, bỏ phiếu best thread `score − min + 14`.

### Mốc 3 — vượt Homei v4-4
17. **mate3 kiểu Gikou** (chỉ chiếu không chặn được; gọi ở nút non-root và cuối qsearch; cờ `skip_mate3` trong TT); df-pn ở root/khi rảnh (df-pn trong CLP: ép bên phòng thủ tạo lặp lần 3 cũng là thắng).
18. **ProbCut** + small ProbCut; aspiration kiểu mới (delta theo averageScore/độ dao động); IIR.
19. **HCE Lv1→Lv9 của YaneuraOu** (mỗi bậc có Elo đo được ở shogi): kiểm soát ô theo khoảng cách tới Vương, giảm dần khi nhiều quân cùng kiểm soát, quân được bảo vệ / bị tấn công, vòng 8 ô quanh Vương, bảng vị trí Vương, trọng số theo hướng; pha ván bằng mô hình "tiến độ" logistic.
20. **Tune lớn**: elmo loss trên 5–20 M thế self-play (Adam lr 1e-3, batch 16–64 k, L2 1e-5, tính lại lá qsearch mỗi 5 epoch), **×8 bằng đối xứng D4**; **SPSA** toàn bộ hằng số search (30–60 k ván/lô, trong khung giờ).
21. **Sách khai cuộc**: prelude 72×72 + nhánh sớm, chọn nước có điểm ≥ max(best − diff, ngưỡng theo màu); sách chống Homei từ các ván đã đánh.

### Mốc 4 — Homei v4-6_nnue (+ điều kiện thắng 400/500 × 3 mức)
22. **NNUE theo thiết kế đã sửa** (`research/nnue_training.md`): 15 king bucket theo D4, quân đỉnh (loại × hướng × ô), quân ngay dưới đỉnh **có hướng**, số quân bị chôn (đếm), tay dạng nhiệt kế (Binh tới 18), FT 256×2 → 16 → 32 → 1, 8 layer stack theo vật chất; int16/int8 AVX2; cập nhật tăng dần theo ô, refresh bằng Finny cache khi > 48 thay đổi.
23. **Dữ liệu**: bản ghi nhị phân 64 byte có **nước tốt nhất** (để lọc thế bắt quân/bị chiếu), gen1 30–50 M thế, sau đó 60–100 M/thế hệ (≤ 32 GB), λ 1.0 → 0.75; GTX 1060 ước 150–400 k thế/s.
24. Trộn nhãn kiểu dlshogi (2/3 kết quả + 1/3 eval→winrate); thế từ trận Kijin–Homei (nhãn Kijin) vào dữ liệu.

---

## 3. "Viên ngọc nhỏ" đáng giữ (chọn lọc từ các báo cáo)
- Nước chiếu trong MovePicker được thưởng +16 384 nếu SEE ≥ −75; bad capture xếp **sau** quiet (thử xếp trước mất ~25 Elo ở shogi) — YaneuraOu.
- Ở 4 luồng: luồng lẻ NMP khác R; history chia sẻ — YaneuraOu.
- Kẹp eval tĩnh ±31 753 khi sinh dữ liệu (tránh search depth cố định không trả về) — YaneuraOu.
- Bonanza học **futility margin online** theo nhóm nước (thả / Vương / bắt / khác); Gikou tăng margin về cuối ván.
- Ăn lại +¼…½ ply; né duy nhất +½ ply — Gikou.
- apery_rust: sách JSON trọng số theo win-rate²; **lỗi cần tránh**: bỏ qua thời gian chính khi có byoyomi.
- Gikou `time_manager.cc:144` có điều kiện có vẻ ngược với chú thích — không chép nguyên.
- Stockfish: correction size |cv| nới pruning/LMR; capture có chiếu vẫn là "good capture" tới −500 (Fairy).
- Pikafish: khi kết quả luật lặp chưa chắc, **thu hẹp cửa sổ α/β** thay vì trả về ngay; TT key gồm cờ "đã xuất hiện"; so sánh cả bàn để chống va chạm hash.

---

## 4. Quy trình kiểm thử (Stockfish/fishtest thích ứng cho 1 máy 6 nhân)
- Gate: 1 luồng, 150 ms, 5 cặp song song (10 luồng), khai cuộc trộn; SPRT `[0, 5]` (thay đổi thường) hoặc `[0, 10]` (thay đổi lớn), `[−10, 0]` cho đơn giản hóa; ≈ 7 k – 28 k ván ở chuẩn đầy đủ — với máy này dùng LOS-stop sớm như hiện tại cho thay đổi lớn, SPRT đầy đủ cho thay đổi nhỏ.
- Thay đổi về thời gian / đa luồng: xác nhận thêm ở 6 s + 0.4 s và 4 luồng.
- Bậc thang Homei sau mỗi 3–5 thay đổi được giữ.

## 5. Kế hoạch chạy (khung giờ thứ 2–6, 00:01–18:00)
- **Thứ 2:** mục 1–6 (an toàn thả quân, SEE, continuation history) — mỗi mục một gate; song song sinh thêm self-play gen0 và fit K + elmo-tune HCE (mục 7–8). Bậc thang lại từ v3-2 vào cuối ngày.
- **Thứ 3–5:** mốc 2 (mục 9–16). **Tuần sau:** mốc 3 (SPSA + HCE Lv-ladder + mate3). NNUE (mốc 4) bắt đầu khi dữ liệu ≥ 30 M thế.
