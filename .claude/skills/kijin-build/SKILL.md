---
name: kijin-build
description: Build engine Kijin (C++20, CMake + Ninja) bằng MSVC hoặc clang-cl, tùy chọn PGO, chạy perft/bench/test nhanh rồi phát hành exe vào Kijin\release. Dùng mỗi khi cần biên dịch lại Kijin hoặc phát hành phiên bản mới.
---

# Build Kijin

Mọi thư mục build nằm trong `E:\all-code\Code1\CLP_engine\Kijin\Kijinengine\build` (`build-msvc`, `build-clang`, `build-pgo`); mã nguồn nằm trong `Kijinengine\engine`. Build là việc nhẹ, làm được mọi lúc; riêng bước PGO training ngắn (< 2 phút) cũng coi là nhẹ.

## 1. Môi trường
- MSVC: nạp `vcvars64.bat` của VS Build Tools 2022 (`C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat`; nếu không có thì tìm bằng `vswhere`) trong cùng một lệnh `cmd /c "... && cmake ..."`.
- clang-cl: `C:\Program Files\LLVM\bin\clang-cl.exe` (vẫn cần môi trường vcvars để có thư viện chuẩn).
- Generator: Ninja. Cấu hình: `-DCMAKE_BUILD_TYPE=Release`, AVX2 (`/arch:AVX2` hoặc `-mavx2 -mbmi2 -mpopcnt`).

## 2. Các bước
1. `cmake -S Kijinengine\engine -B Kijinengine\build\build-<tc> -G Ninja -DCMAKE_BUILD_TYPE=Release [-DCMAKE_CXX_COMPILER=clang-cl]` rồi `cmake --build Kijinengine\build\build-<tc>`.
2. Kiểm tra nhanh: `kijin perft 3` (khớp số đã lưu trong `Kijinengine\engine\tests\perft_expected.txt`), unit test (`ctest --test-dir Kijinengine\build\build-<tc>`), `kijin bench` (ghi NPS, depth).
3. Nếu sắp phát hành: so NPS MSVC vs clang-cl, chọn bản nhanh hơn, bật PGO:
   - MSVC: `/GL` + `/LTCG:PGINSTRUMENT` → chạy `kijin bench` → `/LTCG:PGOPTIMIZE`.
   - clang-cl: `-fprofile-instr-generate` → bench → `llvm-profdata merge` → `-fprofile-instr-use`.
4. Sau PGO: chạy lại perft + bench (PGO không được làm đổi kết quả perft).
5. Phát hành: chép exe vào `release/Kijin_v<major>-<minor>.exe` (kèm `.nn` nếu cần, cùng thư mục), ghi vào `Kijin.md` (bảng phiên bản: ngày, compiler, NPS, mạng, thay đổi chính).

## 3. Báo lại
Compiler, cờ build, NPS bench, perft PASS/FAIL, test PASS/FAIL, đường dẫn exe.
