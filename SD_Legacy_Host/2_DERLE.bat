@echo off
setlocal
cd /d "%~dp0"
title Yerel Host EXE Derleme
where cmake >nul 2>nul
if errorlevel 1 ( echo CMake bulunamadi. Once 1_KUR_GEREKENLER.bat calistirin. & pause & exit /b 1 )
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
if errorlevel 1 ( echo HATA oldu. & pause & exit /b 1 )
cmake --build build --config Release --parallel
if errorlevel 1 ( echo HATA oldu. & pause & exit /b 1 )
if exist Cikti rmdir /s /q Cikti
mkdir Cikti
for /r build %%F in (SD_Legacy_Host.exe) do if exist "%%F" copy /Y "%%F" "Cikti\SD_Legacy_Host.exe" >nul
if not exist "Cikti\SD_Legacy_Host.exe" ( echo HATA: SD_Legacy_Host.exe bulunamadi. & pause & exit /b 1 )
echo TAMAM. Bitmis Host EXE burada: %~dp0Cikti
start "" "%~dp0Cikti"
pause
