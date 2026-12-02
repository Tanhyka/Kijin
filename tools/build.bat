@echo off
rem Build Kijin with Ninja. Usage: tools\build.bat [msvc|clang|asan]  (run from the Kijin folder)
rem asan = clang-cl with AddressSanitizer + UBSan (build-asan; run with the clang runtime dir on PATH)
setlocal
set TC=%1
if "%TC%"=="" set TC=msvc
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
set ROOT=%~dp0..
set EXTRA=
set CXX=cl
if /I "%TC%"=="clang" set CXX=C:\Program Files\LLVM\bin\clang-cl.exe
if /I "%TC%"=="asan" set CXX=C:\Program Files\LLVM\bin\clang-cl.exe
if /I "%TC%"=="asan" set EXTRA=-DKIJIN_SANITIZE=ON
cmake -S "%ROOT%\Kijinengine\engine" -B "%ROOT%\Kijinengine\build\build-%TC%" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER="%CXX%" %EXTRA% >nul || exit /b 1
cmake --build "%ROOT%\Kijinengine\build\build-%TC%" || exit /b 1
echo BUILD_OK %ROOT%\Kijinengine\build\build-%TC%\kijin.exe
