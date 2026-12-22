# Slideshow Arena

**🇵🇹 Português** · [🇬🇧 English](#english)

<p align="center"><img src="docs/images/animation.gif" alt="Slideshow Arena: imagens a passar com várias transições" width="520"></p>

Plugin FFGL (fonte) para **Resolume Arena / Avenue 7** que passa **imagens e vídeos em slideshow**, com transições e música. Tem as opções do slideshow do [Multi-Monitor Player](https://github.com/tiagoventura7/multi-monitor-player), dentro de um clip do Resolume.

Funciona em **Windows 10/11 (64-bit)** e **macOS 10.15 ou mais recente (Apple Silicon e Intel)**. Não precisa de conta, licença nem internet.

![Painel do Slideshow Arena com a lista de imagens, as opções e a música](docs/images/panel.png)

<sub>As imagens desta página são o output real do plugin e o seu painel, gerados pelo host de teste do repositório com imagens de exemplo.</sub>

## Instalação

Descarrega o zip na página [Releases](../../releases). Há duas versões do mesmo plugin: **Slideshow Arena** (parâmetros em inglês) e **Slideshow Arena PT** (parâmetros em português). Instala a que preferires, ou as duas.

**Windows:** copia `SlideshowArena.dll` e/ou `SlideshowArena-PT.dll` para `Documentos\Resolume Arena\Extra Effects` e reinicia o Resolume.

**macOS:** copia `SlideshowArena.bundle` e/ou `SlideshowArena-PT.bundle` para `~/Documents/Resolume Arena/Extra Effects` e reinicia o Resolume. Se o macOS bloquear o plugin, corre no Terminal:

```sh
xattr -dr com.apple.quarantine ~/Documents/Resolume\ Arena/Extra\ Effects/SlideshowArena*.bundle
```

## Começar

1. No Resolume, arrasta **Sources → Slideshow Arena PT** para um clip e dispara-o.
2. Carrega em **Abrir painel**. O painel abre no browser deste computador.
3. **Adicionar ficheiros** ou **Adicionar pasta**. Também podes arrastar ficheiros para a página: o plugin guarda uma cópia em `Documentos/SlideshowArena/Media`.

Sem painel: em **Pasta (escolhe 1 fich.)** escolhe uma imagem qualquer, e o clip passa a mostrar a pasta inteira. Os ficheiros que juntares à pasta entram sozinhos.

### Vários slideshows

**Slideshow numero** (1 a 99) escolhe a lista. Cada número é uma lista guardada em `Documentos/SlideshowArena`. Dois clips com o mesmo número mostram a mesma lista; para listas diferentes, usa números diferentes. As listas não ficam dentro da composição: em **Exportar** e **Importar** levas uma lista para outro computador (os caminhos dos ficheiros têm de existir lá). **Importar** também lê presets do Multi-Monitor Player que tenham um slideshow.

## Opções

| Opção | O que faz |
|---|---|
| **Duração da imagem** | 0,5 s a 60 min. Os vídeos passam inteiros |
| **Tempo de transição** | 0 a 30 s (no máximo metade do ficheiro mais curto) |
| **Tipo de transição** | Fundido, dissolver, cortina ← →, deslizar ← →, círculo, corte seco |
| **Ajustar ao total** | Calcula a duração das imagens para a lista durar esse tempo |
| **Ajustar ao áudio** | O mesmo, com a duração da música |
| **Aleatório** | Baralha a lista em cada volta |
| **Repetir a lista** | Desligado: para no último ficheiro |
| **Iniciar ao disparar** | Desligado: mostra a primeira imagem e espera pelo Play |
| **Ao disparar** | Recomeçar do início ou continuar onde estava |
| **Resolução** | A da composição, um formato fixo ou à medida |
| **Fundo** | Preto ou transparente, à volta das imagens que não enchem o ecrã |

![Os 8 tipos de transição](docs/images/transitions.png)

**Play / Pausa, Seguinte, Anterior, Recomecar** e todas as opções podem ser mapeados por MIDI, OSC ou teclado. No painel, duplo clique num ficheiro mostra-o logo.

### Efeitos por ficheiro

Botão direito num ficheiro da lista (ou em vários selecionados), ou **Editor individual**: rodar, redimensionar (5 a 400 %), aspeto (ajustar, preencher, esticar, centrar no tamanho original) e espelho horizontal ou vertical. O output muda na hora.

![Efeitos por ficheiro](docs/images/effects.png)

<img src="docs/images/editor.png" alt="Editor individual" width="720">

### Música

A lista de áudio toca em sequência enquanto o clip está ligado, com volume, repetição e escolha da saída de som. **O som sai diretamente numa placa de som do computador**, porque o Resolume não recebe áudio de plugins FFGL: não passa pelo mixer do Resolume. Os vídeos do slideshow passam sem som, como no Multi-Monitor Player.

### Converter para MP4

Com o [ffmpeg](https://ffmpeg.org) instalado, o painel grava o slideshow (imagens, transições, efeitos e música) num MP4 em `Documentos/SlideshowArena/Exports`, para arrastares para o Resolume. O fundo do MP4 é sempre preto.

## Formatos

- **Imagens:** JPG, PNG, BMP, WebP, TIFF, TGA, HEIC (se o sistema o abrir). As fotografias aparecem direitas (EXIF).
- **Vídeos:** o que o sistema souber ler: MP4 e MOV em H.264 funcionam nos dois sistemas; WMV, AVI, MKV e WebM dependem do sistema. GIF animado também.
- **Áudio:** MP3, WAV, FLAC, OGG, AAC/M4A e, conforme o sistema, WMA, AIFF e Opus.

Se tiveres o ffmpeg instalado, o plugin usa-o para o que o sistema não conseguir abrir. Os clips DXV do Resolume não são suportados. No Windows N é preciso o Media Feature Pack para os vídeos.

## Se algo não funcionar

**O painel não abre no browser:** carrega em **Abrir painel** com o clip ligado e depois abre `Painel - Panel.html`, na pasta `Documentos/SlideshowArena`. Serve enquanto o Resolume estiver aberto.

Um ficheiro que não se consegue ler aparece assinalado na lista e é saltado. O registo está em `%TEMP%\SlideshowArena.log` (Windows) ou `~/Library/Logs/SlideshowArena.log` (macOS). O painel só responde a este computador e só abre a partir do Resolume.

---

<a id="english"></a>
# Slideshow Arena (English)

FFGL source plugin for **Resolume Arena / Avenue 7** that plays **images and videos as a slideshow**, with transitions and music. It has the options of the [Multi-Monitor Player](https://github.com/tiagoventura7/multi-monitor-player) slideshow, inside a Resolume clip.

Runs on **Windows 10/11 (64-bit)** and **macOS 10.15 or later (Apple Silicon and Intel)**. No account, license or internet needed.

![Slideshow Arena panel with the menu of one file](docs/images/panel-en.png)

<sub>The pictures on this page are the plugin's real output and panel, made by the repository's test host with sample images.</sub>

## Install

Download the zip from [Releases](../../releases). There are two builds of the same plugin: **Slideshow Arena** (English parameters) and **Slideshow Arena PT** (Portuguese parameters). Install either or both.

**Windows:** copy `SlideshowArena.dll` and/or `SlideshowArena-PT.dll` to `Documents\Resolume Arena\Extra Effects` and restart Resolume.

**macOS:** copy the `.bundle` files to `~/Documents/Resolume Arena/Extra Effects` and restart Resolume. If macOS blocks the plugin, run in Terminal:

```sh
xattr -dr com.apple.quarantine ~/Documents/Resolume\ Arena/Extra\ Effects/SlideshowArena*.bundle
```

## Getting started

1. In Resolume, drag **Sources → Slideshow Arena** to a clip and trigger it.
2. Click **Open Panel**. The panel opens in this computer's browser.
3. **Add files** or **Add folder**. You can also drop files on the page: the plugin keeps a copy in `Documents/SlideshowArena/Media`.

Without the panel: in **Folder (pick a file)** choose any image, and the clip shows its whole folder. Files added to the folder later join in by themselves.

### Several slideshows

**Slideshow Number** (1 to 99) selects the list. Each number is a list saved in `Documents/SlideshowArena`. Two clips with the same number show the same list; use different numbers for different lists. The lists are not stored in the composition: **Export** and **Import** take one to another computer (the file paths must exist there). **Import** also reads Multi-Monitor Player presets that contain a slideshow.

## Options

| Option | What it does |
|---|---|
| **Image Duration** | 0.5 s to 60 min. Videos play in full |
| **Transition Time** | 0 to 30 s (at most half of the shortest file) |
| **Transition Type** | Fade, dissolve, wipe left/right, slide left/right, circle open, cut |
| **Total Time Fit** | Works out the image duration so that the list lasts that long |
| **Audio Time Fit** | The same, with the length of the music |
| **Shuffle** | A new order on every pass |
| **Loop The List** | Off: stops on the last file |
| **Auto Start** | Off: shows the first image and waits for Play |
| **On Trigger** | Restart from the beginning or continue |
| **Resolution** | The composition's, a fixed format or a custom size |
| **Background** | Black or transparent, around images that do not fill the screen |

![The 8 transition types](docs/images/transitions.png)

**Play / Pause, Next, Previous, Restart** and every option can be mapped to MIDI, OSC or the keyboard. In the panel, double-click a file to show it at once.

### Effects per file

Right-click a file in the list (or several selected ones), or open the **Individual editor**: rotate, resize (5 to 400 %), aspect (fit, fill, stretch, centre at original size) and horizontal or vertical mirror. The output follows immediately.

![Effects per file](docs/images/effects.png)

### Music

The audio list plays in sequence while the clip is connected, with volume, looping and a choice of sound output. **The sound goes straight to a sound device of the computer**, because Resolume does not take audio from FFGL plugins: it does not pass through Resolume's mixer. Videos in the slideshow play silently, as in Multi-Monitor Player.

### Convert to MP4

With [ffmpeg](https://ffmpeg.org) installed, the panel renders the slideshow (images, transitions, effects and music) to an MP4 in `Documents/SlideshowArena/Exports`, ready to drag into Resolume. The MP4's background is always black.

## Formats

- **Images:** JPG, PNG, BMP, WebP, TIFF, TGA, HEIC (when the system opens it). Photos are shown upright (EXIF).
- **Videos:** what the system can read: H.264 MP4 and MOV work on both; WMV, AVI, MKV and WebM depend on the system. Animated GIF too.
- **Audio:** MP3, WAV, FLAC, OGG, AAC/M4A and, depending on the system, WMA, AIFF and Opus.

When ffmpeg is installed, the plugin uses it for whatever the system cannot open. Resolume's DXV clips are not supported. Windows N needs the Media Feature Pack for videos.

## If something goes wrong

**The panel does not open in the browser:** click **Open Panel** with the clip connected, then open `Painel - Panel.html` in the `Documents/SlideshowArena` folder. It works while Resolume is open.

A file that cannot be read is marked in the list and skipped. The log is in `%TEMP%\SlideshowArena.log` (Windows) or `~/Library/Logs/SlideshowArena.log` (macOS). The panel answers only to this computer and opens only from Resolume.

## Build

```sh
cmake -S . -B build              # Windows: -A x64   macOS: -G Xcode
cmake --build build --config Release
```

Tests: add `-DSSA_BUILD_TESTS=ON`, then run `core_tests`, `media_tests tests/media` and, inside `tests/`, `test_host <plugin> 640 480 smoke.txt` (see `.github/workflows/build.yml`). The images of this page: `tools/docs/make_images.sh`. GitHub Actions builds and tests both systems; a commit with `[release]` in its message publishes the version in `CMakeLists.txt`.

Third-party code: FFGL SDK, stb, miniaudio, libwebp, JSON for Modern C++, GLEW, DejaVu. See `THIRD_PARTY_NOTICES.md`.
