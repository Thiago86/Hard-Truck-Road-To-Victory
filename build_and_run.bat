@echo off
setlocal EnableExtensions EnableDelayedExpansion
cd /d "%~dp0"
title HTruck Recomp - build e teste

rem ============================================================
rem  Coloque nesta pasta a ISO do jogo (qualquer *.iso) e/ou o HTruck.exe original.
rem  Uso:  build_and_run.bat [caminho\HTruck.exe] [/regen] [/clean] [/opt] [/fn] [/norun] [/extract]
rem    /extract  extrai a ISO de novo para a pasta Game
rem    /regen    regenera o C a partir do exe (precisa de Python e objdump)
rem    /clean    apaga objetos e compila tudo de novo
rem    /opt      compila com -O1     /fn  trace de cada funcao     /norun  so compila
rem ============================================================

set "GOODHASH=f0177442d349c9338caa85cb746090c6f6c87441c3878ee474c5e8c7e392a555"
set "REGEN=0" & set "CLEAN=0" & set "OPT=-O2" & set "FN=0" & set "NORUN=0" & set "REEXTRACT=0" & set "ARGEXE=" & set "WINDOWED=0"
for %%A in (%*) do (
  set "ARG=%%~A"
  if /i "!ARG!"=="/window" (set "WINDOWED=1") else if /i "!ARG!"=="/regen" (set "REGEN=1") else if /i "!ARG!"=="/clean" (set "CLEAN=1") else if /i "!ARG!"=="/opt" (set "OPT=-O2") else if /i "!ARG!"=="/quick" (set "OPT=-O1") else if /i "!ARG!"=="/trace" (set "TRACE=1") else if /i "!ARG!"=="/fn" (set "FN=1") else if /i "!ARG!"=="/norun" (set "NORUN=1") else if /i "!ARG!"=="/extract" (set "REEXTRACT=1") else if /i "!ARG!"=="/32" (set "HT_FORCE32=1" & set "COLORLAYER=~") else if /i "!ARG!"=="/ck" (set "HT_CK=1") else if /i "!ARG!"=="/full" (set "HT_FULLFIX=1") else if /i "!ARG!"=="/256" (set "COLORLAYER=~ 256COLOR") else if /i "!ARG!"=="/nocolor" (set "COLORLAYER=~") else (set "ARGEXE=%%~A")
)

echo.
echo [1/5] Verificando ferramentas...
where gcc >nul 2>nul
if errorlevel 1 (
  echo ERRO: gcc nao encontrado no PATH.
  echo Instale o MinGW-w64 de 64 bits, por exemplo:
  echo     winget install BrechtSanders.WinLibs.POSIX.UCRT
  echo ou MSYS2 ^(pacman -S mingw-w64-x86_64-toolchain^). Depois abra um novo terminal e rode de novo.
  goto :fail
)
for /f "delims=" %%T in ('gcc -dumpmachine') do set "TARGET=%%T"
echo     gcc alvo: !TARGET!
rem o jogo e recompilado como programa de 32 bits (usa DirectX real do Windows sem traducao): precisa de gcc -m32
echo int main^(void^){return 0;}> "%TEMP%\ht_m32.c"
gcc -m32 "%TEMP%\ht_m32.c" -o "%TEMP%\ht_m32.exe" >nul 2>nul
if errorlevel 1 (
  echo ERRO: seu gcc nao consegue gerar programas de 32 bits ^(-m32^).
  echo O build do jogo e de 32 bits. Instale um MinGW-w64 com alvo i686, por exemplo:
  echo   1^) baixe de https://winlibs.com a versao "Win32" ^(i686^) do GCC com UCRT, extraia e coloque a pasta mingw32\bin no PATH; ou
  echo   2^) MSYS2: pacman -S mingw-w64-i686-toolchain  e use o terminal "MSYS2 MINGW32".
  echo Depois abra um novo terminal e rode este .bat de novo.
  goto :fail
)
del "%TEMP%\ht_m32.c" "%TEMP%\ht_m32.exe" >nul 2>nul
set "PY="
where python >nul 2>nul && set "PY=python"
if not defined PY ( where py >nul 2>nul && set "PY=py -3" )

rem ---------- arquivos do jogo: ISO e pasta Game ficam nesta mesma pasta
echo.
echo [2/5] Procurando o jogo nesta pasta...
set "ISO="
for %%I in (*.iso) do if not defined ISO set "ISO=%%~fI"
if defined ISO (echo     ISO encontrada: !ISO!) else (echo     nenhuma .iso nesta pasta)
if "!REEXTRACT!"=="1" if exist "Game" rmdir /s /q "Game"
if not exist "Game\CD\DISK1" (
  if defined ISO (
    if not defined PY ( echo ERRO: Python 3 nao encontrado para extrair a ISO. Instale em python.org & goto :fail )
    echo     extraindo a ISO para Game\CD ^(363 MB, alguns minutos^)...
    !PY! HTruckLauncher.py --extract "!ISO!" || goto :fail
  ) else (
    echo     AVISO: sem ISO e sem pasta Game\CD - o jogo nao vai achar os dados.
  )
)
if not exist "Game" mkdir "Game"
if not exist "Game\truck.ini" if exist "truck.ini" copy /y "truck.ini" "Game\truck.ini" >nul
if exist "Game\CD\DISK1" (echo     pasta do jogo OK: %CD%\Game) else (echo     pasta do jogo incompleta: %CD%\Game)

rem ---------- escolher o HTruck.exe ORIGINAL (o da ISO), conferindo o hash
set "EXE=" & set "FIRST="
for %%C in ("!ARGEXE!" "HTruck_original.exe" "Game\CD\HTruck.exe" "Game\HTruck.exe" "HTruck.exe") do (
  if not defined EXE if exist "%%~C" (
    if not defined FIRST set "FIRST=%%~C"
    call :gethash "%%~C"
    if /i "!HASH!"=="%GOODHASH%" set "EXE=%%~C"
  )
)
if not defined EXE if defined FIRST (
  echo.
  echo AVISO: nenhum HTruck.exe com o hash do original da ISO. O codigo gerado so corresponde ao original.
  echo        Usando: !FIRST!
  set "EXE=!FIRST!"
)
if not defined EXE (
  echo     Nao achei o HTruck.exe.
  set /p "EXE=    Arraste o HTruck.exe original (o de dentro da ISO) para esta janela e tecle Enter: "
  set "EXE=!EXE:"=!"
)
if not exist "!EXE!" ( echo ERRO: arquivo nao encontrado: !EXE! & goto :fail )
echo     executavel original: !EXE!
if /i not "!EXE!"=="HTruck_original.exe" copy /y "!EXE!" "HTruck_original.exe" >nul

rem ---------- gerar o C (opcional)
echo.
echo [3/5] Codigo C gerado...
if not exist "out\gen_table.c" set "REGEN=1"
if "!REGEN!"=="1" (
  if not defined PY ( echo ERRO: Python 3 nao encontrado. Instale em python.org & goto :fail )
  copy /y "HTruck_original.exe" "orig.exe" >nul
  if exist orig.asm (
    echo     usando orig.asm que acompanha este pacote ^(sem precisar do objdump^)
  ) else (
    where objdump >nul 2>nul || ( echo ERRO: objdump nao encontrado ^(vem com o MinGW/binutils^). & goto :fail )
    echo     desmontando com objdump ^(1 a 2 minutos^)...
    objdump -d -M intel,intel-mnemonic --no-show-raw-insn orig.exe > orig.asm 2> objdump_err.txt || ( type objdump_err.txt & goto :fail )
  )
  echo     gerando C...
  !PY! lift.py orig.exe orig.asm out > lift_log.txt 2>&1 || ( type lift_log.txt & goto :fail )
  type out\report.txt | findstr /b "funcoes imports"
) else (
  echo     usando out\ ja existente ^(use /regen para refazer^)
)

rem ---------- compilar
echo.
echo [4/5] Compilando ^(!OPT!^)...
if "!CLEAN!"=="1" if exist obj32 rmdir /s /q obj32
if exist out\VERSION ( if exist obj32\VERSION ( fc /b out\VERSION obj32\VERSION >nul 2>nul || rmdir /s /q obj32 ) else ( if exist obj32 rmdir /s /q obj32 ) )
if not exist obj32 mkdir obj32
for %%F in (out\gen_funcs_*.c out\gen_table.c out\gen_imports.c) do (
  if exist "obj32\%%~nxF" ( fc /b "%%F" "obj32\%%~nxF" >nul 2>nul || if exist "obj32\%%~nF.o" del "obj32\%%~nF.o" ) else ( if exist "obj32\%%~nF.o" del "obj32\%%~nF.o" )
)
set "CFLAGS=!OPT! -m32 -msse2 -mfpmath=sse -mstackrealign -w -Iruntime -Iout"
for %%F in (out\gen_funcs_*.c out\gen_table.c out\gen_imports.c) do (
  if not exist "obj32\%%~nF.o" (
    echo     %%~nxF
    if exist "obj32\%%~nF.fail" del "obj32\%%~nF.fail"
    start "" /b cmd /c "gcc !CFLAGS! -c %%F -o obj32\%%~nF.tmp && move /y obj32\%%~nF.tmp obj32\%%~nF.o >nul || echo x> obj32\%%~nF.fail"
  )
)
echo     runtime.c / winshim.c
if exist obj32\runtime.o del obj32\runtime.o
if exist obj32\runtime.fail del obj32\runtime.fail
if exist obj32\winshim.fail del obj32\winshim.fail
if exist obj32\winshim.o del obj32\winshim.o
start "" /b cmd /c "gcc !CFLAGS! -c runtime\runtime.c -o obj32\runtime.tmp && move /y obj32\runtime.tmp obj32\runtime.o >nul || echo x> obj32\runtime.fail"
start "" /b cmd /c "gcc !CFLAGS! -c runtime\winshim.c -o obj32\winshim.tmp && move /y obj32\winshim.tmp obj32\winshim.o >nul || echo x> obj32\winshim.fail"
echo     aguardando a compilacao em paralelo ^(pode levar alguns minutos com !OPT!^)...
:waitc
set "PEND=0"
for %%F in (out\gen_funcs_*.c out\gen_table.c out\gen_imports.c) do (
  if exist "obj32\%%~nF.fail" ( echo ERRO compilando %%F & goto :fail )
  if not exist "obj32\%%~nF.o" set "PEND=1"
)
for %%N in (runtime winshim) do (
  if exist "obj32\%%N.fail" ( echo ERRO compilando %%N.c & goto :fail )
  if not exist "obj32\%%N.o" set "PEND=1"
)
if "!PEND!"=="1" ( timeout /t 2 /nobreak >nul & goto :waitc )
echo     DirectX 11 ^(camada de tela^)...
if exist obj32\dx11.o del obj32\dx11.o
gcc !CFLAGS! -c runtime\dx11.c -o obj32\dx11.o 2> obj32\dx11_erro.txt
if not exist obj32\dx11.o (
  echo     AVISO: dx11.c nao compilou ^(veja obj32\dx11_erro.txt e me envie^). Usando a versao basica do DirectX 11.
  gcc !CFLAGS! -c runtime\dx11_base.c -o obj32\dx11.o 2> obj32\dx11_base_erro.txt
)
if not exist obj32\dx11.o (
  echo     AVISO: a versao basica tambem nao compilou. Seguindo sem DirectX 11.
  gcc !CFLAGS! -c runtime\dx11_stub.c -o obj32\dx11.o || goto :fail
)
echo     embutindo o exe original e o icone...
if exist obj32\embed.o del obj32\embed.o
if exist obj32\icone.o del obj32\icone.o
gcc -m32 -O1 -DHT_EMBED -c runtime\embed.c -o obj32\embed.o || ( echo ERRO embutindo HTruck_original.exe & goto :fail )
where windres >nul 2>nul && ( windres -F pe-i386 -i htruck.rc -o obj32\icone.o >nul 2>nul || ( if exist obj32\icone.o del obj32\icone.o & echo     aviso: nao consegui criar o icone ) ) || echo     aviso: windres nao encontrado, o exe fica sem icone
echo     ligando...
gcc -m32 -o htruck_recomp.exe obj32\*.o -lm -luser32 -lgdi32 -lwinmm -lole32 -ladvapi32 -Wl,--image-base,0x10000000 -Wl,--disable-dynamicbase -Wl,--disable-high-entropy-va -Wl,-Map,htruck.map || goto :fail
if exist out\VERSION copy /y out\VERSION obj32\VERSION >nul
for %%F in (out\gen_funcs_*.c out\gen_table.c out\gen_imports.c) do copy /y "%%F" "obj32\%%~nxF" >nul
echo     OK: htruck_recomp.exe

if "!NORUN!"=="1" goto :done

rem ---------- executar dentro da pasta Game desta mesma pasta
echo.
echo [5/5] Executando ^(sem trace = rapido; use /trace para gerar log detalhado^)...
if "!TRACE!"=="1" set "RECOMP_TRACE=1"
if "!FN!"=="1" set "RECOMP_TRACE_FN=1"
set "ROOT=%CD%"
rem modos de video de 16/8 bits: o Windows moderno so os lista se o programa estiver com o modo de compatibilidade "cores reduzidas"
if not defined COLORLAYER set "COLORLAYER=~ 16BITCOLOR"
if exist "!ROOT!\DDraw.dll" set "COLORLAYER=~"
reg add "HKCU\Software\Microsoft\Windows NT\CurrentVersion\AppCompatFlags\Layers" /v "!ROOT!\htruck_recomp.exe" /t REG_SZ /d "!COLORLAYER!" /f >nul 2>nul
echo     modo de compatibilidade de cores: !COLORLAYER!
set "GAMEDIR=%CD%\Game"
if "!WINDOWED!"=="1" (
  powershell -NoProfile -ExecutionPolicy Bypass -File "tools\setini.ps1" -Path "!ROOT!\Game\truck.ini" -Key ddraw -Value "" >nul 2>nul
  echo     modo: janela ^(/window^)
) else (
  powershell -NoProfile -ExecutionPolicy Bypass -File "tools\setini.ps1" -Path "!ROOT!\Game\truck.ini" -Key ddraw -Value full >nul 2>nul
  echo     modo: tela cheia ^(mais rapido; use /window para jogar em janela^)
)
powershell -NoProfile -ExecutionPolicy Bypass -File "tools\fixeff.ps1" -Path "!ROOT!\Game\truck.ini" >nul 2>nul
echo     pasta do jogo: !GAMEDIR!
pushd "!GAMEDIR!"
"!ROOT!\htruck_recomp.exe" --jogo > "!ROOT!\recomp_stdout.txt" 2> "!ROOT!\recomp_log.txt"
set "RC=!errorlevel!"
popd
echo     codigo de saida: !RC!
echo.
echo ----- ultimas linhas do log -----
powershell -NoProfile -Command "Get-Content '!ROOT!\recomp_log.txt' -Tail 25"
echo ---------------------------------
echo.
echo Envie o arquivo recomp_log.txt para continuarmos.
:done
echo.
pause
exit /b 0

:fail
echo.
echo *** Falhou. Veja as mensagens acima. ***
pause
exit /b 1

:gethash
set "HASH="
for /f "delims=" %%H in ('certutil -hashfile "%~1" SHA256 ^| findstr /v ":"') do if not defined HASH set "HASH=%%H"
set "HASH=!HASH: =!"
exit /b 0
