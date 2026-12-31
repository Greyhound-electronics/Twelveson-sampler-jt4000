#!/bin/sh
# The firmware's own source as WebAssembly, with sdk/host/step.c in place of the drivers: what
# the page plays. Needs zig, or `pip install ziglang`.
cd "$(dirname "$0")/../../sdk" || exit 1
ZIG=$(command -v zig || echo "python3 -m ziglang")
E=""; for f in start input midi flash eeprom leds display flushes audio usb_audio; do E="$E,--export=jt_step_$f"; done
mkdir -p build/web
for app in twelveson; do
  X=$E; [ $app = twelveson ] && X="$E,--export=app_kit_changed,--export=app_pad,--export=app_bank"
  $ZIG cc -target wasm32-wasi -mexec-model=reactor -O2 -s -DJT_HOST -DJT_STEP -Wno-override-init -Wno-initializer-overrides \
    -Iinclude src/dsp.c src/oled.c src/store.c src/ui.c host/step.c examples/$app/*.c "-Wl,${X#,}" -o build/web/$app.wasm || exit 1
done
# the encoder of squeezed samples
$ZIG cc -target wasm32-wasi -mexec-model=reactor -O3 -ffast-math -s host/squeeze.c -Wl,--export=sq_pcm,--export=sq_out,--export=sq_encode -o build/web/squeeze.wasm || exit 1
ls -l build/web
