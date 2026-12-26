# Dropocalypse for the web

The page at <https://allenrobberson.github.io/dropocalypse/>. It runs the desktop app's own code in the browser: the renderer, shaders and logo loading from `linux/src`, the styles and audio analysis from `shared/`, and projectM for the MilkDrop presets, compiled to WebAssembly with [Emscripten](https://emscripten.org). A new or changed style in the Linux renderer shows up here by itself.

| Path | What it is |
|---|---|
| `site/` | The page: toolbar, sound sources, logos, recording. Plain HTML, CSS and JavaScript |
| `src/web_main.cpp` | The functions the page calls |
| `src/milkdrop_host_web.cpp` | projectM inside the page's one WebGL context |
| `build.sh` | Builds everything into `build/web` |
| `tests/smoke.mjs` | Opens the page in headless Chromium and checks every style and control |

The few places where WebGL 2 differs from desktop OpenGL are marked `__EMSCRIPTEN__` (C++) and `GL_ES` (shaders) in `linux/src`.

## Build and try it

```sh
web/build.sh                                  # needs Emscripten 4.0.10 (emsdk) on the PATH
python3 -m http.server -d build/web 8000      # then open http://localhost:8000
```

Opening `index.html` straight from the disk doesn't work: browsers only allow the sound and WebAssembly parts from a web address.

## Publishing

`.github/workflows/web.yml` builds and tests the page on pull requests, and publishes it to GitHub Pages when `main` changes.

## A new style

The style itself needs no work here, only a picture for the list: `node web/tests/smoke.mjs shots` saves one per style in `shots/styles`. Shrink it to 208 x 117 and save it as `site/thumbs/<style-name>.webp`, and raise the style count in `tests/smoke.mjs`.

## What the browser can't do

No phone remote, corner logos, 4K recording or folders of 20,000 presets. Sound from other programs needs Chrome or Edge on a computer, and the visitor picks what to share each time. Phones can use a music file or the microphone.

`site/demo.mp3` is made by `scripts/make-preview-track.py` (34 seconds), so no recorded music is used.
