#!/bin/sh
# Todo desde el codigo, a dist/: TWELVESON.bin con el kit de fabrica y taller.html
set -e
cd "$(dirname "$0")"
make -s -C sdk APP=twelveson
make -s -C sdk step APP=twelveson
web/taller/wasm.sh > /dev/null
mkdir -p dist
node web/taller/build.mjs dist/taller.html
node tools/twelveson_kit.mjs sdk/build/twelveson/twelveson.bin dist/TWELVESON.bin sdk/build/twelveson/twelveson.img
