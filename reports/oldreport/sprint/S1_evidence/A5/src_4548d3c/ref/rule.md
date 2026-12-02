# Bộ Luật Cờ Long Phượng (Co Long Phuong — CLP)

Tài liệu đặc tả **đầy đủ, chuẩn xác 100%** theo bộ luật tham chiếu chính thức (`ref/clp/pieces.py`, `board.py`, `rules.py`, `lppn.py`, `core_bridge.py`).

---

## 1. Bàn Cờ, Tọa Độ & Hai Phe

### 1.1. Bàn cờ $9 \times 9$
- **Kích thước:** $9$ hàng $\times$ $9$ cột ($81$ ô, đánh chỉ số phẳng `sq = r * 9 + c`, với `r, c ∈ 0..8`).
- **Tọa độ ký hiệu:**
  - **Hàng (`r = 0..8`, từ trên xuống dưới):** `a, b, c, d, e, f, g, h, i` (`a` = hàng `0` ở phía trên, `i` = hàng `8` ở phía dưới).
  - **Cột (`c = 0..8`, từ trái sang phải):** `9, 8, 7, 6, 5, 4, 3, 2, 1` (`9` = cột `0` bên trái, `1` = cột `8` bên phải).
  - Tên một ô = `<hàng><cột>`, ví dụ `(0, 3)` = `a6`, `(8, 4)` = `i5`.

### 1.2. Hai phe & Thứ tự đi
- **CAM** *(chữ HOA trong LPPN)*: Đi **trước** (nước đầu tiên). Phía trên bàn cờ (hàng `a..c`), hướng tiến mặc định là **xuống** (`facing = 2`).
- **XANH** *(chữ thường trong LPPN)*: Đi **sau**. Phía dưới bàn cờ (hàng `g..i`), hướng tiến mặc định là **lên** (`facing = 0`).

### 1.3. Kho quân bất biến (Tổng 40 quân)
Tổng số quân của cả hai bên cộng lại (trên bàn + trong dự bị + trong tù binh) luôn bằng **40 quân**:
- `2` **Vương** (`V`) — mỗi bên 1
- `4` **Tướng** (`T`) — mỗi bên 2 lúc đầu
- `4` **Sĩ** (`S`) — mỗi bên 2 lúc đầu
- `4` **Kị** (`K`) — mỗi bên 2 lúc đầu
- `4` **Xa** (`X`) — mỗi bên 2 lúc đầu
- `2` **Long** (`L`) — mỗi bên 1 trong dự bị
- `2` **Phượng** (`P`) — mỗi bên 1 trong dự bị
- `18` **Binh** (`B`) — mỗi bên 9 lúc đầu

*(Lưu ý: Quân bị bắt thành Tù binh sẽ đổi sang màu của người bắt khi thả xuống, nên một bên có thể sở hữu nhiều hơn số quân khởi đầu, nhưng tổng cộng cả hai phe theo từng loại luôn không đổi.)*

### 1.4. Bố trí khởi đầu (Startpos)
- **CAM:**
  - Hàng `a` (`r = 0`, từ cột `9` đến `1`): `Xa, Kị, Sĩ, Tướng, Vương, Tướng, Sĩ, Kị, Xa` (tất cả quay xuống `facing = 2`).
  - Hàng `c` (`r = 2`, cột `9..1`): `9` **Binh** (`facing = 2`).
  - **Quân Dự bị tiền trận (`Reserve`):** `1 Long (L)` + `1 Phượng (P)`.
- **XANH:**
  - Hàng `i` (`r = 8`, từ cột `9` đến `1`): `Xa, Kị, Sĩ, Tướng, Vương, Tướng, Sĩ, Kị, Xa` (tất cả quay lên `facing = 0`).
  - Hàng `g` (`r = 6`, cột `9..1`): `9` **Binh** (`facing = 0`).
  - **Quân Dự bị tiền trận (`Reserve`):** `1 Long (L)` + `1 Phượng (P)`.
- **LPPN khởi đầu:**
  `lppn1 X2K2S2T2V2T2S2K2X2/9/B2B2B2B2B2B2B2B2B2/9/9/9/b0b0b0b0b0b0b0b0b0/9/x0k0s0t0v0t0s0k0x0 c LP/LP -/- 0`

---

## 2. Hệ Thống Hướng Nhìn (`Facing`) & Phép Xoay

Mỗi quân cờ có một trong 4 hướng nhìn (`facing ∈ {0, 1, 2, 3}`):
- `0` (`^`): **Lên** `(-1, 0)`
- `1` (`>`): **Phải** `(0, +1)`
- `2` (`v`): **Xuống** `(+1, 0)`
- `3` (`<`): **Trái** `(0, -1)`

Phép xoay 90° theo chiều kim đồng hồ `rotate_cw((dr, dc), t)` với `t = facing % 4`:
- `t = 0`: `(dr, dc)`
- `t = 1`: `(dc, -dr)`
- `t = 2`: `(-dr, -dc)`
- `t = 3`: `(-dc, dr)`

### Phân nhóm xoay
1. **Nhóm KHÔNG xoay (`NON_ROTATABLE`):** **`Vương (V)`**, **`Long (L)`**, **`Phượng (P)`**.
   - Các quân này có tập nước đi đối xứng 4 hướng nên không bao giờ sinh nước xoay (`rotate_after = 0`).
   - Hướng lưu chuẩn hóa: `CAM = 2`, `XANH = 0` (luôn dùng `effective_facing = 0`).
2. **Nhóm XOAY ĐƯỢC (`ROTATABLE`):** **`Tướng (T)`**, **`Sĩ (S)`**, **`Kị (K)`**, **`Xa (X)`**, **`Binh (B)`**.
   - Có thể chọn hướng khi thả từ dự bị/tù binh, có thể xoay tại chỗ, hoặc xoay thêm sau khi di chuyển.

---

## 3. Cách Di Chuyển Của 8 Loại Quân Cờ

Dưới đây là các vector di chuyển chuẩn ở hướng gốc **`facing = 0`** (nhìn lên `(-1, 0)`). Khi quân quay hướng `f`, toàn bộ vector được xoay theo `rotate_cw(vec, f)`:

| Ký hiệu | Tên quân | Nhóm | Kiểu đi | Các vector gốc (`facing = 0`) | Diễn giải trực quan |
| :---: | :--- | :--- | :--- | :--- | :--- |
| **`V`** | **Vương** | Cố định | Bước `1` ô | `(-1,-1), (-1,0), (-1,1), (0,-1), (0,1), (1,-1), (1,0), (1,1)` | Đi 1 ô theo cả 8 hướng (như Vua cờ Vua). |
| **`T`** | **Tướng** | Xoay được | Bước `1` ô | `(-1,0), (-1,-1), (-1,1), (0,-1), (0,1), (1,0)` | Đi 1 ô về 6 hướng: thẳng trước, chéo trước trái/phải, ngang trái/phải, thẳng lùi *(giống Kim Tướng Shogi)*. |
| **`S`** | **Sĩ** | Xoay được | Bước `1` ô | `(-1,0), (-1,-1), (-1,1), (1,-1), (1,1)` | Đi 1 ô về 5 hướng: thẳng trước, 2 chéo trước, 2 chéo sau *(giống Ngân Tướng Shogi)*. |
| **`K`** | **Kị** | Xoay được | **Nhảy** (`jump`) | `(-2,-1), (-2,1), (2,0), (2,-2), (2,2)` | Nhảy **xuyên qua mọi quân cản** tới 5 điểm: 2 điểm mã tiến `(-2, ±1)`, nhảy thẳng lùi 2 ô `(2, 0)`, và nhảy chéo lùi 2 ô `(2, ±2)`. |
| **`X`** | **Xa** | Xoay được | **Trượt** (`slide`) | `(-1,0)` | Trượt thẳng không giới hạn ô theo **1 tia duy nhất phía trước mặt** *(như Hương Xa Shogi nhưng xoay được)*. |
| **`L`** | **Long** | Cố định | **Trượt** (`slide`) | `(-1,0), (1,0), (0,-1), (0,1)` | Trượt thẳng 4 hướng ngang/dọc (như Xe). |
| **`P`** | **Phượng** | Cố định | **Trượt** (`slide`) | `(-1,-1), (-1,1), (1,-1), (1,1)` | Trượt chéo 4 hướng (như Tượng). |
| **`B`** | **Binh** | Xoay được | Bước `1` ô | `(-1,0)` | Đi 1 ô thẳng phía trước mặt. |

- **Quy tắc tia trượt (`slide`):** Quân trượt dừng lại ngay khi gặp quân đầu tiên trên đường đi. Nếu quân gặp đầu tiên là **quân địch**, ô đó là điểm ăn hợp lệ (không đi xuyên qua). Nếu là **quân mình**, dừng trước đó (hoặc chồng lên ô quân mình nếu đủ điều kiện tạo Đội ở mục 5).

---

## 4. Giai Đoạn Tiền Trận (Thả Quân Dự Bị)

- Khi một bên **vẫn còn ít nhất 1 quân trong `Reserve`** (lúc đầu có `Long` và `Phượng`):
  - Người chơi **BẮT BUỘC** phải đi nước thả quân từ `Reserve` (không được đi quân trên bàn, không được xoay, không được thả tù binh cho đến khi hết `Reserve`).
- **Hàng thả bắt buộc:**
  - **CAM:** chỉ được thả vào **hàng `b`** (`r = 1`).
  - **XANH:** chỉ được thả vào **hàng `h`** (`r = 7`).
- **Ô đích hợp lệ:**
  - Ô trống, **HOẶC** ô đang có quân của **chính mình** (tạo/chồng lên Đội, miễn là không có Vương và `stack.size < 38`).
  - **Cấm** thả lên ô có quân đối phương.
- **Hướng thả:** `Long` và `Phượng` thuộc nhóm không xoay nên chỉ dùng hướng mặc định (`CAM = 2`, `XANH = 0`).

---

## 5. Hệ Thống Xếp Chồng — Tổ Hợp Đội (`Stack / Team`)

Mỗi ô trên bàn cờ là một ngăn xếp từ **đáy lên đỉnh (`bottom -> top`)**:
- **Giới hạn chiều cao:** tối đa **`38` quân** trên một ô (`MAX_STACK_SIZE = 38`).
- **Tính đồng nhất chủ sở hữu:** Mọi quân nằm trong cùng một ô luôn thuộc về **cùng một phe**.
- **Quyền điều khiển:** **Quân nằm trên cùng (`top`)** quyết định phe sở hữu ô và quyết định cách đi của cả quân lẻ lẫn cả Đội tại ô đó.
- **Quy tắc bất khả xâm phạm của Vương:**
  - **Vương không bao giờ nằm trong Đội:** Vương không được nhảy lên đầu quân khác, không quân nào được chồng lên đầu Vương, và Vương không bao giờ đi cùng Đội.

---

## 6. Bốn Loại Nước Đi Trong Giai Đoạn Chính Trận

Khi `Reserve` của bên tới lượt đã rỗng, người chơi có 4 loại nước đi:

### 6.1. Đi quân lẻ (`single`)
- Lấy **duy nhất quân trên cùng (`top`)** của ô nguồn `src` di chuyển tới ô đích `dst` theo vector đi của quân `top`:
  - **Nếu `dst` trống hoặc chứa quân địch (không chứa Vương địch):** hợp lệ.
  - **Nếu `dst` chứa quân mình (tạo/chồng lên Đội):** **CHỈ HỢP LỆ KHI:**
    1. Ô nguồn `src` chỉ có **1 quân đứng lẻ (`src.size == 1`)**,
    2. Quân nguồn không phải `Vương`,
    3. Ô đích `dst` không chứa `Vương` và `dst.size < 38`.
    - *(Quy tắc quan trọng: Quân vừa tách khỏi một Đội có `size >= 2` **KHÔNG** được phép chồng lên quân mình khác trong cùng nước đi đó!)*
- **Xoay sau khi đi (`rotate_after`):** Nếu quân `top` thuộc nhóm xoay được, có thể chọn giữ nguyên hướng (`rotate_after = 0`), xoay 90° phải (`1`), hoặc xoay 90° trái (`3`). *(Không cho phép xoay 180° ngay khi vừa bước).*

### 6.2. Đi cả Đội (`team`)
- Chỉ áp dụng khi ô nguồn là một Đội (**`src.size >= 2`**) và không chứa `Vương`.
- Toàn bộ chồng quân từ đáy lên đỉnh tại `src` di chuyển cùng nhau tới `dst` theo vector đi của quân `top`.
- **Ràng buộc đích:** `dst` phải là **ô trống** hoặc **ô của đối phương** (không chứa Vương địch). **Đội không bao giờ được đi chồng lên ô có quân của chính mình.**
- **Xoay sau khi đi:** Quân `top` (nếu xoay được) có thể chọn `rotate_after ∈ {0, 1, 3}`.

### 6.3. Xoay tại chỗ (`rotate`)
- Nếu quân `top` của `src` thuộc nhóm xoay được: được phép đứng yên tại ô `src` và xoay **90° sang phải (`rotate_after = 1`)** hoặc **90° sang trái (`rotate_after = 3`)**.
- **Cấm xoay 180° tại chỗ** (`rotate_after = 2` không hợp lệ).

### 6.4. Thả tù binh (`drop`)
- Chọn 1 loại quân có trong kho `Prisoners` của mình, thả xuống bàn cờ:
  - **Ô đích hợp lệ:** Mọi ô trống trên bàn cờ, **HOẶC** ô đang có quân của **chính mình** (chồng lên đỉnh Đội, miễn là không có Vương và `dst.size < 38`).
  - **Cấm** thả lên ô có quân đối phương.
  - *(Lưu ý: Không có luật cấm "thả Binh chiếu hết" hay "hai Binh cùng cột" như Shogi — Binh và mọi tù binh khác đều được thả tự do vào bất kỳ ô trống/ô mình hợp lệ nào, kể cả chiếu hết trực tiếp).*
- **Hướng thả:**
  - Quân không xoay (`L`, `P`): hướng mặc định (`CAM = 2`, `XANH = 0`).
  - Quân xoay được (`T`, `S`, `K`, `X`, `B`): được tự do chọn **1 trong 4 hướng `{0, 1, 2, 3}`**.

---

## 7. Bắt Quân & Tù Binh (`Prisoners`)

- Khi một nước đi (`single` hoặc `team`) đi vào ô đang chứa quân đối phương:
  - **Toàn bộ ngăn xếp quân địch** tại ô đích (từ đáy lên đỉnh) bị bắt và chuyển vào kho `Prisoners` của người vừa đi.
  - Quân bị bắt trở thành quân dự bị của bên bắt; khi được thả lại bàn cờ sẽ mang **màu của bên thả**.
- **Vương không bao giờ bị bắt trực tiếp** (ván đấu kết thúc bằng chiếu hết trước khi Vương có thể bị ăn).

---

## 8. Chiếu, Tính Hợp Lệ & Kết Thúc Ván Đấu

### 8.1. Trạng thái bị chiếu (`In Check`) & Nước đi hợp lệ
- Một bên bị coi là **đang bị chiếu** nếu ô đứng của `Vương` phe mình nằm trong tập đích thô (`raw_destination`) của ít nhất một quân `top` bên đối phương.
- Mọi nước đi (`single`, `team`, `rotate`, `drop`) chỉ được coi là **hợp lệ (`legal`)** nếu **sau khi thực hiện xong nước đi đó, Vương của bên vừa đi không bị chiếu**.

### 8.2. Điều kiện kết thúc ván đấu (Thứ tự ưu tiên tuyệt đối)
Khóa nhận diện trạng thái lặp (`position identity`) gồm toàn bộ **81 ô** (loại quân, chủ, hướng theo đúng thứ tự đáy → đỉnh), kho **`Reserve`**, kho **`Prisoners`**, và **lượt đi (`to_move`)** *(không tính `ply`)*.

Sau khi bên $P$ thực hiện nước đi hợp lệ tạo ra trạng thái $S'$ (chuyển lượt cho $P'$), kiểm tra theo **đúng thứ tự sau**:

1. **Thiên Nhật Thủ — Lặp thế lần thứ 3 (`repetition3`):**
   - Nếu trạng thái $S'$ đã xuất hiện **từ lần thứ 3 trở lên** (`count >= 3`) trong ván đấu:
   - **Bên vừa đi ($P$) THUA NGAY LẬP TỨC!**
   - **Lưu ý cực kỳ quan trọng:** Luật lặp lần 3 được xét **TRƯỚC cả chiếu hết**. Nếu nước đi chiếu hết đối phương lại vô tình tạo ra thế cờ lặp lần 3, bên vừa đi vẫn **THUA** (không phải thắng).
2. **Chiếu hết (`checkmate`) & Hết nước đi / PAT (`pat`):**
   - Nếu không rơi vào lặp lần 3, kiểm tra xem bên tới lượt ($P'$) còn nước đi hợp lệ nào không:
   - Nếu $P'$ **không còn bất kỳ nước đi hợp lệ nào**: **$P'$ THUA** (bên vừa đi $P$ thắng):
     - Nếu $P'$ đang bị chiếu → **`checkmate`** (Chiếu hết).
     - Nếu $P'$ không bị chiếu → **`pat`** (Bị ngạt nước đi — **PAT vẫn bị xử thua**, không có kết quả hòa).
3. **Kết luận:** Trong luật chuẩn Cờ Long Phượng **không có thế hòa tự nhiên** (mọi kết cục hợp lệ chỉ có Thắng hoặc Thua; giới hạn số ply hòa chỉ là quy ước phụ của giải đấu/harness thử nghiệm nếu đặt ngưỡng `max_ply`).

---

## 9. Ký Hiệu Nước Đi & Định Dạng LPPN

### 9.1. Ký hiệu nước đi chuẩn (`Canonical Notation`)
Công thức ghép chuỗi: `<piece><drop><dst_sq><dir><suffix>`
- **`piece`:** Chữ cái quân (`V, T, S, K, X, L, P, B`). Nếu đi cả Đội (`team`) thì bọc ngoặc vuông `[...]`, ví dụ `[B]`.
- **`drop`:** Dấu `*` nếu là nước thả (`drop`), ngược lại rỗng.
- **`dst_sq`:** Tên ô đích (`a9..i1`). Với nước xoay tại chỗ (`rotate`), `dst_sq` là tên ô hiện tại `src`.
- **`dir`:** Chỉ ghi cho **quân xoay được** (`T, S, K, X, B`), biểu thị hướng **cuối cùng** sau nước đi:
  - `^` (`0`: lên), `>` (`1`: phải), `v` (`2`: xuống), `<` (`3`: trái).
- **`suffix` (`.ô_nguồn`):** Thêm `.src` trong 3 trường hợp để khử nhập nhằng:
  1. Nước `rotate` tại chỗ (ví dụ `Bb5>.b5`).
  2. Có `>= 2` ô trên bàn cùng sở hữu quân `top` cùng loại với bên đi đều có thể đi tới `dst` (ví dụ `Bf5^.f6`).
  3. Nước đi chồng lên quân mình mà ô `dst` đang có quân `top` cùng loại và xoay được.

*Ví dụ:* `Se6<` (Sĩ tới e6 quay trái), `P*d5` (thả Phượng xuống d5), `K*c8v` (thả Kị xuống c8 quay xuống), `[B]e3^` (cả Đội có Binh trên đỉnh đi tới e3 quay lên), `Bb5>.b5` (Binh tại b5 xoay sang phải).

### 9.2. Chuỗi thế cờ LPPN (`lppn1 BOARD TURN RESERVE PRISONERS PLY`)
6 trường cách nhau bởi dấu cách:
1. **`BOARD`:** 9 hàng (`r = 0..8`) cách nhau bằng `/`, từ cột `9` đến `1`. Số `1..9` = số ô trống liên tiếp. Quân = `<Chữ><facing 0..3>` (**HOA = CAM**, **thường = XANH**). Đội = `[...]` liệt kê **từ đáy lên đỉnh** (ít nhất 2 quân).
2. **`TURN`:** `c` (CAM) hoặc `x` (XANH).
3. **`RESERVE`:** `<CAM>/<XANH>`, liệt kê theo thứ tự `L, P`, hoặc `-` nếu rỗng (ví dụ `LP/P`, `-/L`, `-/-`).
4. **`PRISONERS`:** `<CAM>/<XANH>`, chữ HOA theo thứ tự `V,T,S,K,X,L,P,B` (ví dụ `TKB/SKXLB` hoặc `-/-`).
5. **`PLY`:** Số nguyên không âm biểu thị nửa nước đã đi.
