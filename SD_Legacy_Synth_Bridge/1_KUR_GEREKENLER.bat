@echo off
title Gerekli programlari kur
echo.
echo Bu dosya Visual Studio Build Tools, CMake ve Git kurar.
pause
where winget >nul 2>nul
if errorlevel 1 (
  echo winget bulunamadi.
  pause
  exit /b 1
)
winget install --id Kitware.CMake -e --accept-package-agreements --accept-source-agreements
winget install --id Git.Git -e --accept-package-agreements --accept-source-agreements
winget install --id Microsoft.VisualStudio.2022.BuildTools -e --accept-package-agreements --accept-source-agreements --override "--wait --passive --norestart --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended"
echo.
echo Kurulum bitti. Bilgisayari yeniden baslatin, sonra 2_DERLE.bat dosyasini calistirin.
pause
