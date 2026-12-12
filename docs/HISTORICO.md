# Hard Truck: Road to Victory - recompilacao estatica (x86-32 -> C)

Marco 2: o tradutor funciona e o codigo recompilado ja executa o inicio do runtime do jogo.
Ainda NAO ha jogo jogavel: faltam as ~400 APIs importadas (so ~40 estao implementadas) e a ponte
de DirectDraw/Direct3D/DirectInput/DirectPlay.

## Uso rapido (tudo numa pasta)
1. Descompacte este projeto e coloque a ISO do jogo (qualquer *.iso) na mesma pasta do build_and_run.bat.
2. Rode build_and_run.bat. Ele extrai a ISO para Game\CD, monta a instalacao minima em Game\, escolhe o HTruck.exe original (hash conferido),
   compila e executa dentro de Game\. O log fica em recomp_log.txt.

## Pipeline
1. `objdump -d -M intel,intel-mnemonic --no-show-raw-insn HTruck.exe > orig.asm`   (binutils/MinGW)
2. `python3 lift.py orig.exe orig.asm out`  -> gera out/gen_*.c (4231 funcoes), out/report.txt
3. Compilar: Linux `./build.sh` (teste) | Windows `cmake -B build -G Ninja && cmake --build build`
4. Executar com o HTruck.exe ORIGINAL da ISO ao lado, copiado como `HTruck_original.exe`.
   `RECOMP_TRACE=1` mostra as APIs chamadas; `RECOMP_TRACE_FN=1` mostra cada funcao e checa o balanco da pilha.

## Como funciona
- Registradores/flags/x87 sao globais C; a memoria do guest e a memoria real nos mesmos enderecos de 32 bits
  (imagem em 0x400000, pilha em 0x30000000, heap em 0x40000000, VirtualAlloc em 0x50000000).
- CALL empilha o endereco de retorno e chama a funcao C; RET desempilha. Chamadas indiretas passam por call_guest().
- Imports viram stubs em 0x7e000000+; cada API e um "shim" (runtime.c) que le argumentos da pilha do guest.

## Falta (proximos marcos)
- Shims das APIs restantes (Win32 de janela/GDI/arquivo/thread) com tabela de assinaturas (nargs) e encaminhamento ao host.
- Trampolins de callback (WndProc, DlgProc, timers, threads) para o codigo do guest.
- Ponte COM de DirectDraw/Direct3D/DirectInput/DirectPlay/DirectSound (objetos 64-bit nao cabem em ponteiros de 32 bits).
- Cobertura do tradutor: ~200 instrucoes nao traduzidas (quase todas lixo de dados na area de codigo), MMX (movd/movq/emms), fnsave/frstor.


## Build de 32 bits (importante)
O jogo agora e recompilado como programa **de 32 bits** (`gcc -m32`). Assim DirectDraw 4, Direct3D 3, DirectInput,
DirectSound e DirectPlay *reais* do Windows sao chamados direto pelo codigo recompilado (mesmos ponteiros e structs do guest),
sem proxies. O `build_and_run.bat` testa se o seu gcc suporta `-m32`; se nao, ele explica como instalar um MinGW i686
(winlibs "Win32" ou `mingw-w64-i686-toolchain` no MSYS2). Os objetos ficam em `obj32\`.

## Opcoes de desempenho (v14)
- `build_and_run.bat /32`  : pede modo de video de 32 bits (desliga a emulacao de 16 bits do Windows, que custa ~1,2 ms por Blt). Pode mudar as cores se o jogo nao suportar 32 bits.
- `build_and_run.bat /full` : corrige as flags de SetCooperativeLevel para tela cheia exclusiva de verdade.
- Combine: `build_and_run.bat /32 /full`. Sem opcoes, o comportamento e o da v13.

## v15
- timeGetTime agora tem precisao de 1 ms (antes usava GetTickCount, que so muda a cada ~15,6 ms: o jogo calculava dt=0 e a fisica virava NaN).
- Blt com chave de cor (letras/sprites do menu de condicao, F1/F2/F3) feito por software em superficies de memoria de sistema (Lock/copia/Unlock), evitando ~1,25 ms por Blt. `HT_NOSW=1` desliga.

## v16
- Blt colorkey por software agora trava o destino UMA vez por sequencia de Blts e guarda as letras/icones em cache (o custo de ~1-2 ms era por chamada/superficie).
- COLORKEYENABLE das texturas 3D e forcado a 0 (teste para os buracos no terreno). `/ck` volta ao comportamento original.
- O log mostra `[ck] SetColorKey` (quais texturas/superficies recebem chave de cor).

## v17
- Chave de cor por textura: o estado COLORKEYENABLE so e ligado quando a textura ligada recebeu SetColorKey (letreiros EXIT/TRUCK voltam a ficar transparentes, terreno continua inteiro).
- JOGAR.bat: abre o jogo recompilado sem recompilar (use este em vez de abrir HTruck.exe da pasta Game, que e o jogo ORIGINAL e roda lento).

- v18: diagnostico da chuva: o log passa a listar os desenhos 3D por viewport/blend/textura ([draw] relatorio).

- v19: sonda da chuva: o log mostra [chuva] quantas vezes as funcoes de chuva do jogo rodam e o estado do objeto.

- v20: corrigida lentidao causada pela sonda v19 (log enorme); sonda da chuva mostra os desenhos logo apos a funcao de chuva.

- v21: sonda da chuva lista quais metodos da classe de chuva rodam.

## v29
- A chuva (gotas) depende da opcao "Drops" do menu Efeitos (bit 2 de [EFFECTS] eff= no Game\truck.ini). O log mostrou eff=973 (Drops desligado); os .bat agora ligam esse bit a cada inicio (tools\fixeff.ps1).

## v30 - menu F5
- F5 abre/fecha um menu (com mouse): Tela (janela sem borda 4:3 / esticada / upscale inteiro), filtro de texturas (linear, anisotropico 2x-16x) e antisserrilhamento de bordas. Escolhas em recomp_opcoes.ini.
- "Tela" vale na proxima abertura (usa o modo janela do jogo, com imagem escalada e mouse ajustado). Filtro/AA valem na hora.
- Capturas e relatorios de diagnostico agora so com a variavel HT_DIAG.

## v33
- Tela escalada/janela sem borda removida: o modo janela do jogo (ddraw=on) exige desktop de 256 cores e dava "can not set palette". Volta com o DirectX 11.

## v34
- Modo DirectX 11: se DDraw.dll (dgVoodoo2) estiver ao lado do exe, as chamadas DirectDraw/Direct3D passam direto. Ver LEIA-ME_DIRECTX11.txt.

## v35
- Removido o modo dgVoodoo. Novo: mapa de uso da API DirectDraw/Direct3D no log ([api] e [api-uso]), base para o renderizador DirectX 11 proprio.

## Empacotar
- EMPACOTAR.bat cria HardTruck.exe (iniciador sem .bat) e a pasta/zip pronta para jogar.

## v36
- htruck_recomp.exe aberto direto (sem argumentos) vira iniciador: prepara o jogo e grava recomp_log.txt na propria pasta.

## v37
- O painel de opcoes (tecla F5) agora abre no centro da tela do jogo, recalculado a cada vez que e aberto.
- htruck_recomp.exe passou a conter o HTruck.exe original dentro dele (embutido na compilacao por build_and_run.bat) e o icone do jogo (precisa de windres, que vem com o gcc/MinGW; se faltar, so o icone fica de fora).
- Para jogar so e preciso htruck_recomp.exe + pasta Game. HardTruck.exe e HTruck_original.exe nao sao mais necessarios no pacote (EMPACOTAR.bat ja nao os copia).
- Para este exe embutir o original e preciso rodar build_and_run.bat de novo (compilar de novo).

## v38
- Corrigido o encerramento ao entrar na corrida: o relatorio de diagnostico "[vista]/[chuva]" lia memoria sem checar e causava acesso invalido (erro 0xc0000005 em leitura 0x7fff003b). Agora so roda com a variavel HT_DIAG.

## v39 - DirectX 11 (etapa 1, experimental)
- Menu F5: caixa "Usar DirectX 11" (vale ao abrir o jogo de novo), "Tela" (4:3 / esticada / pixel perfeito) e "Efeito de tela" (scanlines, CRT, CRT + scanlines).
- Com a caixa marcada o jogo desenha numa superficie comum (sem tela cheia exclusiva) e cada quadro e mostrado por uma janela DirectX 11 (runtime/dx11.c). O mouse e ajustado para a area desenhada.
- Se dx11.c nao compilar, build_and_run.bat avisa (obj32\dx11_erro.txt) e usa runtime/dx11_stub.c: o jogo segue pelo modo antigo.
- Se o jogo nao terminar normalmente com o DirectX 11 ligado, na proxima abertura ele e desligado sozinho (recomp_opcoes.ini: dx11_estado).
- O log ficou menor: o mapa de uso da API so liga com a variavel HT_API.

## v40
- Ao abrir htruck_recomp.exe, copias antigas do jogo que ficaram travadas sao encerradas.
- DirectX 11: se nenhum quadro aparecer em 12 s, desliga a opcao e encerra com aviso. Linhas `[dx11] diag` no log.

## v41
- DX11: Blt recusado (E_NOTIMPL) na superficie comum agora e feito por software (preenchimento e copia).

## v42
- DX11: Blt com ROP na superficie comum vira copia simples; mais diagnosticos.

## v43
- DX11: superficies fora da tela sem formato sao forcadas a 8 bits (modo simulado).

## v44
- DX11: janela mantida sem borda cobrindo o monitor (o jogo a redimensionava).

## v45
- DX11: menus em janela (centralizada); tela cheia so na corrida.

## v46
- DX11: CRT plano (sem curvatura) e plano+scanlines; suavizacao FXAA; bordas 3D da janela removidas; painel F5 com 5 opcoes. dx11.c com fallback dx11_base.c.

## v47
- Corrige "chamada para endereco nao recompilado": DLLs do Windows carregadas abaixo de 16 MB (ASLR) agora tambem sao tratadas como funcoes do host.

## v48
- Corrige o limite do v47: qualquer endereco dentro de uma DLL carregada (inclusive abaixo de 8 MB) e tratado como funcao do host.

## v49
- A trava de seguranca do DX11 so marca "iniciando" depois que o DX11 realmente ligou (uma falha do jogo antes disso nao desliga mais a opcao).

## v50
- EMPACOTAR.bat leva o recomp_opcoes.ini (opcoes do F5, incluindo DirectX 11) para o pacote e avisa se o htruck_recomp.exe esta mais antigo que o codigo.

## v51
- DX11: efeitos (CRT, scanlines, FXAA) so no jogo; desligados nos menus e (estimado pelas teclas F1-F4/ESC) nos menus da corrida.
- Camera pelo mouse (experimental, F5): o movimento do mouse vira as teclas Home/End/Del/PgDn que o jogo usa para a camera de perseguicao. Modos: desligada / com botao direito / sempre. Opcoes para inverter eixos.

## v52
- F4 nao conta mais como menu (so F1, F2, F3 e ESC desligam os filtros). Os filtros e a escala so valem em quadros com a cena 3D da corrida (>= 40 desenhos 3D por quadro); menus ficam sem efeitos.
- Camera pelo mouse refeita: envia as teclas Del/PgDn (horizontal) e Home/End (vertical) de verdade (SendInput), com velocidade proporcional ao movimento do mouse.

## v53
- Menus, letras e HUD ficam acima dos filtros: o programa guarda a cena 3D antes dos desenhos 2D e so ela recebe CRT/scanlines/FXAA; o resto do quadro e mostrado sem filtro (runtime/dx11.c: dx11_frame2). F1-F4/ESC nao ligam/desligam mais o filtro. Se a cena ainda desenhar depois dos 2D, o filtro vale no quadro todo (log: [efeitos] menus e letras acima dos filtros).

## v54
- CRT plano: sem escurecimento de cantos (o escurecimento so existe nos modos com curvatura, e limitado a 55% de brilho).

## v55
- DX11: FXAA leve/normal/forte, nitidez (nenhuma/leve/forte) e escala bicubica (nitida ou Mitchell). Painel F5 em duas colunas.

## v55b
- Resolucao interna do 3D (experimental): 2x, 3x, 4K, 5x e 8K (5760x4320) no painel F5; vale na proxima corrida. Se a superficie grande nao abrir, volta ao original sozinho.

## v55c
- Log mostra a opcao de resolucao interna (na troca e na criacao da tela 3D).

## v55d
- Painel F5 avisa que a resolucao interna so vale ao criar a tela da corrida.

## v55e
- Removida a opcao de resolucao interna (o DirectDraw antigo recusou a tela 3D ampliada). FXAA, nitidez e escala bicubica continuam.

## v55f
- Camera pelo mouse: tecla segurada por pelo menos 32 ms e repetida (como o auto-repeat do teclado), e log "[camera] estado" para diagnostico na corrida.

## v55g
- FXAA so leve; velocidade da camera pelo mouse (lenta..muito rapida, padrao rapida) no painel F5.

## v56
- Texturas em alta resolucao (experimental): o jogo cria texturas 2x ou 4x maiores e a imagem original e ampliada (Catmull-Rom, com cuidado na chave de cor) quando o jogo termina de escreve-la. Opcao no F5; estado "tex_estado" desliga sozinha se o jogo travar.

## v56b
- Texturas ampliadas: descarta entradas antigas quando o endereco de uma superficie e reaproveitado (suspeita da falha ao sair da corrida) e valida o tamanho no Lock; corrige quebra de linha nas mensagens do log.

## v57
- Removida a opcao de texturas ampliadas (2x/4x): saiu do painel F5 e fica sempre desligada.

## v58
- Painel F5 em ingles. Removida a camera pelo mouse (opcao, velocidade e inversoes); fica sempre desligada.
