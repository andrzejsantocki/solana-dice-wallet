#!/bin/bash
# Render every firmware screen to PNG on the host (no device needed):
#   bash tools/ui_preview/build.sh      -> .tmp/ui_preview/*.png
# Compiles src/ui.cpp against the pinned M5GFX sources (from PlatformIO's
# libdeps if present, otherwise a shallow clone of the pinned commit).
set -e
cd "$(dirname "$0")/../.."
ROOT=$(pwd)
M5GFX_SHA=$(sed -n 's|.*M5GFX.git#\([0-9a-f]\{40\}\).*|\1|p' platformio.ini)
G="$ROOT/.pio/libdeps/cardputer_adv_launcher/M5GFX/src"
if [ ! -d "$G" ]; then
  G="$ROOT/.tmp/M5GFX/src"
  if [ ! -d "$G" ]; then
    git init -q "$ROOT/.tmp/M5GFX"
    git -C "$ROOT/.tmp/M5GFX" fetch -q --depth 1 https://github.com/m5stack/M5GFX.git "$M5GFX_SHA"
    git -C "$ROOT/.tmp/M5GFX" checkout -q FETCH_HEAD
  fi
fi
OUT="$ROOT/.tmp/ui_preview"
OBJ="$ROOT/.tmp/ui_preview_obj"
mkdir -p "$OUT" "$OBJ"
DEF="-DLGFX_LINUX_FB -w"
if [ ! -f "$OBJ/.lgfx_done" ]; then
  for c in "$G"/lgfx/utility/*.c $(find "$G/lgfx/Fonts" -name '*.c'); do
    gcc -O1 $DEF -I"$G" -c "$c" -o "$OBJ/c_$(basename "$c").o"
  done
  for c in "$G"/lgfx/v1/LGFXBase.cpp "$G"/lgfx/v1/LGFX_Sprite.cpp "$G"/lgfx/v1/lgfx_fonts.cpp \
           "$G"/lgfx/v1/misc/*.cpp "$G"/lgfx/v1/platforms/framebuffer/common.cpp \
           "$G"/lgfx/v1/panel/Panel_Device.cpp; do
    g++ -std=c++17 -O1 $DEF -I"$G" -c "$c" -o "$OBJ/cpp_$(basename "$c").o"
  done
  touch "$OBJ/.lgfx_done"
fi
g++ -std=c++17 -O1 -Wall $DEF -I"$G" -Isrc -Ilib/wallet_core \
  tools/ui_preview/main.cpp src/ui.cpp "$OBJ"/*.o -o "$OBJ/ui_preview"
rm -f "$OUT"/*.ppm "$OUT"/*.png
"$OBJ/ui_preview" "$OUT" lib/bip39/english.txt >/dev/null
# PPM -> 3x PNG when Pillow is available (CI uploads whichever exists)
python3 - "$OUT" <<'PY' || echo "Pillow not installed: previews left as .ppm"
import sys, glob, os
from PIL import Image
for p in sorted(glob.glob(os.path.join(sys.argv[1], "*.ppm"))):
    im = Image.open(p)
    im.resize((im.width * 3, im.height * 3), Image.NEAREST).save(p[:-4] + ".png")
    os.remove(p)
PY
echo "UI PREVIEW OK -> $OUT"
