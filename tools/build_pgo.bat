@echo off
rem PGO (+ thin LTO) build of Kijin with clang-cl -> build-pgo\kijin.exe. Usage: tools\build_pgo.bat (from the Kijin folder)
rem 1) instrumented build  2) bench 5 + bench 6 + a short search on the 3 bench positions  3) merge  4) optimised build
setlocal
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
set ROOT=%~dp0..
set CXX=C:\Program Files\LLVM\bin\clang-cl.exe
set BUILDS=%ROOT%\Kijinengine\build
set PROF=%BUILDS%\build-pgo-prof
if exist "%PROF%" rmdir /s /q "%PROF%"
mkdir "%PROF%"
cmake -S "%ROOT%\Kijinengine\engine" -B "%BUILDS%\build-pgo-gen" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER="%CXX%" -DKIJIN_PGO_GEN=ON >nul || exit /b 1
cmake --build "%BUILDS%\build-pgo-gen" || exit /b 1
rem Optional %1 = .nn file, copied next to the instrumented exe so the NNUE code path is profiled too.
if not "%~1"=="" copy /y "%~1" "%BUILDS%\build-pgo-gen\kijin.nn" >nul || exit /b 1
set LLVM_PROFILE_FILE=%PROF%\kijin-%%p.profraw
(echo x& echo bench 5& echo bench 6& echo quit) | "%BUILDS%\build-pgo-gen\kijin.exe" >nul
"C:\Program Files\LLVM\bin\llvm-profdata.exe" merge -output="%PROF%\kijin.profdata" "%PROF%"\*.profraw || exit /b 1
cmake -S "%ROOT%\Kijinengine\engine" -B "%BUILDS%\build-pgo" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER="%CXX%" -DKIJIN_PGO_GEN=OFF -DKIJIN_PGO_USE="%PROF%\kijin.profdata" -DKIJIN_LTO=OFF >nul || exit /b 1
cmake --build "%BUILDS%\build-pgo" || exit /b 1
echo BUILD_OK %BUILDS%\build-pgo\kijin.exe
