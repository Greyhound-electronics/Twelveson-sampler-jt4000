# TWELVESON

Firmware para la Behringer JT-4000 Micro: un sampler lo-fi de 12 bits tipo SP-1200. Dieciséis pads, ocho voces, secuenciador, dieciséis glitches y dos maneras de meterle samples: armando el .bin en una página, o grabando por USB desde la compu.

![Pantallas de TWELVESON](docs/pantallas.png)

**Estado:** probado en el simulador del SDK, corriendo el binario ARM que se flashea contra una compu USB simulada. Arranca y responde a todos los botones en una JT-4000M real (la versión con entrada MIDI). La grabación por USB todavía no está confirmada en hardware: cada sistema operativo tiene sus mañas.

## Empezar

Para usarlo no hace falta compilar nada: bajá `TWELVESON.bin`, `taller.html` y `manual.html` de la [última versión](https://github.com/Greyhound-electronics/Twelveson-sampler-jt4000/releases/latest).

1. Abrí `taller.html` en el navegador. Cargá tus audios en los pads, recortalos y probalos ahí mismo: la máquina de la página corre este firmware.
2. Bajá el .bin. Para probar ya, `TWELVESON.bin` viene con un kit de fábrica.
3. Abrí <https://jt4000.vercel.app> en una compu, con Chrome o Edge, y soltá el .bin. Conectá la JT por USB y prendela. Si no la encuentra, prendela con **OSC + SETTINGS** apretados.

Para volver al firmware de Behringer, la misma página lo tiene. El bootloader de fábrica no se toca nunca, así que un flasheo cortado se arregla mandándolo de nuevo.

El manual completo, con las combinaciones dibujadas y las pantallas, está en `docs/manual.html`: bajalo y abrilo en el navegador. Se arma con `python3 web/manual/build.py docs/manual.html`.

## Cómo se maneja

| Botón | Las teclas | SELECT mueve |
|---|---|---|
| OSC | Los 16 pads | Tune, fino, inicio, fin, modo (shot, gate, loop), choke, mixer: el canal del pad, 1 a 6 |
| LFO | El pad elegido a 16 alturas | Octava, tune, fino |
| FILTER | Los pads. Con GLITCH en pantalla, los 16 glitches | Filtro del pad, F.ENV: qué tan rápido se cierra después del golpe, y GLITCH: suma feedback, lo-fi u octava abajo |
| AMP | Los pads | Nivel, decay |
| ARP | Los 16 pasos del pad elegido | Tempo, swing, compás, largo (1 a 4 compases), pattern, sigue, quant, click |
| SETTINGS | Los pads | Samplear, kit original, canal MIDI, kit |

| Gesto | Hace |
|---|---|
| El mismo botón otra vez | Parámetro siguiente |
| Mantener el botón y girar SELECT | Elige el parámetro |
| Tocar SELECT | Play y stop |
| Perillas | Filtro analógico, sobre todo lo que suena |
| Mantener un botón y mover una perilla | OSC: inicio y fin. LFO: tune y fino. FILTER: filtro y F.ENV. AMP: nivel y decay. ARP: tempo y swing |
| Tocar un paso | Lo pone o lo saca |
| Mantener un paso y girar SELECT | Su altura |
| Mantener un paso y tocar SELECT | Acento |
| LFO y después ARP | Melodía: las teclas siguen siendo notas del pad. Cada una va al paso del cursor, que avanza solo. Girar SELECT mueve el cursor (así se dejan silencios) y repetir la nota la borra. ARP otra vez pasa a tempo y el resto |
| Mantener ARP y una tecla | Elige de qué pad son los pasos |
| Mantener AMP y una tecla | Mutea el pad |
| Mantener FILTER y una tecla | Un glitch, mientras la tengas |
| Mantener SELECT y girar | Tempo |
| Mantener SELECT y una tecla | Pattern 1 a 16, cuando termina el que suena |
| Mantener SELECT y tocar un botón | Mutea su canal del mixer, o lo vuelve a abrir: OSC es el 1 y SETTINGS el 6 |
| Mantener SELECT y ARP, 1 s | Grabar. Parado, arranca con tu primer golpe |
| Mantener SELECT y OSC, 1 s | Copia el pattern |
| Mantener SELECT y LFO, 1 s | Lo pega |
| Mantener SELECT y AMP, 1 s | Borra el pattern. A los 3 s, los borra todos |
| Mantener SETTINGS y la tecla 1 o 2 | Carga ese kit |
| Mantener SELECT y FILTER, 1 s | Borra solo los golpes del pad elegido. Con GLITCH en pantalla, borra los glitches grabados |
| Mantener SELECT y SETTINGS, 1 s | Guarda todo, también los canales y los mutes |

**Dos kits.** La JT guarda dos, armados en la página. Comparten los 58 KB de samples. Los patterns son los mismos para todos, y solo el primero acepta grabaciones por USB.

**El mixer.** Cada pad va a uno de seis canales. Con SELECT apretado, la pantalla muestra los seis y las luces de los botones dicen cuáles suenan. El mute calla lo que toca el pattern; a mano, el pad sigue sonando.

**SIGUE** encadena patterns: cuando termina uno pasa al que diga. Así se arma un tema.

**MIDI.** Notas 36 a 51 (C2 a D#3) son los pads, y 20 a 35 los glitches. De la 60 a la 96 tocan el pad elegido afinado, con la 72 como altura original. Clock, start y stop.

## Los glitches

Dieciséis punch-in FX, mientras tengas la tecla. Entran en la semicorchea siguiente, el pattern sigue corriendo por debajo, y al soltar siguen hasta su próximo golpe. Si estás grabando, quedan guardados en él con su largo. Imitan los de [Amenity](https://github.com/ejtb76/amenity), de Presethead, con código propio.

| Teclas | Efecto |
|---|---|
| 1 | Repite cada 1/4 |
| 2 | Build: 1/4, 1/8, 1/16 y 1/32, un tiempo cada uno |
| 3 | Stretch: cada golpe cuatro veces más lento, a su altura |
| 4 | Eco de corchea con puntillo, cada vez más bajo y oscuro |
| 5 a 8 | Cada 1/8: repite, baja un tono por vuelta, sube un tono, acorta |
| 9 a 12 | Lo mismo cada 1/16 |
| 13 a 16 | Lo mismo cada 1/32 |

Girando SELECT en GLITCH se suma FEED (un delay de 12 ms que resuena en Mi), LOFI (6 kHz y 6 bits) u OCT (los golpes nuevos, una octava abajo). Queda puesto hasta que lo saques, con un efecto o sin ninguno.

## Kits por USB

`dist/taller.html`, abierto con Chrome o Edge en la compu, manda un kit a la JT o trae el que tiene, sin flashear: samples, ajustes, mixer y patterns. "Guardar todo" lo deja en un `.json` con todo, incluidas las grabaciones de donde salen los cortes. En Android hace falta que la página esté en una dirección https. En iPhone y iPad no hay Web MIDI.

No hay que desenchufar la JT mientras recibe: si se apaga a la mitad puede prender en modo update, y se arregla flasheando el .bin. El protocolo está en `sdk/examples/twelveson/xfer.c`.

## Armar un kit con sonidos de otros

"Abrir kits para elegir" muestra los sonidos de varios archivos a la vez: `.aif` de OP-1 y OP-Z, `.json` y `.bin` de TWELVESON o audios sueltos. Se escuchan al tocarlos y se ponen en el pad elegido, o se arrastran.

## Kits de OP-1 y OP-Z

"Abrir un kit" también toma los kits de batería de OP-1 y OP-Z (`.aif`): pone cada golpe en un pad, con sus cortes, hasta 16. No lee afinación, reversa ni efectos. Los `.aif` comunes se cargan como cualquier audio, también en Chrome.

## Samplear por USB

Con TWELVESON prendido, la JT aparece en la compu como placa de sonido, "JT-4000 SDK", sin drivers.

1. En la compu, elegila como salida de audio.
2. En la JT: SETTINGS, y tocá SELECT en SAMPLEAR. Se escucha lo que entra y se mueve el medidor. El nivel lo da el volumen de la compu.
3. Tocá una tecla para elegir el pad. Girá SELECT para la calidad: 12, 8 o 4 bits, o 4 bits largo (a la mitad de la frecuencia).
4. Tocá SELECT: queda esperando el sonido y graba solo. Otro toque corta. Cualquier otro botón sale.

Lo grabado sobrevive al apagado. Cuánto entra depende del lugar que deje el kit. Con el de fábrica quedan 18 KB: 0,5 s en 12 bits, 0,7 en 8, 1,4 en 4 y 2,7 en largo. Con un kit chico, hasta 26 KB. "Kit orig" borra las grabaciones y vuelve al kit del .bin.

## El sonido

- 26,04 kHz y 12 bits, los números de la SP-1200. El DAC de la JT también es de 12 bits y corre a esa frecuencia, sin suavizar.
- La afinación salta o repite muestras, sin interpolar. Al bajar un sample aparece el grano metálico.
- **Truco de velocidad:** la página guarda el sample acelerado (33 a 45, doble, 33 a 78, triple, cuádruple) y la JT lo baja. Entra hasta cuatro veces más y ensucia, como cuando se sampleaban los vinilos más rápido para ahorrar memoria.
- **EQ por pad, en la página:** graves (150 Hz), medios (1 kHz) y agudos (5 kHz), de −12 a +12 dB. Queda grabado en el sample, así que en la JT no gasta memoria ni procesador.
- Repetir un pad corta su golpe anterior. Los grupos de choke hacen lo mismo entre pads.

## Cuánto entra

Hay 58 KB para samples. La página los comprime y la JT los descomprime mientras suenan. Cuánto rinde depende del sonido: un bombo o un silencio casi no ocupan, un break denso ocupa más. Medido con una 808 y una 909, y con tres breaks de funk:

| Calidad | Golpes de batería | Breaks |
|---|---|---|
| 12 bits | 1,5 s | 1,5 s |
| 8 bits | 2,2 s | 2,2 s |
| 4 bits | 4,3 s | 4,3 s |
| Comprimido, alta | 10 s | 5 s |
| Comprimido, media: ruido parecido al de 4 bits | 15 s | 7,5 s |
| Comprimido, baja | 20 s | 10,5 s |
| Media, a la mitad de velocidad | 29 s | 15 s |
| Baja, a la mitad | 37 s | 21 s |
| Baja, a un tercio | 57 s | 35 s |

**Comprimir todo**, en la página, prueba de mejor a peor y se queda con la primera calidad en la que entra el kit completo. Bajar la velocidad quita agudos: a la mitad llega a 6,5 kHz.

Lo que se graba por USB en la JT va en 12, 8 o 4 bits: comprimir lleva mucho más trabajo que descomprimir. Para achicar una grabación, traé el kit a la página, comprimilo y mandalo de vuelta.

El formato está explicado en `sdk/examples/twelveson/squeeze.h` y el codificador en `sdk/host/squeeze.c`. La predicción es la de [QOA](https://qoaformat.org), de Dominic Szablewski; los bloques, las cantidades de bits y la búsqueda son propios.

## Qué hay en cada carpeta

| Carpeta | Contenido |
|---|---|
| `dist/` | Lo que se usa: el firmware con el kit de fábrica y el Taller |
| `docs/` | El manual y las notas sobre la JT |
| `sdk/examples/twelveson/` | El código del TWELVESON |
| `sdk/` | El SDK de la JT-4000 que usa |
| `web/taller/`, `web/manual/` | De dónde salen el Taller y el manual |
| `tools/` | Pruebas, simulador y flasheo |

## Compilar y probar

Hace falta `arm-none-eabi-gcc`, `make`, [`uv`](https://docs.astral.sh/uv/), Node, Python con numpy, scipy, unicorn y ziglang.

```sh
./build.sh                                                   # dist/TWELVESON.bin y dist/taller.html
python3 tools/test_twelveson.py                              # 45 pruebas de uso y sampleo
python3 tools/test_kits.py                                   # la pagina y el binario ARM hablando por USB: 27 pruebas
node tools/kits_case.mjs sdk/build/twelveson/twelveson.bin /tmp/two.img && python3 tools/test_banks.py   # pruebas de los dos kits. Va antes que test_kits.py
node tools/squeeze_case.mjs sdk/build/twelveson/twelveson.bin /tmp/sq.img /tmp/sq.json && python3 tools/test_squeeze.py   # los comprimidos: el binario ARM lee lo mismo que la página, bit a bit
python3 tools/usbhost.py sdk/build/twelveson/twelveson.img   # 18 pruebas del USB y la flash
node tools/twelveson_kit.mjs --list dist/TWELVESON.bin       # qué hay en un .bin
uv run tools/flash.py flash dist/TWELVESON.bin
```

| | |
|---|---|
| Código | 36 KB de 96 KB |
| RAM | 27 KB de 32 KB |
| Audio con ocho voces | 20 % del tiempo disponible, estimado contando ciclos. Comprimidas, 27 %; dos octavas arriba, 61 % |
| El efecto más pesado | 2 % más |

### Dónde va cada cosa

| Zona de la imagen | Contenido |
|---|---|
| `0x00000` | Código. Los samples empiezan justo después |
| `0x10800` a `0x17000` | Samples, y lo que sobra para grabar por USB |
| `0x17000` | La página del kit: nombres, posiciones y ajustes |
| `0x17800` | Un sample chico y el cierre que lee el bootloader |

El `.bin` sale con el kit entero adentro del checksum, porque los flashers rechazan lo que quede afuera. Antes de la primera grabación por USB, TWELVESON acorta ese checksum a los primeros 64 KB, y desde ahí puede escribir entre `0x10800` y `0x17800` sin que la JT deje de arrancar (`jt_flash_open`, en `sdk/src/flash.c`). Eso reescribe una sola página, una vez por flasheo, y tarda unos 50 ms. Si se corta la luz justo ahí, la JT prende en modo update y hay que flashear de nuevo. Al bootloader no se llega por ningún camino.

El guardado de patterns usa 14 KB de la zona libre de la EEPROM, separados de los que usa JUNIPER-6.

## Créditos

- [jt4000-sdk](https://github.com/HelgeSverre/jt4000-sdk) de Helge Sverre, licencia MIT: el SDK, la ingeniería inversa y las herramientas. Este repo incluye la parte que usa, en el commit `8471b0c`, con estos agregados: `flash.c`, audio USB en `usb.c`, `ui.c`, `mem.c`, `jt_audio_rate`, `scan.c` y `host/step.c`. El mixer sigue la idea de su ejemplo `groove`.
- Los punch-in FX siguen el comportamiento de [Amenity](https://github.com/ejtb76/amenity), de Presethead, que es GPL-3.0. Acá no hay código suyo.
- Las letras de la intro están hechas con [Bevan](https://fonts.google.com/specimen/Bevan), de Vernon Adams, licencia SIL Open Font.
- El kit de fábrica está sintetizado en `web/taller/factory.js`. No hay nada sampleado.

Proyecto no oficial, sin relación con Behringer ni E-mu. Flasheás bajo tu responsabilidad.
