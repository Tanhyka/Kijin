@echo off
rem Build the cpp-CLP reference rules checker (ref\cpp-CLP) into Kijin\build-ref (run from anywhere).
setlocal
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
set ROOT=%~dp0..
cmake -S "%ROOT%\ref\cpp-CLP" -B "%ROOT%\Kijinengine\build\build-ref" -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF >nul || exit /b 1
cmake --build "%ROOT%\Kijinengine\build\build-ref" || exit /b 1
echo BUILD_OK %ROOT%\Kijinengine\build\build-ref\clp_core_check.exe
