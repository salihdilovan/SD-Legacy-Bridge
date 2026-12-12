@echo off
cd /d "%~dp0"
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --target SD_Legacy_Synth_Bridge_VST3
pause

