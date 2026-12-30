# SunsetOnline

Mod para intentar devolver el multijugador (Chaos Squad) a Sunset Overdrive en Steam PC.

**Versión 0.97.5: multijugador LAN funcionando entre dos PCs, y Chaos Squad jugable en una PC** (se ven, se mueven juntos y aguanta). Además de observar el juego y su red
(`SunsetOnline.log`), el mod puede usar las funciones de LAN del juego según `lan_role` en el
`.ini`. En `commandline.txt` hacen falta `-lan` y `-cryptography none` en **todas** las PCs
(el cifrado de fábrica usaba una clave del servicio en línea, que ya no existe):

| `lan_role` | Qué hace |
| --- | --- |
| 0 | Nada |
| 1 | En el menú principal, busca partidas en la red local |
| 2 | **Anfitrión.** Cuando el juego hospeda (al llegar al menú), crea una partida de red |
| 3 | (Pruebas) Busca al arrancar y, cuando el juego vaya a hospedar, se une a la primera partida encontrada |
| 4 | (Pruebas) Carga su propio mundo como si jugara solo; 2 s después de entrar busca la partida, el juego vuelve un momento al menú y ahí se une |
| 5 | **Invitado.** Como el 4, pero juega solo hasta que aceptes una invitación de Steam o pulses **Ctrl + F9** dentro de la partida; entonces busca y se une. Si no encuentra nada, puedes volver a pulsarlo |

Entre 2 y 5 se cambia en el menú principal, sin editar el archivo. 3 y 4 piden `union_automatica=1`.

El mod también corrige errores del juego que solo aparecen en red (`src/mod/game_fixes.cpp`):
la lista de misiones que cerraba al anfitrión (ahora se envía lo que cabe en el mensaje) y varios punteros nulos que cerraban al invitado.
Si el juego se congela, `src/mod/hang_watcher.cpp` escribe en el log dónde está cada hilo
(también con Ctrl + F12).

Si abres dos copias del juego en el mismo PC, la segunda usa `lan_role_2` y escribe
`SunsetOnline_2.log`.

<p align="center"><img src="docs/img/separador_principal.webp" alt="" width="100%"></p>

## Cómo funciona

```
Sunset.exe ──carga──> XInput9_1_0.dll (nuestro cargador) ──carga──> SunsetOnline.dll (el mod)
                          │
                          └── reenvía el mando a la XInput real de Windows
```

| Carpeta | Qué hay |
| --- | --- |
| `src/loader/` | El cargador. Se hace pasar por `XInput9_1_0.dll`. Casi nunca cambia. |
| `src/core/` | Piezas reutilizables que no saben nada del juego: log, configuración, lectura de memoria, crashes, ganchos de importaciones y espía de red. |
| `src/game/` | Lo que sabemos de Sunset.exe: versión soportada y direcciones (igual que `symbols.csv`). |
| `src/mod/` | El punto de entrada del mod y los vigilantes que usan lo de `game/`. |

El exe viene cifrado y se descifra al abrirse. Desde la 0.55, `code_gate.cpp` espera a que termine
antes de instalar los desvíos: la 0.54 los ponía a medias y en una PC el juego no llegó a abrir.

<p align="center"><img src="docs/img/separador.webp" alt="" width="100%"></p>

## Jugar por LAN (dos PCs en la misma red)

En las dos PCs, en tu copia de pruebas:

1. Instala los 3 archivos (ver abajo).
2. `commandline.txt` debe tener `-riot_squad -lan -cryptography none`.
3. En el menú principal, la opción **En grupo** dice si esa PC es **anfitrión** o **invitado**.
   Púlsala para cambiarla. Cualquiera de las PCs puede hospedar.
4. El anfitrión entra a su partida. Después el invitado entra a la suya con "Continuar" y pulsa
   **Ctrl + F9** (o acepta una invitación de Steam): volverá un momento al menú y se unirá.

Desde la 0.96 nadie se une solo. Los papeles que lo hacían (`lan_role` 3 y 4) son para pruebas y piden
`union_automatica=1`. El cambio de papel (`lan_role.cpp`, `lan_host.cpp`) cierra la sesión de red del menú y repite
el paso que la crea.

### Entrar cuando el anfitrión ya avanzó

El invitado carga las partes de la ciudad que rodean el último punto de control, pero solo llegan las que el anfitrión tiene
cargadas alrededor de su personaje. Si el anfitrión se había alejado, la carga podía no terminar nunca. Desde la 0.96.4
(`guest_world.cpp`) el anfitrión manda su posición por la sala de Steam y el invitado carga la ciudad alrededor de él. Si algo
sigue sin llegar, vuelve a pedirlo y, al final, entra sin esa parte. En red local no viaja la posición: solo queda lo segundo.
La causa y la solución se conocen gracias a Sunset Overdrive Reborn. Falta probarlo.

### Los objetos de la ciudad

Los guiones que ponen o quitan cosas en la ciudad (por ejemplo, la decoración de la Defensa Nocturna) solo se ejecutan en la
PC del anfitrión. Desde la 0.96.4 (`city_sync.cpp`) el anfitrión manda la lista de lo que cambiaron y el invitado deja sus
objetos igual. Las dos PCs necesitan la 0.96.4 y solo funciona por la sala de Steam, no en red local. Todavía no viajan los
objetos que un guion mueve o anima (puertas, por ejemplo). La idea viene de Sunset Overdrive Reborn. Falta probarlo.

### Los personajes de las escenas

El anfitrión decía quién hace cada papel de una escena con el hueco que ocupa en su memoria, y en la otra PC ese hueco es de
otra cosa: un enemigo podía salir convertido en un objeto. Desde la 0.96.5 (`scene_cast.cpp`) lo dice con un número que vale en
todas las PCs. Las dos necesitan la 0.96.5. La idea viene de Sunset Overdrive Reborn. Falta probarlo.

### Tus partidas guardadas

El juego guarda en el perfil de Windows, así que todas las copias instaladas comparten la misma partida. El mod usa
tu partida normal, la misma que sin el mod. Para desarrollar, `carpeta_propia=1` (`own_saves.cpp`) guarda aparte, en
`SunsetOnline_perfil`, junto a `Sunset.exe`: la primera vez copia ahí tus partidas y la normal solo se lee. Las copias de
prueba deben llevarlo siempre en 1.

### Jugar por internet con Steam (en pruebas)

1. En el menú principal, la PC que hospeda elige **En grupo: anfitrión**; las que se unen, **invitado**.
2. El anfitrión abre el juego: al hospedar se crea una sala de Steam solo para amigos.
3. Invita con **Ctrl + F10** (abre "Invitar amigos" de Steam) o en la lista de amigos de Steam (Shift + Tab): clic derecho en el amigo y "Invitar a jugar".
4. El invitado acepta la invitación, entra a su partida con "Continuar" y se une solo, unos segundos después.

Para alguien que instala el mod por primera vez, `tools/make_guest_package.sh` arma un `.zip` con los
archivos, los ajustes de invitado y las instrucciones. Todos deben usar la misma versión.

Cómo funciona (`steam_lobby.cpp` y `steam_tunnel.cpp`): el juego solo sabe jugar en red local. El mod le da
a cada jugador de la sala una IP inventada (10.77.x.y) y manda por Steam todo lo que el juego le envía,
así que no hace falta abrir puertos ni estar en la misma red.

<p align="center"><img src="docs/img/separador.webp" alt="" width="100%"></p>

## Campaña en grupo (en pruebas)

Oficialmente la campaña era de un solo jugador: en Xbox el cooperativo era solo Chaos Squad, que se
empezaba en las cabinas de fotos. Pero el juego ya trae lo necesario para compartir misiones: cuando
alguien se une, el anfitrión le manda qué misiones están completadas y cuáles en curso (función
+0x12451F0), y el invitado las guarda en una lista aparte de su propia partida (gestor +0x26B78).

Probado entre dos PCs con la 0.55: el invitado recibe las misiones del anfitrión, y ambos ven la misma
misión, los mismos enemigos (también sus muertes) y los mismos personajes. Faltan por comprobar las
recompensas. `mission_watcher.cpp` escribe en el log los estados de las misiones y cada cambio.

Al aceptar una tarea, el guion del juego funde a negro todas las PCs, pero solo abre la pantalla de la
tarea en la de quien habló. La 0.56 (`black_screen.cpp`) quita el negro en las demás.

"Salir al menú principal" no hacía nada en la PC invitada: el juego solo cierra la partida si eres el
anfitrión. La 0.57 (`guest_exit.cpp`) hace que el invitado abandone la sesión; el anfitrión sigue jugando.

Al abrir un desafío, todas las PCs ponen la pantalla de carga, y se quita al abrirse la ventana
"Aceptar / Rechazar", que solo sale en una. La 0.58 (`challenge_loading.cpp`) la quita también en la del invitado.

### Viaje rápido por separado

El juego hace el viaje rápido volviendo a cargar la ciudad, y con más de un jugador eso se llevaba a todos al mismo
sitio. `fast_travel.cpp` retira esa petición y mueve solo al personaje de quien viajó, con el teletransporte del propio
juego. La pantalla de carga sale solo en su PC. En solitario el viaje es el original. Si había una misión en marcha, no
se cancela, porque los demás pueden seguir jugándola. La idea de usar ese teletransporte viene de Sunset Overdrive Reborn.

### Pendientes

Lo que falta por programar y por probar está en [docs/PENDIENTES.md](docs/PENDIENTES.md).

<p align="center"><img src="docs/img/separador.webp" alt="" width="100%"></p>

## Chaos Squad (experimental, 0.35)

El juego decide el "tipo de partida" en `ModeLobby_StartGame` (0 = campaña, 1 = Chaos Squad).
En PC esa función sigue sabiendo arrancar Chaos Squad, pero nadie la llama con un 1: el menú y
las cabinas que lo hacían en Xbox se quitaron. Con `chaos_squad=1` en `SunsetOnline.ini`, el mod
agrega al menú principal (`title_menu.cpp`) **Jugar Pelotón Caos**; "Continuar" sigue siendo la campaña. La defensa nocturna
llega sola al final de cada ronda. La 0.52 tenía dos opciones más (mundo abierto y defensa
nocturna), pero escondían "Salir" y se quitaron en la 0.53. Jugando solo, morir ya no hace fracasar la misión (`solo_rules.cpp`). La opción carga tu partida más reciente, así que hace falta tener una guardada.

Estado: se juegan misiones, sale la puntuación y la votación de la siguiente (probado con una sola
PC en la 0.47). El menú y los perfiles de la 0.51 faltan por probar en el juego, y la
ronda completa falta probarla entre dos PCs.

**Personajes que el invitado no ve:** el juego ata cada personaje a una zona de la ciudad, y solo existe en las PCs que la tienen
cargada. El registro del invitado dice por qué falta cada uno, en las líneas `[Personas]` (0.96.7, `people_watch.cpp`).

**Aliados que desaparecen en Chaos Squad:** el juego original usaba servidores con la ciudad entera cargada. Un anfitrión normal solo
carga las zonas que lo rodean, y al descargar una se borra a quien esté en ella, como la escolta de "Escort the Scouts". El anfitrión
mantiene cargadas también las zonas donde están los aliados, hasta 4 (`zone_keeper.cpp`, líneas `[Aliados]`). Hasta la 0.97.4 no
encontraba a los exploradores, porque ya vienen puestos en la misión y solo buscaba entre lo creado durante la partida; la 0.97.5 los busca
entre todos los objetos, poco a poco para no dar tirones.

**Aliados sin cuerpo:** la ropa de los exploradores son prendas sueltas que se eligen al azar. A veces solo se ven la cabeza y el arma, y aún
no se sabe por qué. Las líneas `[Ropa]` del registro dicen qué prendas tiene cada aliado en cada PC (0.97.5, `wardrobe_watch.cpp`).

**Invitado que se adelanta:** un invitado no activa una zona hasta que el anfitrión la tiene cargada. Si se alejaba, veía la ciudad
borrosa y no podía columpiarse ni deslizarse. El anfitrión carga ahora también las zonas más cercanas a cada
invitado (0.97.1, `zone_keeper.cpp`, líneas `[Zonas]`). Hay un límite de 12 zonas en total (0.97.3): el juego solo tiene sitio para
151552 objetos, y con 19 zonas se llenó y el anfitrión se cerró. Falta probarlo.

**Morir en grupo:** la misión fracasa si caen todos a la vez, como en el original. Quien todavía está cargando no cuenta como caído
(0.97.2, `solo_rules.cpp`). El anfitrión mantiene cargado el punto donde se reaparece: si el juego no lo encontraba, reiniciaba el mundo
de todos (`zone_keeper.cpp`). Falta probarlo.

**Expulsión por inactividad:** el juego sacaba de Chaos Squad a los 5 minutos y 10 segundos, y si era el anfitrión se caía la partida
de todos. Está desactivada (0.97.1, arreglo 16 de `game_fixes.cpp`). Falta probarlo.

**Misión atorada:** las misiones no tienen un límite de tiempo. Si una no puede terminar, el anfitrión mantiene **Ctrl + F8**
durante 2 segundos: la da por fallida y la ronda sigue (0.96.6, `mission_rescue.cpp`). Falta probarlo.

**Distrito:** el juego trae misiones para cuatro (`Area1` a `Area4`). Se elige en el menú principal (0.96); antes solo con
`chaos_area`. Falta probar los distritos 2, 3 y 4.

**Otra ronda:** al terminar la Defensa Nocturna sale la votación (`riotvotetocontinue`) y el anfitrión carga un mundo nuevo.
Las misiones de Chaos Squad se reinician solo al empezar una ronda. Hasta la 0.95 se reiniciaban en cada mundo, y eso
borraba la misión en curso cuando una misión carga el suyo (defender a Gumbo). Falta probarlo.

**Salir de Chaos Squad:** menú de pausa, Opciones, última opción (**Salir de Pelotón Caos**). Es la
opción del juego para volver al menú principal; solo cambiamos su texto (`menu_texts.cpp`).

**Nombres y perfiles (`player_identity.cpp`):** cada PC se presenta con su nombre de Steam y su
SteamID. Los ven los demás jugadores de la partida. "Ver gamertag" en la puntuación abre ese perfil
en la capa de Steam (shift + tab).

El menú principal es un archivo de Flash (`title.gfx`). Cuando el juego lo abre, le damos una
copia en memoria con la opción (`ui_file.cpp`): los archivos del juego no se tocan. Si no es el archivo esperado, no se cambia nada y
"Continuar" entra a Chaos Squad, como en la 0.48.

Cómo funciona: el "director" (`GameManagerRiotSquad`, paso actual en el byte +0x88) lleva la ronda.
Para prepararla necesita la lista de zonas activas de la partida. En Xbox la llenaba el
emparejamiento; en PC queda vacía y el director no elige ni zona, ni misión, ni punto de aparición.
El juego trae una opción de línea de comandos, `-area Area1`, que llena esa lista. Desde la 0.42 el
mod hace lo mismo con la zona de `chaos_area` (0 = Area1 ... 5 = Area6).

Con la 0.42 el juego ya elige zona, misión y punto de inicio, pero el jugador seguía en el sitio de
siempre, separado de la misión por el "Invisible Wall" de Fizzco (un muro propio del juego). La 0.43
cambió solo dónde aparecía, y el juego lo devolvía enseguida al sitio de antes. La 0.44 fijó el
inicio de toda la partida, y el log mostró que algo lo cambiaba justo después de aparecer.

El punto al que nos devolvía se llama `CHK_Area1_Fort` y es de la defensa nocturna
(`RS_A1_NIGHT_DEFENSE`). Los archivos de esa misión traen el teletransporte a la base y un muro
invisible. Estaba "en curso" en la partida guardada, junto con otras cuatro de Chaos Squad: el juego
guarda la ronda al salir. Por eso arrancaba en cada prueba. La 0.46 reinicia las misiones de Chaos Squad al empezar una partida
(`mission_world.cpp`). Las misiones de campaña se cargan como completadas, sin marcarlas.

Con la 0.46 ya no nos lleva a la base, pero el jugador acaba cerca del centro del mapa (0, 0, 0) y
cae sin fin. El log de la 0.47 mostró que nadie lo mueve: el juego lo crea ahí y no aplica el punto de
aparición. La 0.47 (`player_guard.cpp`) lo devolvía después de caer 40 metros; la 0.48 lo hace en
cuanto aparece.

Los dos modos comparten el archivo de guardado. Para que Chaos Squad no cambie las misiones de la
campaña, la 0.48 (`campaign_guard.cpp`) guarda su estado al empezar y lo repite en cada guardado.

De la 0.37 a la 0.41 el mod rellenaba la ronda a mano; eso queda solo como plan B.

La tabla de puntuación se cierra con B en el control y, desde la 0.80, con Esc (`riot_menu_patch.cpp`; falta probarlo).

**Pestaña "Pelotón Caos" en la pausa (visible desde la 0.81; falta probar el cambio de modo):** la pantalla de Xbox seguía en el juego, sin la pestaña que la
abre. `chaos_tab.cpp` la devuelve y sirve para pasar de la campaña a Pelotón Caos y al revés. Su imagen es
opcional: `chaos_squad_fondo.bc7`, junto al mod, creada con `tools/make_background.py`.
En la 0.80 la pestaña no se veía: la barra no crea sus botones, usa los 6 que trae dibujados. La 0.81 le coloca el séptimo.
Está a la derecha de Marcadores. En la 0.82 su pantalla salía vacía por un byte mal contado; la 0.83 lo corrige,
comprueba el menú después de cambiarlo y pone la imagen en el lado derecho. La 0.85 cambia de modo
con la pantalla de carga puesta (`mode_switch.cpp`), para no pasar por el menú principal. La 0.85 y la 0.86
esperaban un estado del menú que solo llega después de elegir "Continuar"; la 0.87 hace esa elección ella misma y ya entra directo.
**No uses la 0.87:** elegía "Continuar" antes de que el juego actualizara su lista de partidas guardadas, no encontraba la
última y empezaba una desde cero. La 0.88 actualiza la lista antes y, si la lectura falla, se queda en el menú.
Salir de Pelotón Caos desde las opciones de la pausa también regresa a la campaña. La 0.97.4 hace lo mismo para el invitado: antes, su
pestaña le ofrecía jugar Pelotón Caos y la opción de salir lo dejaba en el menú principal.

**Aspecto del personaje (0.91, probado en una PC; la 0.92 lo extiende al invitado, falta probarlo):** al entrar a Pelotón Caos o volver de ahí, el personaje aparecía mezclado con
otro. El juego tiene dos fichas de personaje, una para la campaña y otra para Pelotón Caos, y la segunda empieza vacía, con el
cuerpo 0. `hero_look.cpp` le copia el cuerpo de tu campaña. **No uses la 0.90:** leía la ficha vacía y ponía el cuerpo equivocado.

**Protección de las partidas (0.91):** cada vez que guarda, el juego borra el archivo anterior. Pero el nombre
lleva la hora con segundos: si guarda dos veces en el mismo segundo, como al entrar a Pelotón Caos, borra la que acaba de escribir y
no queda ninguna. `save_keeper.cpp` mueve lo que el juego borra a la carpeta `SunsetOnline_partidas` (las últimas 40), nunca deja borrar la
última partida completa y conserva en su lugar la campaña con la que entraste a Pelotón Caos hasta que vuelves a guardarla.
Por eso, borrar tu única partida desde el menú del juego no tiene efecto.

**Cierre al guardar (0.93, falta probarlo):** al guardar, el juego vuelve a listar la carpeta de partidas y toma cada archivo por una
partida. Steam deja ahí `steam_autocloud.vdf`: salía como partida "corrompida" y podía cerrar el juego. Ahora ese archivo no aparece en
la lista y, si hubiera otro que no es una partida, el juego se lo salta (arreglo 15 de `game_fixes.cpp`).

**Lo que ganas y gastas jugando con otros (0.94, falta probarlo):** el dinero, la munición, la ropa, las armas y los mapas son de tu personaje y
se guardan en tu PC, también cuando eres invitado. El juego ya guarda al terminar misiones y al salir de la partida; `session_saver.cpp`
pide además un guardado cada 3 minutos de invitado o en Pelotón Caos. La idea viene de Sunset Overdrive Reborn.

**Reglas de Scavenger Scramble (leídas del guion original):** 5 rondas. Cada una pide una parte de los puntos repartidos por el
mapa: 60, 65, 75, 80 y 85 %. La primera dura 90 s y cada una de las siguientes el tiempo que sobró más 30 s. Al llegar a los puntos la ronda
termina sola; si se acaba el tiempo antes, la misión se pierde, pero la partida sigue con otra. `loot_watcher.cpp` apunta en el log
los puntos del equipo y de cada jugador, para comprobar que los del invitado se cuentan.

**Misiones de Pelotón Caos entre dos PCs:** en la primera prueba por internet, la estructura de "Derribar las torretas"
no recibía daño. Está apagada hasta que llega una señal del juego; `mission_start_guard.cpp` la manda si no llega en 30 s
y apunta en el log las señales y el daño a los objetivos. La causa exacta sigue sin confirmar.

**Personas que faltan y escenas en la PC invitada (0.86, falta probarlo):** `message_queues.cpp` agranda las colas donde el
anfitrión cuenta qué hay en la ciudad (al llenarse, el juego tiraba el resto) y `cinematic_sync.cpp` hace que una escena
espere a su parte de la ciudad y se vea desde la primera toma. Las dos ideas vienen de
[Sunset Overdrive Reborn](https://github.com/KowabungaOfficial/Sunset-Overdrive-Reborn) (ver `THIRD-PARTY-NOTICES.md`).

<p align="center"><img src="docs/img/separador.webp" alt="" width="100%"></p>

## Instalar (en tu copia de pruebas, nunca en la de Steam)

1. Copia estos 3 archivos de `dist/` a la carpeta donde está `Sunset.exe`:
   `XInput9_1_0.dll`, `SunsetOnline.dll`, `SunsetOnline.ini`.
2. Abre el juego como siempre.
3. Mira `SunsetOnline.log` en esa misma carpeta.

**Desinstalar:** borra esos 3 archivos (y `SunsetOnline.log`). El juego queda como estaba.

<p align="center"><img src="docs/img/separador.webp" alt="" width="100%"></p>

## Compilar tú mismo

Con Visual Studio 2022 (carga de trabajo "Desarrollo para el escritorio con C++"):
*Archivo → Abrir → Carpeta*, elige esta carpeta, espera a que configure CMake y pulsa
*Compilar → Compilar todo*.

Por línea de comandos:

```
cmake -S . -B build
cmake --build build --config Release
```

<p align="center"><img src="docs/img/separador.webp" alt="" width="100%"></p>

## Reglas del proyecto

- Nunca se suben archivos del juego (exe, DLLs, dumps, assets) al repositorio.
- Las direcciones del juego viven en `src/game/` y en `ghidra_scripts/symbols.csv`. Si cambia una, se cambia en los dos sitios.
- Si el juego se actualiza, el mod detecta la versión y no hace nada hasta que se actualicen las direcciones.
