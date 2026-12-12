@echo off
setlocal
cd /d "%~dp0"
title Yerel VST3 Derleme
where cmake >nul 2>nul
if errorlevel 1 ( echo CMake bulunamadi. Once 1_KUR_GEREKENLER.bat calistirin. & pause & exit /b 1 )
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
if errorlevel 1 ( echo HATA oldu. & pause & exit /b 1 )
cmake --build build --config Release --parallel
if errorlevel 1 ( echo HATA oldu. & pause & exit /b 1 )
if exist Cikti rmdir /s /q Cikti
mkdir Cikti
for /d /r build %%D in (*.vst3) do xcopy "%%D" "Cikti\%%~nxD\" /E /I /Y >nul
echo TAMAM. Bitmis plugin burada: %~dp0Cikti
start "" "%~dp0Cikti"
pause
