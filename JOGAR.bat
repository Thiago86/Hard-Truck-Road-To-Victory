@echo off
setlocal EnableExtensions
cd /d "%~dp0"
title Hard Truck - jogar
if not exist "htruck_recomp.exe" (
  echo Ainda nao foi compilado. Rode build_and_run.bat uma vez primeiro.
  pause
  exit /b 1
)
set "ROOT=%CD%"
set "COLORLAYER=~ 16BITCOLOR"
if exist "%ROOT%\DDraw.dll" set "COLORLAYER=~"
reg add "HKCU\Software\Microsoft\Windows NT\CurrentVersion\AppCompatFlags\Layers" /v "%ROOT%\htruck_recomp.exe" /t REG_SZ /d "%COLORLAYER%" /f >nul 2>nul
powershell -NoProfile -ExecutionPolicy Bypass -File "%ROOT%\tools\fixeff.ps1" -Path "%ROOT%\Game\truck.ini" >nul 2>nul
pushd "%ROOT%\Game"
"%ROOT%\htruck_recomp.exe" --jogo > "%ROOT%\recomp_stdout.txt" 2> "%ROOT%\recomp_log.txt"
popd
