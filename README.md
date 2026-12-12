# Hard Truck: Road to Victory — static recompilation for modern Windows

**English** | [Português](#português)

A **static recompilation** of *Hard Truck: Road to Victory* (1999, `HTruck.exe`, 32-bit x86). Instead of an emulator
or a wrapper, the original executable is disassembled and translated to C, and that C is built as a native 32-bit
program for current Windows. The system's own DirectDraw, Direct3D 6, DirectInput and DirectSound libraries are
called directly by the recompiled code.

> **This repository does not contain the game.** No game files (ISO, `HTruck.exe`, data, textures, sounds) and none of
> the C code or disassembly generated from them are included. You need your own legitimate copy of the game, and the
> recompiled code is generated on your computer. Use it only with a copy you own.

## What it does
- Runs the game natively on Windows 10/11 (64-bit): menus, races, physics, terrain, signs and rain work in the author's tests. It is not guaranteed to work on every computer.
- Optional **DirectX 11** presentation layer: scaling (linear or bicubic), sharpening, FXAA, scanlines and CRT effects.
- A single `htruck_recomp.exe` with the original embedded; it opens the game by itself.
- A settings panel that you open with **F5** (see below).

## Settings (press F5 in the game)
Press **`F5`** while the game is running (in the menus or during a race) to open or close the settings panel.
Your choices are saved in `recomp_opcoes.ini`, next to the executable.

| Option | What it does |
|---|---|
| Use DirectX 11 | Enables the DirectX 11 layer (applies the next time the game starts) |
| Screen | 4:3 with black bars, stretched, or pixel perfect |
| Screen effect | Scanlines and CRT (flat or curved) |
| Image smoothing - FXAA | Light FXAA |
| Sharpness, Image scaling | Sharpening and bicubic scaling |
| 3D texture filtering | Anisotropic filtering, 2x to 16x |
| 3D anti-aliasing | If the driver supports it |

## Build and play
Requirements: Windows, **32-bit MinGW** (gcc with `-m32`, e.g. winlibs "Win32" or `mingw-w64-i686-toolchain` on MSYS2),
Python 3 and `objdump` (included with MinGW/binutils).

1. Put the game ISO (any `*.iso`) in the project folder.
2. Run `build_and_run.bat`. It extracts the ISO into `Game\`, translates `HTruck.exe` (`lift.py`), compiles and runs it. The log is `recomp_log.txt`.
3. Afterwards use `JOGAR.bat` or open `htruck_recomp.exe` directly.
4. `EMPACOTAR.bat` builds a ready-to-play folder (`htruck_recomp.exe` + `Game`).

## How it works
- `lift.py` reads the disassembly and generates C. Registers, flags and the x87 stack become C globals, and the game memory stays at the original 32-bit addresses.
- `runtime/runtime.c` loads the PE image, implements the Windows API calls, bridges DirectDraw/Direct3D and contains the F5 panel.
- `runtime/winshim.c` (windows, messages, resources), `runtime/embed.c` (embeds the original exe), `runtime/dx11.c` (DirectX 11 layer).

Fan project, not affiliated with the rights holders of the game. Licence: not defined yet.

---

## Português

Projeto de **recompilação estática** do jogo *Hard Truck: Road to Victory* (1999, `HTruck.exe`, x86 de 32 bits). Em vez
de emulador ou wrapper, o executável original é desmontado e traduzido para C, e esse C é compilado como um programa
nativo de 32 bits para o Windows atual. As bibliotecas DirectDraw, Direct3D 6, DirectInput e DirectSound do próprio
Windows são chamadas diretamente pelo código recompilado.

> **Este repositório não contém o jogo.** Nenhum arquivo do jogo (ISO, `HTruck.exe`, dados, texturas, sons) nem o
> código C ou a desmontagem gerados a partir dele estão aqui. Você precisa da sua própria cópia legítima do jogo e o
> código recompilado é gerado no seu computador. Use apenas com uma cópia que você possui.

### O que faz
- Roda o jogo de forma nativa no Windows 10/11 de 64 bits: menus, corridas, física, terreno, placas e chuva funcionam nos testes do autor. Não há garantia de que funcione em todos os computadores.
- Camada opcional em **DirectX 11**: escala (linear ou bicúbica), nitidez, FXAA, scanlines e efeitos CRT.
- Um único `htruck_recomp.exe` com o original embutido, que abre o jogo sozinho.
- Painel de configurações aberto com **F5**.

### Configurações (pressione F5 no jogo)
Pressione **`F5`** durante o jogo (nos menus ou na corrida) para abrir ou fechar o painel de configurações (em inglês).
As escolhas ficam salvas em `recomp_opcoes.ini`, ao lado do executável. As opções são as da tabela acima.

### Como compilar e jogar
Requisitos: Windows, **MinGW de 32 bits** (gcc com `-m32`), Python 3 e `objdump`.

1. Coloque a ISO do jogo (qualquer `*.iso`) na pasta do projeto.
2. Rode `build_and_run.bat`: ele extrai a ISO em `Game\`, traduz o `HTruck.exe`, compila e executa. O log fica em `recomp_log.txt`.
3. Depois use `JOGAR.bat` ou abra `htruck_recomp.exe`. `EMPACOTAR.bat` monta uma pasta pronta para jogar.

Projeto de fã, sem vínculo com os detentores dos direitos do jogo. Licença: ainda não definida.
