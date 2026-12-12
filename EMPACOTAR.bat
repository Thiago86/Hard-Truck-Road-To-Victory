@echo off
setlocal EnableExtensions EnableDelayedExpansion
cd /d "%~dp0"
title Hard Truck - empacotar
set "SEMDADOS=0" & set "SEMZIP=0"
for %%A in (%*) do (
  if /i "%%~A"=="/semdados" set "SEMDADOS=1"
  if /i "%%~A"=="/semzip" set "SEMZIP=1"
)
echo ===== Empacotar o jogo ja compilado =====
echo  Opcoes: /semdados = nao copiar a pasta Game\CD ^(dados do jogo^); /semzip = so a pasta, sem .zip
echo.
if not exist "htruck_recomp.exe" ( echo ERRO: htruck_recomp.exe nao existe. Rode build_and_run.bat uma vez primeiro. & goto :fail )
if not exist "Game" ( echo ERRO: pasta Game nao existe. Rode build_and_run.bat uma vez primeiro. & goto :fail )
where gcc >nul 2>nul || ( echo ERRO: gcc nao encontrado ^(o mesmo usado em build_and_run.bat^). & goto :fail )

echo [1/4] Conferindo htruck_recomp.exe ^(ja contem o jogo original e o icone^)...
if not exist "htruck_recomp.exe" ( echo ERRO: htruck_recomp.exe nao existe. Rode build_and_run.bat primeiro. & goto :fail )
powershell -NoProfile -Command "if ((Get-Item 'htruck_recomp.exe').LastWriteTime -lt (Get-ChildItem runtime\*.c,runtime\*.h | Sort-Object LastWriteTime -Descending | Select-Object -First 1).LastWriteTime) { exit 3 }" >nul 2>nul
if errorlevel 3 ( echo     AVISO: htruck_recomp.exe e mais antigo que o codigo da pasta runtime. Rode build_and_run.bat antes de empacotar para levar as melhorias. )

set "DIST=Pacote\HardTruck"
echo [2/4] Montando a pasta %DIST% ...
if exist "Pacote" rmdir /s /q "Pacote"
mkdir "%DIST%" || goto :fail
copy /y "htruck_recomp.exe" "%DIST%\" >nul || goto :fail
if "!SEMDADOS!"=="1" (
  robocopy "Game" "%DIST%\Game" /E /XD "CD" /NFL /NDL /NJH /NJS >nul
) else (
  echo     copiando a pasta Game ^(dados do jogo, pode demorar^)...
  robocopy "Game" "%DIST%\Game" /E /NFL /NDL /NJH /NJS >nul
)
if errorlevel 8 ( echo ERRO ao copiar a pasta Game. & goto :fail )
if exist "recomp_opcoes.ini" ( copy /y "recomp_opcoes.ini" "%DIST%\" >nul & echo     copiadas as suas opcoes do F5 ^(recomp_opcoes.ini^) )
if not exist "%DIST%\Game\truck.ini" if exist "truck.ini" ( if not exist "%DIST%\Game" mkdir "%DIST%\Game" & copy /y "truck.ini" "%DIST%\Game\truck.ini" >nul )

echo [3/4] Conferindo DLLs extras do compilador...
for /f "delims=" %%G in ('where gcc') do ( set "GCCDIR=%%~dpG" & goto :gotgcc )
:gotgcc
where objdump >nul 2>nul && (
  for /f "tokens=3" %%D in ('objdump -p htruck_recomp.exe ^| findstr /i /c:"DLL Name"') do (
    if exist "!GCCDIR!%%D" ( copy /y "!GCCDIR!%%D" "%DIST%\" >nul & echo     copiada: %%D )
  )
)
(
  echo Hard Truck: Road to Victory - versao pronta
  echo ==========================================
  echo Para jogar: de dois cliques em htruck_recomp.exe. Nao precisa de .bat.
  echo.
  echo - Mantenha todos os arquivos juntos nesta pasta ^(htruck_recomp.exe e a pasta Game^).
  echo - A pasta pode ser copiada para outro computador com Windows 10/11.
  echo - Se o jogo der erro, envie o arquivo recomp_log.txt que aparece nesta pasta.
  echo - Esta pasta contem os dados do jogo original: use apenas no seu proprio computador, nao redistribua.
) > "%DIST%\LEIA-ME.txt"

if "!SEMZIP!"=="1" goto :ok
echo [4/4] Criando HardTruck_pronto.zip ^(pode demorar alguns minutos^)...
if exist "HardTruck_pronto.zip" del "HardTruck_pronto.zip"
powershell -NoProfile -Command "Compress-Archive -Path '%DIST%' -DestinationPath 'HardTruck_pronto.zip' -Force" || ( echo AVISO: nao foi possivel criar o .zip; a pasta %DIST% esta pronta. )
:ok
echo.
echo ===== PRONTO =====
echo  Pasta : %CD%\%DIST%   ^(abra htruck_recomp.exe^)
if exist "HardTruck_pronto.zip" echo  Zip   : %CD%\HardTruck_pronto.zip
echo.
pause
exit /b 0

:fail
echo.
echo *** Falhou. Veja as mensagens acima. ***
pause
exit /b 1
