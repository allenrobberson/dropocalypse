#!/usr/bin/env bash
# Builds the web version of Dropocalypse into build/web (a folder of plain files any web host,
# such as GitHub Pages, can serve). Needs Emscripten (emcmake and em++ on the PATH).
#
#   web/build.sh
#   python3 -m http.server -d build/web 8000     # then open http://localhost:8000
set -euo pipefail
cd "$(dirname "$0")/.."
OUT=build/web
WORK=build/web-work
mkdir -p "$OUT" "$WORK"

# projectM, at the same commit as the desktop apps.
COMMIT="$(sed -n 's/^COMMIT="\(.*\)"$/\1/p' scripts/build-projectm.sh)"
PM_SRC="$WORK/projectm-src"
PM="$WORK/projectm-$COMMIT"
if [ ! -f "$PM/lib/libprojectM-4.a" ]; then
  if [ "$(git -C "$PM_SRC" rev-parse HEAD 2>/dev/null)" != "$COMMIT" ]; then
    rm -rf "$PM_SRC"
    git init --quiet "$PM_SRC"
    git -C "$PM_SRC" remote add origin https://github.com/projectM-visualizer/projectm.git
    git -C "$PM_SRC" fetch --quiet --depth 1 origin "$COMMIT"
    git -C "$PM_SRC" checkout --quiet FETCH_HEAD
    git -C "$PM_SRC" submodule update --quiet --init --depth 1
  fi
  emcmake cmake -S "$PM_SRC" -B "$WORK/projectm-build" -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF \
    -DENABLE_PLAYLIST=OFF -DENABLE_SDL_UI=OFF -DBUILD_TESTING=OFF -DBUILD_DOCS=OFF \
    -DENABLE_SYSTEM_GLM=OFF -DENABLE_SYSTEM_PROJECTM_EVAL=OFF \
    -DCMAKE_INSTALL_PREFIX="$PWD/$PM"
  cmake --build "$WORK/projectm-build" --parallel
  cmake --install "$WORK/projectm-build"
fi

# stb, at the same commit as the Linux app.
STB_COMMIT="$(sed -n 's#.*nothings/stb/archive/\([0-9a-f]*\)\.tar\.gz.*#\1#p' linux/CMakeLists.txt)"
STB="$WORK/stb-$STB_COMMIT"
if [ ! -f "$STB/stb_image.h" ]; then
  mkdir -p "$STB"
  curl -fsSL "https://github.com/nothings/stb/archive/$STB_COMMIT.tar.gz" | tar xz -C "$STB" --strip-components=1
fi

mapfile -t PM_LIBS < <(find "$PM/lib" "$WORK/projectm-build" -name '*.a' | sort -u |
  awk -F/ '!seen[$NF]++')

FLAGS=(-O3 -fexceptions -Wall -Wno-unused-function -Wno-missing-field-initializers
  -Ilinux/src -Ishared/core -Iwindows/src -Ishared/remote -Ishared/remote/include "-I$STB")
OBJS=()
PIDS=()
for f in web/src/web_main.cpp web/src/milkdrop_host_web.cpp linux/src/renderer.cpp linux/src/logo.cpp \
  shared/core/audio_analysis.cpp shared/remote/logo_background.cpp shared/remote/logo_gif.cpp; do
  o="$WORK/$(basename "$f" .cpp).o"
  OBJS+=("$o")
  em++ -std=c++17 "${FLAGS[@]}" -c "$f" -o "$o" &
  PIDS+=($!)
done
for p in "${PIDS[@]}"; do wait "$p"; done

em++ -O3 -fexceptions "${OBJS[@]}" "${PM_LIBS[@]}" -o "$OUT/dropocalypse.js" \
  -sMODULARIZE -sEXPORT_NAME=createDropocalypse -sENVIRONMENT=web \
  -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 \
  -sALLOW_MEMORY_GROWTH -sINITIAL_MEMORY=64MB -sSTACK_SIZE=1MB \
  -sEXPORTED_FUNCTIONS=_malloc,_free \
  -sEXPORTED_RUNTIME_METHODS=ccall,cwrap,UTF8ToString,FS,HEAPF32,HEAPU8 \
  --preload-file milkdrop/presets@/milkdrop/presets --preload-file milkdrop/textures@/milkdrop/textures

cp -r web/site/. "$OUT/"
cp docs/media/icon-mark.png "$OUT/icon.png"
cp LICENSE "$OUT/LICENSE.txt"
cp THIRD-PARTY-NOTICES.txt "$OUT/"
cp milkdrop/CREDITS.md "$OUT/MilkDrop-credits.txt"
sed -i "s/__VERSION__/$(tr -d '[:space:]' < docs/guide-version.txt)/g" "$OUT/index.html"
ls -la "$OUT"
