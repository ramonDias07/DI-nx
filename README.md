# DI-nx — Dead Island para Nintendo Switch

Port homebrew não oficial de **Dead Island** para Nintendo Switch, a partir da edição de Xbox 360 (GOTY). O ReXGlue
recompila o código PowerPC do jogo para ARM64, e o desenho usa o **reNut**, um renderizador no nível do Direct3D sobre
deko3d, na versão da [renut_nx_ultimate_base](https://github.com/ChanseyIsTheBest/renut_nx_ultimate_base).

> [!NOTE]
> **Release atual: [v1.0.1](https://github.com/ramonDias07/DI-nx/releases/tag/v1.0.1)** (correções). NRO com PGO + LTO,
> 30 FPS no portátil. Precisa do instalador da release e do seu próprio disco de Xbox 360 (Dead Island GOTY).

[Instalação](#instalação) · [Estado](#estado-do-port) · [Créditos](#créditos-e-referências) · [English overview](#english-overview)

## Créditos e referências

**Como eu trabalho:** na verdade sou mais um Dr. Frankenstein. Pego técnicas e partes de vários ports, encaixo e crio o que ainda falta para cada jogo rodar. Os maiores ganhos vêm de quem cria do zero: **ChanseyIsTheBest** (a base renut_nx, por trás de quase todos os ports novos de 360) e **StevensND** (NFSMW-NX, LM-NX, Gears-NX e anos de mods e patches de 60 fps para Switch). Sem eles, quase nada aqui rodaria tão bem, nem chegaria aqui tão rápido. Obrigado! Este port é feito sobre a renut_nx_ultimate_base do ChanseyIsTheBest, com a camada Horizon do SDK que veio do NFSMW-NX do StevensND.

> **How I work:** honestly, I'm more of a Dr. Frankenstein. I take techniques and pieces from many ports, fit them together, and create whatever is still missing for each game to run. The biggest gains come from people who build things from scratch: **ChanseyIsTheBest** (the renut_nx base behind almost all the new 360 ports) and **StevensND** (NFSMW-NX, LM-NX, Gears-NX, and years of Switch mods and 60 fps patches). Without them, almost nothing here would run as well as it does, or get here so fast. Thank you! This port is built on ChanseyIsTheBest's renut_nx_ultimate_base, with the Horizon SDK layer from StevensND's NFSMW-NX.

### Jogo original

- **Dead Island** foi desenvolvido pela **Techland** e publicado pela **Deep Silver** (2011).

O jogo, os personagens, a arte, a música, as vozes e o design pertencem aos seus donos e às equipes que os criaram. Se
você gosta deste port, apoie as versões oficiais.

### Port e ferramentas

- **ChanseyIsTheBest** pela [renut_nx_ultimate_base](https://github.com/ChanseyIsTheBest/renut_nx_ultimate_base), a base
  deste port, e pelo [renut-nx](https://github.com/ChanseyIsTheBest/renut-nx).
- **masterspike52** pelo [reNut](https://github.com/masterspike52/reNut), o renderizador no nível do Direct3D.
- **StevensND** pelo [nfsmw-nx](https://github.com/StevensND/nfsmw-nx), de onde vem a camada Horizon do SDK usada pela
  base.
- **Tom Clay e colaboradores do Xenia** pelo [ReXGlue SDK](https://github.com/rexglue/rexglue-sdk) (com código de
  kernel, XAM e GPU herdado do [Xenia](https://xenia.jp)), e **hedge-dev** pelo
  [XenosRecomp](https://github.com/hedge-dev/XenosRecomp).
- **NebadasSwifty** pelo [masseffect-nx](https://github.com/nebadasSwifty/masseffect-nx) (estrutura do `app/`).
- **madelrandel-blip** pelo [NFSMW Recompiled](https://github.com/madelrandel-blip/NFSMW-Recompiled), o projeto de
  recompilação de onde os ports acima partiram.
- **BanhMi93P** pelas correções do [sleeping-dogs-nx](https://github.com/BanhMi93P/sleeping-dogs-nx) e do
  [dmc_devil-nx](https://github.com/BanhMi93P/dmc_devil-nx) que estão na base.
- **devkitPro** pela toolchain do Switch (devkitA64, libnx, deko3d) e **fincs** pelo [uam](https://github.com/devkitPro/uam).
- Ferramentas do instalador: [SPIRV-Cross](https://github.com/KhronosGroup/SPIRV-Cross),
  [DirectX Shader Compiler](https://github.com/microsoft/DirectXShaderCompiler), [zstd](https://github.com/facebook/zstd),
  [xxHash](https://github.com/Cyan4973/xxHash), [libmspack](https://github.com/kyz/libmspack),
  [LLVM-MinGW](https://github.com/mstorsjo/llvm-mingw).
- O menu do port e várias correções vêm dos meus outros ports: [LP3-nx](https://github.com/ramonDias07/LP3-nx), LP2-nx
  e [TD-nx](https://github.com/ramonDias07/TD-nx).

Todos os projetos de origem e suas licenças estão em [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## Instalação

Baixe a [release v1.0.1](https://github.com/ramonDias07/DI-nx/releases/tag/v1.0.1). Quem já tem a v1.0.0 não precisa refazer tudo: os passos estão no texto da release.

| O que | Para quê |
| --- | --- |
| `di-nx-v1.0.1.zip` | `switch/di-nx/di-nx.nro`, `di.toml` (configuração recomendada, logs desligados), `di_padrao.toml` (o que o **RESTORE DEFAULTS** do menu carrega), `README.txt` |
| `di-nx-installer-v1.0.1.zip` | Instalador para Windows: gera `game_root/`, `deko3d_glsl.bin` e os shaders já compilados (`deko3d_shaders_f77247.bin` e `.idx`) a partir do seu próprio dump do disco. |

1. Copie a pasta `switch` do `di-nx-v1.0.1.zip` para a raiz do cartão SD.
2. No PC com Windows, rode o instalador com o seu dump do disco de Xbox 360 de **Dead Island Game of the Year Edition**
   (Title ID `4B4D07DF`, `default.xex` 0.0.0.4, sem title update). Os passos estão no `README.txt` do instalador.
3. Copie a pasta `switch` gerada para o SD, juntando com a do passo 1.
4. Abra o `di-nx.nro` com RAM cheia (forwarder ou title takeover).

Nada do jogo vem no repositório nem nas releases.

**Menu do port:** `+` e `−` juntos: resolução, limite de FPS, motion blur, distância de visão, SHADOWS,
OBJECT SHADOWS, aviso de shaders (SHADER HOLD), controles, clock (CPU/GPU boost), contador de FPS, RESTORE DEFAULTS e
FACTORY SETTINGS.

### ⚡ Quer mais desempenho? Use o boost automático

Aperte `+` e `−` juntos para abrir o menu do port. Os boosts só ligam quando o jogo pesa e desligam sozinhos.

| Opção | Padrão | Até |
| --- | --- | --- |
| CPU BOOST | 1428 MHz | 1785 MHz |
| GPU BOOST | 614 MHz | 768 MHz |

Valores maiores gastam mais bateria e esquentam mais o console.

## Estado do port

| Área | Estado (v1.0.1, testada no Switch) |
| --- | --- |
| Progresso | Jogável. Single player do início ao gameplay. |
| Desempenho | 30 FPS (limite padrão) no portátil. NRO com PGO + LTO. Carregamentos mais rápidos (descompressão e cópia de memória nativas). |
| Resolução | Dinâmica no portátil: 720 → 675 → 630 → 585 → 540 conforme a carga; saída 720p com upscaler (nitidez ajustável). O boost de GPU só entra na resolução mais baixa. |
| Shaders | O instalador já compila no PC os shaders conhecidos. Shader novo no jogo: pausa "COMPILING NEW SHADERS" uma vez (pode ser desligada no menu, SHADER HOLD). |
| Conquistas | Grava `achievements/names.toml` (PortZone). |
| Online | Co-op / online não suportado. |
| Problemas conhecidos | Leves listras no vidro do carro abaixo de 720p. Raramente o jogo trava antes da tela de título: feche e abra de novo. Um shader que o instalador ainda não conhece pausa o jogo uma vez. |

## Compilar a partir do código

Não é necessário para jogar. Para compilar: Windows com a toolchain da renut_nx_ultimate_base (Python, CMake, Ninja,
LLVM, devkitPro), com a pasta da toolchain portátil na variável de ambiente `DI_TOOLCHAIN` (veja `tools/di_env.bat`), e
um dump próprio do disco (`default.xex` SHA-256
`6BF8AE2860FCEBAD12D6AB2B3ADC7625DD2FAEDC5D7AD9E0648D1298657B05CD`, Title ID `4B4D07DF`, versão 0.0.0.4). Veja
[docs/building.md](docs/building.md) (documentação da base) e [docs/renut_base_README.md](docs/renut_base_README.md).

## O que há no código

| Pasta | Conteúdo |
| --- | --- |
| `app/` | Camada do app e do jogo: manifesto do codegen, ganchos, ajustes do reNut para o jogo, menu do port e configuração. |
| `sdk/` | ReXGlue SDK com a camada Horizon (Switch) da base. |
| `shaders/` | Tradutor de shaders (XenosRecomp) da base. |
| `tools/` | Codegen e passes sobre o código gerado, build e censos de diagnóstico. |
| `dist/switch/` | O que vai para o cartão SD além do NRO. |
| `docs/` | Documentação da base e as capturas (`screenshots/`). |

## Capturas no Switch

Prints e vídeos da v1.0.0 num Switch físico (contador de FPS ligado no menu).

![Praia do resort](docs/screenshots/di-gameplay-1.jpg)
![Píer do resort](docs/screenshots/di-gameplay-2.jpg)

- [Gameplay 1](docs/videos/di-gameplay-1.mp4)
- [Gameplay 2](docs/videos/di-gameplay-2.mp4)

## Contribuições

Testes, sugestões e pull requests são bem-vindos. [Issues](https://github.com/ramonDias07/DI-nx/issues)

Se o projeto for útil, deixe uma estrela no GitHub para acompanhar o repositório.

## English overview

**DI-nx** is an unofficial Nintendo Switch homebrew port of **Dead Island** (Xbox 360, GOTY) built on
[renut_nx_ultimate_base](https://github.com/ChanseyIsTheBest/renut_nx_ultimate_base) (ReXGlue static recompilation and
the reNut Direct3D-level renderer on deko3d).

**Current release: [v1.0.1](https://github.com/ramonDias07/DI-nx/releases/tag/v1.0.1)** (bug fixes). PGO + LTO build,
30 FPS in handheld, dynamic resolution 720p → 540p with upscaler. Needs the release's installer and your own Xbox 360
disc dump of Dead Island GOTY (no title update). Co-op/online not supported. Known issues: light stripes on the car
glass below 720p; rarely, the game can freeze before the title screen
(close it and start it again); a shader the installer does not know yet pauses the game once.

### ⚡ Want more performance? Use the auto boost

Press `+` and `−` together to open the port menu. The boosts only turn on when the game is heavy, then turn off by themselves.

| Option | Default | Up to |
| --- | --- | --- |
| CPU BOOST | 1428 MHz | 1785 MHz |
| GPU BOOST | 614 MHz | 768 MHz |

Higher values use more battery and make the console warmer.

**Menu:** press `+` and `−` together.

**Building:** Windows with the renut_nx_ultimate_base toolchain (set `DI_TOOLCHAIN` to its portable folder, see
`tools/di_env.bat`) and your own disc dump (`default.xex` SHA-256 above, Title ID `4B4D07DF`). See
[docs/building.md](docs/building.md).

**Original game and legal notice.** *Dead Island* was developed by **Techland** and published by **Deep Silver**. This is
a non-commercial fan project. It is **not affiliated with or endorsed by** Techland, Deep Silver, Microsoft or Nintendo.
This repository contains no game code or assets: the game files and shaders are generated on your PC from your own disc.
Rights holders with a concern can open an issue, and the material will be reviewed or removed promptly.

## Apoio / Support

Se você curte o projeto e quiser apoiar / If you enjoy my work and want to support me:

[![ko-fi](https://ko-fi.com/img/githubbutton_sm.svg)](https://ko-fi.com/houndbrramon)

## Aviso legal

Este é um projeto de fãs, não oficial e sem fins lucrativos. **Não tem afiliação, patrocínio nem aprovação** da
Techland, Deep Silver, Microsoft ou Nintendo.

- *Dead Island* é marca de seus respectivos donos.
- *Xbox 360* é marca da Microsoft Corporation e *Nintendo Switch* é marca da Nintendo. Os nomes aparecem aqui só para
  indicar compatibilidade.
- Este repositório **não distribui** o jogo, seus executáveis, arquivos de dados, áudio, vídeo, texturas, shaders, código
  recompilado nem chaves. Para compilar, é preciso um disco original adquirido legalmente e um dump feito pela própria
  pessoa. Não peça nem compartilhe arquivos ou NROs que contenham dados do jogo.
- Titulares de direitos com alguma objeção podem abrir uma [issue](https://github.com/ramonDias07/DI-nx/issues). O
  material será revisto ou removido prontamente.

## Licenças

O código deste port segue a GPL-3.0, a mesma da renut_nx_ultimate_base. Os componentes de terceiros mantêm suas licenças
(veja [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)). A GPL-3.0 vale apenas para o código deste repositório e não
cobre o jogo original nem os dados extraídos dele. O dump, os executáveis do jogo, a recompilação gerada, os shaders e
caches derivados, os saves e os NROs gerados ficam no computador de quem compila.
