@echo off
rem Build Kijin with Ninja. Usage: tools\build.bat [msvc|clang]  (run from the Kijin folder)
setlocal
set TC=%1
if "%TC%"=="" set TC=msvc
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
set ROOT=%~dp0..
if /I "%TC%"=="clang" (
  set CXX=C:\Program Files\LLVM\bin\clang-cl.exe
) else (
  set CXX=cl
)
cmake -S "%ROOT%\engine" -B "%ROOT%\build-%TC%" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER="%CXX%" >nul || exit /b 1
cmake --build "%ROOT%\build-%TC%" || exit /b 1
echo BUILD_OK %ROOT%\build-%TC%\kijin.exe
