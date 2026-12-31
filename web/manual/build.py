"""Makes the manual: python3 web/manual/build.py out.html
shots.json holds the synth's own screens, taken from the firmware running in the simulator."""
import base64, json, os, re, sys
D = os.path.dirname(os.path.abspath(__file__)); SHOT = json.load(open(D + "/shots.json"))

def keys(s):
    """SELECT AMP ... = things of the synth; ~ held; :text a note under it; + between; > then; or words"""
    out = []
    for t in s.split():
        if t in "+>/": out.append(f'<i class="op">{ {"+": "+", ">": "", "/": "o"}[t] }</i>' if t != ">" else '<i class="op then"></i>'); continue
        t, _, note = t.partition(":"); held = t.endswith("~"); t = t.rstrip("~"); note = note.replace("_", " ")
        kind = "dial" if t in ("SELECT", "GIRAR") else "knob" if t in ("CORTE", "RESO") else "pad" if t.isdigit() or t == "TECLA" else "btn"
        face = {"GIRAR": "SELECT", "SETTINGS": "SETTINGS"}.get(t, t)
        out.append(f'<span class="k {kind}{" held" if held else ""}{" turn" if t == "GIRAR" else ""}"><b>{face}</b><small>{note or ("mantené" if held else "girá" if t == "GIRAR" else "tocá")}</small></span>')
    return f'<span class="combo">{"".join(out)}</span>'
def oled(n, alt=""): return f'<img class="oled" src="data:image/png;base64,{SHOT[n]}" width="256" height="64" alt="Pantalla: {alt or n}">'
def rich(t): return re.sub(r"\[([^\]]+)\]", r'<kbd>\1</kbd>', t)
def tile(title, combo="", shot="", text="", tip="", alt=""):
    body = (keys(combo) if combo else "") + (oled(shot, alt or title) if shot else "")
    return f'<article class="t"><h4>{title}</h4>' + (f'<div class="pic">{body}</div>' if body else "") + "".join(f"<p>{rich(p)}</p>" for p in text.split("|") if p) + (f'<p class="tip">Dato: {rich(tip)}</p>' if tip else "") + "</article>"
def tiles(*a, wide=False): return f'<div class="tiles">{"".join(a)}</div>'
def table(head, rows, cls=""): return f'<div class="scroll"><table class="{cls}"><thead><tr>{"".join(f"<th>{h}</th>" for h in head)}</tr></thead><tbody>{"".join("<tr>" + "".join(f"<td>{rich(c)}</td>" for c in r) + "</tr>" for r in rows)}</tbody></table></div>'

# ---- the synth, drawn: a plan of its controls, not its exact shape
def panel(call=True):
    n = lambda k, x, y: f'<g class="num"><circle cx="{x}" cy="{y}" r="13"/><text x="{x}" y="{y + 5}">{k}</text></g>' if call else ""
    s = '<svg viewBox="0 0 760 520" role="img" aria-label="Esquema de la JT-4000 con sus controles numerados"><rect class="case" x="20" y="20" width="720" height="480" rx="10"/>'
    s += '<rect class="plate" x="40" y="40" width="680" height="72"/><text class="name" x="58" y="86">TWELVESON</text><text class="lab" x="702" y="82" text-anchor="end">sampler de 12 bits</text>'
    for x, l in ((92, "CORTE"), (192, "RESO")): s += f'<circle class="knob" cx="{x}" cy="180" r="34"/><path class="mark" d="M{x} 180 L{x + 17} 155"/><text class="lab" x="{x}" y="236" text-anchor="middle">{l}</text>'
    s += f'<rect class="glass" x="252" y="136" width="336" height="92" rx="4"/><image href="data:image/png;base64,{SHOT["arp"]}" x="264" y="142" width="312" height="78" style="image-rendering:pixelated"/>'
    s += '<circle class="sel" cx="656" cy="180" r="40"/><circle class="ring" cx="656" cy="180" r="26"/><text class="lab" x="656" y="242" text-anchor="middle">SELECT</text>'
    for i, b in enumerate(("OSC", "LFO", "FILTER", "AMP", "ARP", "SETTINGS")):
        x = 52 + 112 * i; s += f'<circle class="led{" on" if b == "ARP" else ""}" cx="{x + 48}" cy="266" r="4"/><rect class="b" x="{x}" y="278" width="96" height="38" rx="3"/><text class="bt" x="{x + 48}" y="302" text-anchor="middle">{b}</text>'
    black, w = (2, 4, 7, 9, 11, 14), 0; W = B = ""
    for k in range(16):
        if k in black: x = 48 + w * 66.4 - 20; B += f'<rect class="bk" x="{x:.1f}" y="340" width="40" height="80"/><text class="kt inv" x="{x + 20:.1f}" y="410" text-anchor="middle">{k + 1}</text>'
        else: x = 48 + w * 66.4; W += f'<rect class="wk" x="{x:.1f}" y="340" width="64" height="142"/><text class="kt" x="{x + 32:.1f}" y="470" text-anchor="middle">{k + 1}</text>'; w += 1
    return s + W + B + n(1, 252, 136) + n(2, 142, 146) + n(3, 700, 146) + n(4, 40, 297) + n(5, 40, 400) + "</svg>"

S = []                                              # (number, title, intro, body) ; number "7" or "7.1"
def sec(n, title, intro="", body=""): S.append((n, title, intro, body))

sec("1", "Conocé la máquina", "El TWELVESON convierte a la JT-4000 Micro en un sampler de batería: dieciséis pads, ocho voces y dieciséis patterns.", f'<div class="plan">{panel()}</div>' + '<ol class="calls"><li><b>Pantalla.</b> Arriba a la izquierda, el parámetro. A la derecha, el pad elegido.</li><li><b>Corte y Reso.</b> El filtro analógico de la JT, sobre todo lo que suena.</li><li><b>SELECT.</b> Gira para mover el valor. Tocarlo es play y stop.</li><li><b>Seis botones.</b> Cada uno abre su página. La luz dice cuál está abierta.</li><li><b>Dieciséis teclas.</b> Pads, notas, pasos o efectos, según la página.</li></ol><p class="tip">Dato: el dibujo es un esquema para ubicarte. La forma y el lugar de cada cosa en tu JT pueden ser distintos.</p>')
sec("1.1", "Conexiones", "", tiles(
    tile("USB", text="Lleva tres cosas a la compu: placa de sonido para samplear, kits completos y MIDI. No necesita drivers. Aparece como JT-4000 SDK."),
    tile("MIDI IN", text="Solo en la JT-4000M. Recibe notas, clock, start y stop. No sirve para meter audio."),
    tile("Salida de audio", text="La de siempre, para auriculares o mezcladora.")))
sec("2", "Instalar", "Una sola vez. Después los kits entran por USB, sin volver a flashear.", tiles(
    tile("Flashear", text="1. En una compu, con Chrome o Edge, abrí <a href='https://jt4000.vercel.app'>jt4000.vercel.app</a>.|2. Soltá ahí el archivo .bin del TWELVESON.|3. Conectá la JT por USB, prendela y seguí los pasos de la página.", tip="si se corta a la mitad no pasa nada: la JT queda esperando y lo mandás de nuevo."),
    tile("Si no la encuentra", "OSC~ + SETTINGS~", text="Prendé la JT con esos dos botones apretados. Entra en modo actualización."),
    tile("Volver a Behringer", text="La misma página tiene el firmware original. Tus presets están en otra memoria y no se tocan.")))
sec("3", "Prender", "Suena apenas termina la intro. Trae un kit de fábrica y tres patterns para probar.", tiles(
    tile("Intro", "", "intro", "Cualquier botón la saltea. Si guardaste antes, vuelve como la dejaste."),
    tile("Escuchar algo ya", "SELECT", "arp", "Suena el pattern 1. Otro toque lo para."),
    tile("Los otros dos", "SELECT~ + TECLA:2_o_3", "pattern", "El pattern 2 es house y el 3, electro. Si algo está sonando, cambia al terminar la vuelta.")))
sec("4", "Botones y páginas", "Un botón abre su página. El mismo botón otra vez pasa al parámetro siguiente.", tiles(
    tile("Abrir y avanzar", "OSC > OSC", "osc_fino", "Tocá una vez para abrir y otra para pasar al parámetro siguiente."),
    tile("Ir directo", "OSC~ + GIRAR", "osc_mixer", "Mantené el botón y girá [SELECT]: recorrés los parámetros sin tocarlo siete veces."),
    tile("Mover el valor", "GIRAR", "corte", "Girá [SELECT]. Si girás rápido, los valores largos avanzan de a cuatro."),
    tile("Dos perillas a la vez", "OSC~ + CORTE:mové + RESO:mové", "perillas", "Con un botón apretado, las perillas mueven los dos parámetros más usados de esa página.", tip="al soltar el botón, vuelven a ser el filtro analógico.")))
sec("4.1", "Qué hay en cada página", "", table(("Botón", "Las teclas son", "Parámetros", "Con las perillas"), [
    ("[OSC]", "Los 16 pads", "Tune, fino, inicio, fin, modo, choke, mixer", "Inicio y fin"),
    ("[LFO]", "El pad elegido en 16 notas", "Octava, tune, fino", "Tune y fino"),
    ("[FILTER]", "Los pads, o los 16 efectos en GLITCH", "Filtro, F.ENV, glitch", "Filtro y F.ENV"),
    ("[AMP]", "Los 16 pads", "Nivel, decay", "Nivel y decay"),
    ("[ARP]", "Los 16 pasos del pad elegido", "Tempo, swing, compás, largo, pattern, sigue, quant, click", "Tempo y swing"),
    ("[SETTINGS]", "Los 16 pads", "Samplear, kit original, canal MIDI, kit", "Filtro analógico")], "stack"))
sec("4.2", "Cambiar de kit", "La JT guarda dos kits de dieciséis pads. Los armás en el Taller y comparten la memoria: lo que usa uno, no lo tiene el otro.", tiles(
    tile("Elegir un kit", "SETTINGS~ + TECLA:1_o_2", "kit2", "Cambia en el momento, también con el pattern sonando. Los patterns siguen: es otra forma de escucharlos."),
    tile("Ver cuál está", "SETTINGS:hasta_KIT + GIRAR", "kitparam", "El último parámetro de [SETTINGS] dice cuál es y cuántos hay."),
    tile("Que quede elegido", "SELECT~ + SETTINGS~:un_segundo", "guardar_2", "Al prender, vuelve el kit con el que guardaste.", tip="los ajustes de pads que hagas en la JT se guardan solo para el kit elegido. Al cambiar de kit sin guardar, se pierden.")))
sec("5", "Cómo leer esta guía", "", tiles(
    tile("Tocar", "OSC", text="Apretá y soltá enseguida."),
    tile("Mantener", "SELECT~ + ARP~:un_segundo", "grabar_1", "Una raya debajo quiere decir que no lo sueltes. La barra muestra cuánto falta."),
    tile("Girar", "GIRAR", text="Las flechas indican giro."),
    tile("Una tecla", "TECLA", text="Cualquiera de las dieciséis. Si importa cuál, está el número.")))
sec("6", "Hacé un beat desde cero", "Cinco minutos. Elegimos un pattern vacío, ponemos la batería y lo guardamos.", '<div class="steps">' + tiles(
    tile("1. Un pattern vacío", "SELECT~ + 5", "tut1", "Del 4 al 16 vienen vacíos."),
    tile("2. El bombo", "OSC > 1 > ARP > 1 9", "tut2", "Elegí el pad 1. En [ARP], cada tecla es un paso: tocá 1 y 9."),
    tile("3. El redoblante", "ARP~ + 2 > 5 13", "pasosde", "Con [ARP] apretado, la tecla elige de qué pad son los pasos. Soltá y marcá 5 y 13."),
    tile("4. Que suene", "SELECT", "tut4", "Play. Seguí agregando pads mientras gira."),
    tile("5. Un poco de swing", "ARP~ + RESO:mové", "swing", "Entre 54 y 60 % ya se siente."),
    tile("6. Guardalo", "SELECT~ + SETTINGS~:un_segundo", "guardar_2", "Si apagás sin guardar, se pierde.")) + "</div>")
sec("7", "Secuenciar", "Cada pattern tiene de uno a cuatro compases de dieciséis pasos y hasta 192 golpes.")
sec("7.1", "Paso a paso", "", tiles(
    tile("Poner y sacar", "ARP > TECLA:un_paso", "arp", "Una tecla, un paso. Si ya había un golpe, lo saca.", tip="los puntos de abajo son golpes de otros pads."),
    tile("Elegir el pad", "ARP~ + TECLA:un_pad", "pasosde", "Los pasos pasan a ser de ese pad."),
    tile("Altura de un paso", "TECLA~:el_paso + GIRAR", "altura", "Hasta dos octavas para arriba o para abajo."),
    tile("Acento", "TECLA~:el_paso + SELECT", "arp", "Suena más fuerte y se dibuja más alto. Otra vez lo saca."),
    tile("Más compases", "ARP:hasta_LARGO + GIRAR", "sigue", "LARGO va de 1 a 4. Con COMPAS elegís cuál estás viendo.")))
sec("7.2", "Grabar en vivo", "", tiles(
    tile("Con la máquina parada", "SELECT~ + ARP~:un_segundo", "grabar_2", "Queda esperando. Tu primer golpe arranca el pattern y cae en el paso 1."),
    tile("Mientras suena", "SELECT~ + ARP~:un_segundo", "grabar_1", "La misma combinación empieza y termina de grabar. Lo nuevo se suma a lo que había."),
    tile("Cortar", "SELECT", text="Para el pattern y deja de grabar."),
    tile("Acomodar los golpes", "ARP:hasta_QUANT + GIRAR", text="NO, 1/32, 1/16T, 1/16 o 1/8. Se aplica al grabar.", tip="CLICK, el parámetro siguiente, es el metrónomo. Suena solo cuando grabás."),
    tile("Notas largas", "TECLA~", text="En los pads en modo GATE o LOOP se graba cuánto mantenés la tecla. En SHOT suena siempre entero.")))
sec("7.3", "Melodías", "El pad elegido se toca como un piano, y se secuencia igual.", tiles(
    tile("Tocar", "OSC > TECLA:un_pad > LFO", "lfo", "Las teclas son notas de ese pad. La tecla 2, un Do, lo toca a su altura original."),
    tile("Secuenciar notas", "LFO > ARP > TECLA:notas", "melodia", "Entrá a [ARP] desde [LFO]. Cada nota va al paso del cursor, que avanza solo."),
    tile("Silencios", "GIRAR", "melodia", "Mové el cursor sin tocar nada. La misma nota otra vez, la borra."),
    tile("Volver a los pasos", "OSC > ARP", "arp", "Entrando desde cualquier otra página, las teclas son pasos."),
    tile("Largo de cada nota", text="En GATE o LOOP, una nota puesta paso a paso dura un paso. Para notas más largas, grabalas en vivo.")))
sec("7.4", "Patterns y temas", "", tiles(
    tile("Cambiar de pattern", "SELECT~ + TECLA:1_a_16", "pattern", "Si está sonando, espera al final."),
    tile("Encadenar", "ARP:hasta_SIGUE + GIRAR", "sigue", "SIGUE dice qué pattern viene después. Así se arma un tema entero.", tip="para que un pattern se repita, dejalo en SI MISMO."),
    tile("Copiar", "SELECT~ + OSC~:un_segundo", "copiar_2", "Copia el pattern que está sonando."),
    tile("Pegar", "SELECT~ + LFO~:un_segundo", "pegar_2", "Reemplaza el pattern en el que estás."),
    tile("Tempo", "SELECT~ + GIRAR", "tempo", "De 40 a 240, desde cualquier página.")))
sec("8", "Editar un sonido", "Los cambios son del pad elegido y no tocan el sample.")
sec("8.1", "Página OSC", "", tiles(
    tile("Recortar", "OSC~ + CORTE:inicio + RESO:fin", "perillas", "INICIO y FIN. En la onda, lo que queda afuera se ve punteado."),
    tile("Afinar", "OSC > GIRAR", "pad", "TUNE va por semitonos, ±24. FINO, por centésimas."),
    tile("Modo", "OSC:hasta_MODO + GIRAR", "osc_modo", "SHOT suena entero. GATE, mientras tengas la tecla. LOOP se repite mientras la tengas."),
    tile("Choke", "OSC:hasta_CHOKE + GIRAR", "osc_choke", "Los pads del mismo grupo, 1 a 4, se cortan entre sí. Sirve para hi-hat abierto y cerrado."),
    tile("Canal", "OSC:hasta_MIXER + GIRAR", "osc_mixer", "A cuál de los seis canales del mixer va el pad.")))
sec("8.2", "Páginas FILTER y AMP", "", tiles(
    tile("Filtro del pad", "FILTER > GIRAR", "filtro", "Un pasabajos para cada pad, aparte del analógico. En 127, OFF."),
    tile("F.ENV", "FILTER > FILTER > GIRAR", text="El filtro se abre con el golpe y se cierra solo. Más alto, más rápido."),
    tile("Nivel", "AMP > GIRAR", "amp", "100 es como vino. Llega a 200."),
    tile("Decay", "AMP > AMP > GIRAR", text="Acorta la cola. En 127, OFF: suena todo el sample.")))
sec("9", "Mixer y mutes", "", tiles(
    tile("Mutear un canal", "SELECT~ + LFO:canal_2", "mixer2", "Los seis botones son los seis canales. Lleno suena, vacío está callado."),
    tile("Ver el mixer", "SELECT~", "mixer", "Debajo de cada canal, un punto por cada pad que tiene."),
    tile("Mutear un solo pad", "AMP~ + TECLA:un_pad", "mute", "Desde la página [AMP]. Otra vez lo abre.", tip="el mute de canal calla lo que toca el pattern: con la mano, el pad sigue sonando. El mute de pad lo calla siempre.")))
sec("9.1", "Los canales de fábrica", "", table(("Botón", "Canal", "Pads"), [("[OSC]", "1", "Bombos: 1 y 9"), ("[LFO]", "2", "Redoblantes, clap, rim: 2, 5, 6, 10"), ("[FILTER]", "3", "Platillos y shaker: 3, 4, 12, 16"), ("[AMP]", "4", "Toms y cencerro: 7, 8, 11"), ("[ARP]", "5", "Bajo: 13"), ("[SETTINGS]", "6", "Acorde y voz: 14, 15")]))
fx = [("Repite", "Vuelve a tocar lo último"), ("Baja", "Un tono menos por vuelta"), ("Sube", "Un tono más por vuelta"), ("Acorta", "Cada vez más corto y bajo")]
sec("10", "Punch-in FX", "Dieciséis efectos que duran lo que dure el dedo. El pattern sigue por debajo y al soltar vuelve en su lugar.", tiles(
    tile("Uno rápido", "FILTER~ + TECLA:1_a_16", "glitch", "Desde la página [FILTER], sin salir de ella."),
    tile("Tocarlos con libertad", "FILTER:hasta_GLITCH > TECLA", "glitch", "En GLITCH, las teclas son solo efectos."),
    tile("Sumar una capa", "GIRAR:en_GLITCH", "capa", "FEED es un delay que resuena. LOFI lo ensucia. OCT baja una octava. Queda puesta hasta que la saques."),
    tile("Grabarlos", "SELECT~ + ARP~:un_segundo", "grabar_1", "Si estás grabando, quedan en el pattern con su duración.")))
sec("10.1", "Mapa de efectos", "", '<div class="fx">' + "".join(f'<div class="{"big" if i < 4 else ""}"><b>{i + 1}</b><span>{n}</span><small>{d}</small></div>' for i, (n, d) in enumerate(
    [("Repite 1/4", "Vuelve a tocar el último tiempo"), ("Build", "1/4, 1/8, 1/16 y 1/32, un tiempo cada uno"), ("Stretch", "Cuatro veces más lento, a la misma altura"), ("Eco", "Corchea con puntillo, cada vez más oscuro")] + [(f"{a} {t}", b) for t in ("1/8", "1/16", "1/32") for a, b in fx])) + "</div>")
sec("11", "Samplear por USB", "La JT se presenta en la compu como placa de sonido. Lo que la compu reproduzca, se graba.", '<div class="steps">' + tiles(
    tile("1. En la compu", text="Elegí JT-4000 SDK como salida de audio y dale play a lo que quieras samplear."),
    tile("2. Entrar", "SETTINGS > SELECT", "escucha", "Escuchás lo que entra y se mueve el medidor. Si pasa la raya de la derecha, bajá el volumen de la compu."),
    tile("3. Pad y calidad", "TECLA:un_pad + GIRAR:calidad", "escucha", "Siempre va al kit 1. 12, 8 o 4 bits, o 4B LARGO, que dura el doble. A la izquierda, los segundos que entran."),
    tile("4. Armar", "SELECT", "espero", "Espera el sonido y arranca solo. Si no querés esperar, tocá de nuevo."),
    tile("5. Cortar", "SELECT", "grabando", "También corta solo cuando se llena la memoria."),
    tile("6. Listo", "TECLA:el_pad", "grabado", "Ya está en el pad y queda aunque apagues. Cualquier otro botón sale.")) + "</div>")
sec("11.1", "Volver al kit original", "", tiles(tile("Kit orig", "SETTINGS > SETTINGS > SELECT > SELECT", "seguro", "Borra todo lo que grabaste por USB y los ajustes de los pads. Vuelve a los últimos kits que flasheaste o mandaste. Los patterns no se tocan.")))
sec("12", "El Taller", "Una página para armar tus kits. Funciona sin internet: es un solo archivo, taller.html, y adentro corre este mismo firmware.", tiles(
    tile("Armar un kit", text="Soltá audios sobre los pads. Recortá en la onda, escuchá y bajá el .bin, o mandalo por USB."),
    tile("Cortar un loop", text="Cargá el loop en un pad, elegí 4, 8 o 16 en Repartir el corte y tocá Cortar. Cada pedazo va a un pad."),
    tile("EQ", text="Graves, medios y agudos, de −12 a +12 dB. Queda grabado en el sample: en la JT no gasta nada."),
    tile("Truco de velocidad", text="Guarda el sample acelerado y la JT lo baja. Entra hasta cuatro veces más y ensucia, como en los samplers viejos."),
    tile("Dos kits", text="Las solapas Kit 1 y Kit 2 son los de la JT. Todo lo que hacés va al que está elegido. Mandar y guardar incluyen a los dos."),
    tile("Mezclar kits", text="Abrir kits para elegir muestra los sonidos de todos los archivos que quieras: .aif de OP-1, .json, .bin o audios sueltos. Tocá uno para escucharlo y Poner en el pad para sumarlo a tu kit."),
    tile("Kits de OP-1 y OP-Z", text="Abrir un kit acepta sus archivos .aif de batería. Pone hasta 16 golpes en los pads, ya cortados. No lee afinación, reversa ni efectos."),
    tile("Comprimir todo", text="Busca la mejor calidad en la que entra el kit completo. Con Deshacer volvés.")))
sec("12.1", "Cuánto sample entra", "Hay 58 KB. Lo que rinde depende del sonido: un golpe ocupa poco y un break denso, mucho.", '<div class="bars">' + "".join(f'<div><span>{n}</span><i style="width:{g / 57 * 100:.0f}%"></i><b>{str(g).replace(".", ",")} s</b><i class="br" style="width:{b / 57 * 100:.0f}%"></i><b>{str(b).replace(".", ",")} s</b></div>' for n, g, b in (("12 bits", 1.5, 1.5), ("8 bits", 2.2, 2.2), ("4 bits", 4.3, 4.3), ("Comprimido, alta", 10, 5), ("Comprimido, media", 15, 7.5), ("Comprimido, baja", 20, 10.5), ("Baja, a la mitad de velocidad", 37, 21), ("Baja, a un tercio", 57, 35))) + '</div><p class="tip">Barra negra: golpes de batería sueltos. Barra gris: breaks. Medido con sonidos de 808 y 909 y con tres breaks.</p>')
sec("12.2", "Kits por USB", "Con Chrome o Edge en la compu, y TWELVESON 1.0 o más nuevo en la JT.", tiles(
    tile("Traer", text="Traer de la JT copia al Taller los sonidos de todos sus kits, los patterns, el mixer y los ajustes."),
    tile("Mandar", text="Mandar a la JT reemplaza todos sus kits. Los patterns de la JT quedan como están, salvo que tildes la casilla para mandar también los del kit.", tip="no desenchufes la JT mientras recibe."),
    tile("Guardar en un archivo", text="Guardar todo deja un .json con los dos kits, los patterns y los ajustes. Uno por tema y tenés tu biblioteca.")))
sec("13", "Guardar", "La JT no guarda sola.", tiles(
    tile("Guardar todo", "SELECT~ + SETTINGS~:un_segundo", "guardar_1", "Los 16 patterns, los ajustes de cada pad, el mixer, los mutes y el tempo. Lo sampleado por USB se guarda solo.")))
sec("14", "Borrar", "De lo más chico a lo más grande. Nada queda firme hasta que guardes: si te equivocaste, apagá y prendé sin guardar.", tiles(
    tile("Un paso", "ARP > TECLA:el_paso", "arp", "Tocá un paso puesto y se va."),
    tile("Un pad del pattern", "SELECT~ + FILTER~:un_segundo", "borrarpad_2", "Saca todos los golpes del pad elegido en este pattern."),
    tile("Los efectos grabados", "FILTER:hasta_GLITCH > SELECT~ + FILTER~:un_segundo", "glitch", "La misma combinación, con GLITCH en pantalla, borra solo los efectos."),
    tile("El pattern entero", "SELECT~ + AMP~:un_segundo", "borrar_2", "Lo deja vacío. El largo y SIGUE quedan como estaban."),
    tile("Lo sampleado por USB", "SETTINGS > SETTINGS > SELECT > SELECT", "original", "Vuelve al kit original. Este no se deshace apagando."),
    tile("Todos los patterns", "SELECT~ + AMP~:tres_segundos", "todos1", "Seguí apretando después de borrar uno: la barra avanza de nuevo y vacía los dieciséis. Para que quede así, guardá.")))
sec("15", "MIDI", "Por USB y, en la JT-4000M, también por la entrada MIDI.")
sec("15.1", "Mapa de notas", "", table(("Notas", "Tocan"), [("20 a 35", "Los efectos 1 a 16, mientras dure la nota"), ("36 a 51 (C2 a D♯3)", "Los pads 1 a 16"), ("60 a 96", "El pad elegido, afinado. La 72 es su altura original"), ("Velocidad mayor a 110", "Suena con acento")]))
sec("15.2", "Sincronizar", "", tiles(
    tile("Clock externo", text="Al recibir clock, TEMPO muestra EXT y la JT sigue a la otra máquina. Obedece start, continue y stop."),
    tile("Canal", "SETTINGS:hasta_MIDI_CH + GIRAR", "midi", "ALL recibe de todos los canales.")))
sec("16", "Mensajes y problemas", "", table(("Ves o pasa", "Qué hacer"), [
    ("SIN AUDIO", "La compu no está mandando sonido. Elegí JT-4000 SDK como salida y dale play."),
    ("SIN LUGAR", "El kit ocupa toda la memoria, o estás en un kit que no es el primero: solo ese graba por USB. Comprimilo en el Taller, o usá KIT ORIG para borrar lo grabado."),
    ("SIN KIT", "El .bin no trae sonidos. Armá uno en el Taller."),
    ("SE CORTO", "Se interrumpió un envío. Revisá el cable y mandá el kit de nuevo."),
    ("NO HAY ESE KIT", "La JT tiene menos kits que el número que tocaste."),
    ("NADA COPIADO", "Quisiste pegar sin haber copiado antes."),
    ("Un pad no suena", "Mirá si está en mute: mantené [AMP] y tocá su tecla. Si solo falta en el pattern, mirá el canal con [SELECT]."),
    ("Todo suena apagado", "La perilla Corte está cerrada. Abrila."),
    ("El Taller no encuentra la JT", "Usá Chrome o Edge y cerrá otros programas que la estén usando. En iPhone y iPad no se puede."),
    ("No prende después de un envío cortado", "Quedó esperando firmware. Flasheá el .bin y listo.")], "stack"))
sec("17", "Ficha técnica", "", table(("", ""), [("Pads y voces", "16 pads, 8 voces a la vez"), ("Sonido", "26,04 kHz, salida de 12 bits, sin suavizar"), ("Memoria de samples", "58 KB, entre los dos kits"), ("Kits", "2, de 16 pads"), ("Formatos", "12, 8 y 4 bits, y comprimido"), ("Secuenciador", "16 patterns de 1 a 4 compases, 192 golpes cada uno, 96 pulsos por negra"), ("Tempo y swing", "40 a 240 BPM, 50 a 75 %"), ("Filtros", "Uno digital por pad y el analógico de la JT para todo"), ("USB", "Placa de sonido de entrada, MIDI y kits"), ("Versión", "1.0")], "plain"))
sec("18", "Créditos y aviso", "", '<div class="cols"><p>TWELVESON está hecho sobre <a href="https://github.com/HelgeSverre/jt4000-sdk">jt4000-sdk</a>, de Helge Sverre, con licencia MIT. Los punch-in FX siguen la idea de <a href="https://github.com/ejtb76/amenity">Amenity</a>, de Presethead. El formato comprimido usa la predicción de <a href="https://qoaformat.org">QOA</a>, de Dominic Szablewski. La tipografía es <a href="https://github.com/ossobuffo/jura">Jura</a>, con licencia SIL Open Font.</p><p>Proyecto no oficial, sin relación con Behringer ni con ninguna otra marca. Cambiás el firmware bajo tu responsabilidad. La organización de esta guía está inspirada en las de teenage engineering, que no participó de ella.</p><p>Las pantallas salen del firmware corriendo en un simulador. Los botones están probados en una JT-4000M real. El sampleo y los kits por USB, por ahora solo en el simulador.</p></div>')

idof = lambda n: "s" + n.replace(".", "-")
index = "".join(f'<a class="{"sub" if "." in n else "main"}" href="#{idof(n)}"><span>{n if "." in n else f"(({n}))"}</span>{t}</a>' for n, t, *_ in S)
body = "".join(f'<section id="{idof(n)}" class="{"sub" if "." in n else "main"}"><{"h3" if "." in n else "h2"}><span>{n if "." in n else f"(({n}))"}</span>{t}<a href="#indice">volver al índice</a></{"h3" if "." in n else "h2"}>' + (f'<p class="intro">{i}</p>' if i else "") + b + "</section>" for n, t, i, b in S)
html = open(D + "/page.html", encoding="utf8").read().replace("FONT", base64.b64encode(open(D + "/jura.woff2", "rb").read()).decode()).replace("<!--INDEX-->", index).replace("<!--BODY-->", body).replace("<!--PANEL-->", panel(False))
open(sys.argv[1], "w", encoding="utf8").write(html); print("ok", len(html), len(S), "secciones")
