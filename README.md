# Hard Truck: Road to Victory — recompilação estática para Windows moderno

Projeto de **recompilação estática** do jogo *Hard Truck: Road to Victory* (1999, `HTruck.exe`, x86 de 32 bits).
Em vez de usar um emulador ou um "wrapper", o executável original é **desmontado e traduzido para C**, e esse C é
compilado como um programa nativo de 32 bits que roda no Windows atual. As bibliotecas DirectDraw, Direct3D 6,
DirectInput e DirectSound do próprio Windows são chamadas diretamente pelo código recompilado.

> **Este repositório não contém o jogo.** Nenhum arquivo do jogo (ISO, `HTruck.exe`, dados, texturas, sons) nem o
> código C ou a desmontagem gerados a partir dele estão aqui. Você precisa da sua própria cópia legítima do jogo
> e o código recompilado é gerado no seu computador. Use apenas com uma cópia que você possui.

## O que já funciona
- Nos testes do autor (Windows 10/11 de 64 bits), o jogo abre, roda a velocidade normal e permite entrar na corrida; menus, física do caminhão, terreno, placas e chuva (opção *Drops* do menu Efeitos) funcionaram. Não há garantia de que funcione em outros computadores.
- Menu de opções com a tecla **F5**: tela (4:3 / esticada / pixel perfeito), efeitos CRT e scanlines
  (com e sem curvatura de monitor), suavização FXAA, filtro de texturas (anisotrópico) e antisserrilhamento do 3D.
- Camada de apresentação em **DirectX 11** (experimental, opt-in): o jogo desenha numa superfície comum e cada quadro
  é mostrado por uma janela DirectX 11. Menus em janela e corrida em tela cheia.
- Executável único `htruck_recomp.exe`, que contém o original embutido e abre o jogo sozinho (sem `.bat`).

## Configurações (menu F5) / Settings menu (F5)
**Pressione `F5` durante o jogo** (menu ou corrida) para abrir ou fechar o painel de configurações. O painel está em inglês.
As escolhas ficam salvas em `recomp_opcoes.ini`, ao lado do executável.

**Press `F5` while the game is running** (in the menus or during a race) to open or close the settings panel. The panel is in English.
Your choices are saved in `recomp_opcoes.ini`, next to the executable.

| Opção / Option | O que faz / What it does |
|---|---|
| Use DirectX 11 | Liga a camada DirectX 11 (vale ao abrir o jogo de novo) / enables the DirectX 11 layer (applies on next start) |
| Screen | 4:3 com barras pretas, esticada ou pixel perfeito / 4:3 with black bars, stretched or pixel perfect |
| Screen effect | Scanlines e CRT (plano ou curvo) / scanlines and CRT (flat or curved) |
| Image smoothing - FXAA | FXAA leve / light FXAA |
| Sharpness, Image scaling | Nitidez e escala bicúbica / sharpening and bicubic scaling |
| 3D texture filtering | Filtro anisotrópico 2x a 16x / anisotropic filtering 2x to 16x |
| 3D anti-aliasing | Antisserrilhamento do 3D, se o driver aceitar / 3D anti-aliasing, if the driver supports it |


## Como compilar e jogar
Requisitos: Windows, **MinGW de 32 bits** (gcc com `-m32`; por exemplo winlibs "Win32" ou `mingw-w64-i686-toolchain` no MSYS2),
Python 3 e `objdump` (vem com o MinGW/binutils).

1. Coloque a ISO do jogo na pasta do projeto (qualquer `*.iso`).
2. Rode `build_and_run.bat`. Ele extrai a ISO, monta a instalação mínima em `Game\`, desmonta e traduz o `HTruck.exe`
   (`lift.py`), compila e executa. O log fica em `recomp_log.txt`.
3. Depois use `JOGAR.bat` ou abra `htruck_recomp.exe` direto.
4. `EMPACOTAR.bat` monta uma pasta pronta para jogar (`htruck_recomp.exe` + `Game`).

Opções do build: `/regen` (refaz o C a partir do exe), `/32`, `/full`, `/ck` — veja o cabeçalho do `build_and_run.bat`.

## Como funciona
- `lift.py` lê a desmontagem do `HTruck.exe` e gera código C: registradores, flags e a pilha x87 viram globais C.
  A memória do jogo fica nos mesmos endereços de 32 bits do original (imagem em `0x400000`).
- `runtime/runtime.c` carrega o PE, implementa as chamadas à API do Windows (os *shims*), despacha chamadas indiretas,
  faz a ponte com DirectDraw/Direct3D e contém o menu F5.
- `runtime/winshim.c` — janelas, mensagens, mouse e recursos. `runtime/embed.c` — embute o exe original.
- `runtime/dx11.c` — camada de apresentação em DirectX 11 (escala, scanlines, CRT, FXAA). `dx11_base.c` é a versão
  básica usada se a completa não compilar; `dx11_stub.c` desliga o DirectX 11 se nenhuma compilar.
- `tools/` — scripts auxiliares (ícone, ajuste do `truck.ini`, geração dos shims). `tools/mock/` é um cabeçalho
  falso do Windows usado só para checar a sintaxe fora do Windows.

## Estado e próximos passos
- **Etapa 1 (feita):** apresentação em DirectX 11 com escala e efeitos.
- **Etapa 2 (planejada):** o DirectX 11 desenhar o 3D (antisserrilhamento e anisotrópico reais), mantendo o caminho
  antigo como alternativa.
- Histórico detalhado das versões (v1–v49): [`docs/HISTORICO.md`](docs/HISTORICO.md).

## Observações
- Sempre que algo falha, `recomp_log.txt` traz o que aconteceu; as linhas `[dx11]` dizem se o DirectX 11 ligou.
- Projeto de fã, sem vínculo com os detentores dos direitos do jogo.
- Licença do código deste repositório: ainda não definida.
