# Cómo funciona SunsetOnline

**Español** · [English](HOW_IT_WORKS.md)

Este documento explica las partes del mod y lo que sabemos del juego. Los cambios de cada versión están en
[Releases](https://github.com/ZappyCrawdad/SunsetOnline/releases).

## Las piezas

```
Sunset.exe ──carga──> XInput9_1_0.dll (nuestro cargador) ──carga──> SunsetOnline.dll (el mod)
                          │
                          └── reenvía el mando a la XInput real de Windows
```

| Carpeta | Qué hay |
| --- | --- |
| `src/loader/` | El cargador. Se hace pasar por `XInput9_1_0.dll`. Casi nunca cambia. |
| `src/core/` | Piezas reutilizables que no saben nada del juego: log, configuración, lectura de memoria, crashes y ganchos. |
| `src/game/` | Lo que sabemos de Sunset.exe: versión soportada y direcciones principales. |
| `src/mod/` | El punto de entrada del mod y cada función, en su propio archivo. |

El exe viene cifrado y se descifra al abrirse: `code_gate.cpp` espera a que termine antes de cambiar nada. Si el juego se actualiza, el mod
detecta que la versión es otra y no hace nada hasta que se actualicen las direcciones.

`game_fixes.cpp` corrige errores del propio juego que solo aparecen en red. Si el juego se congela, `hang_watcher.cpp` escribe en el
registro dónde está cada hilo (también con Ctrl + F12).

## Ajustes

`SunsetOnline.ini` explica cada opción. La principal es `lan_role`, el papel de la PC:

| `lan_role` | Qué hace |
| --- | --- |
| 0 | Nada |
| 1 | En el menú principal, busca partidas en la red local |
| 2 | **Normal.** Es anfitrión de su partida y pasa a invitado al unirse a otra |
| 3 | (Pruebas) Se une a la primera partida que encuentra al arrancar |
| 4 | (Pruebas) Carga su mundo y después se une a la primera partida que encuentra |
| 5 | Lo mismo que 2. Queda de cuando el papel se elegía |

3 y 4 piden `union_automatica=1`. Si abres dos copias del juego en la misma PC, la segunda usa
`lan_role_2` y escribe `SunsetOnline_2.log`.

En `commandline.txt` hace falta `-cryptography none` porque el cifrado de fábrica usa una clave del servicio en línea, que ya no existe.

## Conexión

**Steam (`steam_lobby.cpp`, `steam_tunnel.cpp`).** El juego solo sabe jugar en red local. El mod le da a cada jugador de la sala una IP
inventada (10.77.x.y) y manda por Steam lo que el juego le envía. Por eso no hace falta abrir puertos.

**Cambiar de papel (`lan_role.cpp`, `lan_host.cpp`).** Nadie lo elige: todos son anfitriones hasta que se unen a otro. El cambio se hace en el
menú principal, donde no hay partida que cortar: cierra la sesión de red y repite el paso que la crea. Por eso Ctrl + F9 pasa por ahí.

**Entrar con la partida avanzada (`guest_world.cpp`).** El anfitrión manda su posición por la sala de Steam, y el invitado carga la ciudad
alrededor de él. Si una parte no llega, la vuelve a pedir y, al final, entra sin ella. En red local no viaja la posición.

**Salir como invitado (`guest_exit.cpp`).** El juego solo cierra la partida si eres el anfitrión. El mod hace que el invitado abandone la
sesión sin afectar a los demás.

**Nombres y perfiles (`player_identity.cpp`).** Cada PC se presenta con su nombre de Steam y su SteamID.

## Que todos vean lo mismo

- **Zonas de la ciudad (`zone_keeper.cpp`).** La ciudad se carga por zonas, y cada personaje existe solo donde su zona está cargada. Un
  invitado no puede activar una zona que el anfitrión no tiene. Por eso el anfitrión carga también las zonas cercanas a los invitados, a los
  aliados de la misión y al punto donde se reaparece. Cuando la tabla más llena
  del juego llega al 80 %, no se piden más zonas.
- **Tablas del juego (`bigger_tables.cpp`).** El juego reserva al arrancar un sitio fijo para modelos, componentes, actores y demás, pensado
  para la ciudad alrededor de un jugador. Si se llena, se cierra. El mod las agranda antes de que arranque el motor. Se apaga con
  `tablas_grandes=0`.
- **Objetos (`city_sync.cpp`).** Los guiones que ponen o quitan cosas corren solo en el anfitrión, que manda la lista de cambios a los
  demás por la sala de Steam. Los objetos que un guion mueve o anima todavía no viajan.
- **Personajes de las escenas (`scene_cast.cpp`).** El juego decía quién hace cada papel con un número que solo vale en una PC. El mod usa
  uno que vale en todas.
- **Escenas y personas (`cinematic_sync.cpp`, `message_queues.cpp`).** Una escena espera a que cargue su parte de la ciudad, y las colas
  donde el anfitrión cuenta qué hay en ella son más grandes, para que no se pierdan mensajes.
- **Diagnóstico (`people_watch.cpp`, `wardrobe_watch.cpp`).** Solo escriben en el registro: por qué falta un personaje en el invitado
  (`[Personas]`) y qué ropa tiene cada aliado (`[Ropa]`).

## Campaña en grupo

En Xbox la campaña era de un jugador y el cooperativo era Chaos Squad. Aun así, el juego trae lo necesario para compartir
misiones: cuando alguien se une, el anfitrión le manda cuáles están completadas y cuáles en curso, y el invitado las guarda en una lista
aparte de su propia partida.

- **Pantallas en negro (`black_screen.cpp`, `challenge_loading.cpp`).** Las tareas y los desafíos tapan la pantalla de todos, pero solo la
  destapan en la PC de quien los abrió. El mod la quita en las demás. En la historia en grupo, también quita un negro que dure más de
  8 segundos sin una carga ni una pantalla de misión que lo explique. El juego tiene dos negros distintos: el fundido de toda la pantalla y un
  telón que va encima de la ciudad pero debajo de las ventanas (`ShowHUDFullBlack`). El telón lo quita la ventana de la misión al cerrarse,
  así que en la PC donde esa ventana no se abre hay que quitarlo aparte.
- **Viaje rápido (`fast_travel.cpp`).** El original vuelve a cargar la ciudad para todos. En grupo, el mod mueve solo al personaje de quien
  viajó, sin cancelar la misión en marcha.
- **Alejarse de una misión (`mission_limits.cpp`).** Muchas misiones fracasan si un jugador se aleja de su objetivo, y el juego revisa a todos.
  El mod hace que solo cuente el que está mejor situado: la misión fracasa cuando ya no queda nadie cerca.
- **Desafíos (`challenge_players.cpp`, `challenge_loading.cpp`).** El original solo mete en el desafío a quien lo eligió. El mod agrega a los
  jugadores que tenga a menos de 60 m. Los demás siguen con lo suyo: sin ventana, sin pantalla de carga, sin viaje al inicio y sin marcador.
  Se pierde por salir del área solo cuando ya no queda nadie dentro. Al terminar, el juego reinicia la ciudad y recoloca a todos; si hay
  alguien lejos, el mod se salta ese reinicio. Al aceptar los resultados, el juego pone un telón negro que solo quita el anfitrión: en las
  demás PCs lo quita el mod. Los aros de las carreras se dibujan en todas las PCs, como en el original. En Pelotón Caos participan todos, como en el original.
- **Cada quien a su ritmo (`own_pace.cpp`).** Los guiones de una misión ponen la escena, funden a negro y llevan a todos al mismo lugar. La
  misión es de quien esté a menos de 60 metros de sus escenas. Un jugador que esté lejos se salta las tres cosas; si está cerca, participa
  como siempre.
- **El anfitrión y las escenas ajenas (`scene_bystander.cpp`).** El anfitrión no puede saltarse la escena de un invitado, porque la misión
  espera a que termine. La deja correr sin él: el protagonista es el personaje del invitado, y no se aplica la cámara.
- **Interfaz y controles (`player_freedom.cpp`).** Los guiones de una misión ocultan la interfaz y bloquean al personaje en todas las PCs, y
  se lo devuelven al cerrarse la escena o la pantalla de la tarea. Donde no se abren, nadie los devolvía. Lejos, el mod no cumple esas
  órdenes; si llegaron antes de saber que la misión era de otro, las deshace.
- **Volver a su lugar (`return_place.cpp`).** Al cancelar o repetir una misión, el juego recarga la ciudad de todos y los pone en el punto de
  control. Eso limpia la misión, así que se conserva: quien estaba lejos también ve la carga, y al terminar vuelve a donde estaba.
- **La pantalla de una misión nueva solo tiene un botón.** Es así en el juego original (`missionscreens.gfx`): el botón B no hace nada en ella.
  Se cancela después, desde la pausa.
- **Reaparecer (`respawn.cpp`, `fall_rescue.cpp`).** El juego usa el último punto de control de la misión, que es del anfitrión. El mod elige
  para el invitado que anda lejos el punto más cercano de la ciudad que tiene cargada. Si alguien atraviesa el suelo, vuelve al último
  lugar donde estuvo de pie.
- **Voces de las escenas (`scene_voices.cpp`).** Cada PC pone la escena con su propio personaje, pero el juego mandaba sus diálogos a las
  demás y se escuchaban dos voces. El mod dice esos diálogos solo en la PC de cada quien.
  Lo que dice alguien lejano durante la misión de otro jugador se deja correr en silencio y sin subtítulos: no se puede saltar, porque el
  guion de la misión espera a que la frase termine.
- **Avisos de entrada y salida (`player_notices.cpp`).** Cada PC revisa la lista de jugadores del juego dos veces por segundo y enseña
  quién se unió o se fue con el cartel que el juego usa para Pelotón Caos (`hud_notice.cpp`). Vale para Steam y para la red local.
- **Misiones que empieza un invitado (`guest_missions.cpp`).** Los guiones solo corren en la PC del anfitrión y siempre nombran a su
  personaje. Si la misión es de un invitado lejano, el mod abre la pantalla de inicio en la PC del invitado y le avisa al anfitrión cuando
  acepta o cuando la abandona (el juego solo deja abandonar al anfitrión). Los avisos viajan por la sala de Steam (tema 9); sin sala, todo
  queda como en el original. Durante la escena, `player_freedom.cpp` aplica al personaje del invitado lo que el guion pide para el del
  anfitrión: ocultarlo y bloquear sus controles.
  También corrige la lista de actividades del menú de pausa: en la campaña el juego la llenaba con la partida propia del invitado, y ahora usa
  la del anfitrión. Elegir otra misión en esa lista solo cambia la que sigue el invitado; no cancela la del grupo.
- **Negro al recargar la ciudad (`world_reload.cpp`).** Al cancelar una misión la ciudad se recarga y el juego la tapa con un telón.
  No lo quita si cree que una ventana de misión está por abrirse. Si en esta PC no hay ninguna abierta, el mod lo quita al volver a jugar.
  Durante 20 segundos anota en el registro si la pantalla se ve negra (`screen_light.cpp`: solo el brillo promedio, sin guardar imágenes).

## Los jugadores en el mapa

`player_map.cpp` los enseña en los dos mapas, y `player_icons_patch.cpp` cambia sus dibujos en memoria.

- **Minimapa.** El juego ya dibuja a los demás con un punto, pero lo quita a más de 107 metros. El mod lo deja en el borde del círculo.
- **Mapa de la pausa.** El juego manda la posición de todos, pero el menú solo tiene una flecha, la de esta PC. El mod agrega ocho flechas
  de colores y las mueve con la misma función del menú, 10 veces por segundo. Esa función era privada y el mod la vuelve pública. El color depende del orden en la lista de jugadores.

## Chaos Squad

El juego decide el tipo de partida en `ModeLobby_StartGame` (0 = campaña, 1 = Chaos Squad). En PC esa función todavía sabe arrancar
Chaos Squad, pero se quitaron el menú y las cabinas que lo hacían en Xbox.

- **La ronda.** La dirige `GameManagerRiotSquad`. Necesita saber qué distrito usar, un dato que en Xbox daba el emparejamiento. El mod lo
  llena como lo hace la opción `-area` del propio juego.
- **Menús.** `chaos_tab.cpp` agrega la pestaña de la pausa. `title_menu.cpp` no cambia el menú principal: solo sigue las invitaciones. Los menús son archivos de
  Flash: el mod le da al juego una copia modificada en memoria, sin tocar sus archivos. `chaos_squad_fondo.bc7` es una imagen
  opcional para la pestaña, creada con `tools/make_background.py`.
- **La sala (`chaos_lobby.cpp`).** La pantalla original (`PopupRiotSquadMenuUI`) sigue en el juego, pero en PC nadie la abre y depende del
  grupo de Xbox. El mod la abre desde la pestaña de la pausa, que es lo que hacía el juego en Xbox, le da los jugadores de la sala de Steam y cambia dos botones: el de buscar
  empieza la partida en el distrito marcado y el de invitar abre la ventana de Steam. La partida es siempre "pública", que aquí
  significa abierta a tus amigos. El anfitrión comparte por la sala de Steam si espera ahí o ya está jugando: así el invitado ve
  la sala al aceptar la invitación y entra cuando la partida ya existe. Si el invitado acepta en plena partida propia,
  entra a la sala de Steam sin dejar su partida, de la que sigue siendo anfitrión. Cuando el otro empieza, el mod lo saca al menú principal,
  cambia su papel y lo une directo. Una invitación hecha desde la sala de Pelotón Caos cuenta como "espera ahí" aunque el anfitrión la cierre. La estrella marca al dueño de la sala de Steam.
- **Entrar directo (`direct_join.cpp`).** Unirse a otro exige que nuestro personaje ya esté leído. Con el juego recién abierto, el invitado
  carga primero su partida y luego pasa a la del anfitrión. Si ya venía de una partida, el personaje sigue en memoria: el mod busca al
  anfitrión desde el menú principal y se une ahí, que es lo que hace el juego al aceptar una invitación. Si falla, usa el camino largo.
- **Aparecer sobre el suelo (`player_guard.cpp`, `spawn_settle.hpp`).** El juego crea al personaje en el centro del mapa y quita la pantalla de
  carga aunque el suelo de su punto de aparición tarde unos segundos más. El mod mantiene esa pantalla y, si el personaje baja más de
  3 metros, lo devuelve a su sitio, hasta que se queda de pie (12 segundos como mucho). Solo al empezar la partida, no al reaparecer.
- **El teclado de la sala (`lobby_keys.cpp`).** Los menús no reciben el teclado: el juego traduce flechas, WASD, Enter, Espacio, Retroceso y
  Esc a botones del control, y manda cada botón con un código de tecla propio (el botón X es Tab, el Y es Espacio). X y Y no tienen
  ninguna tecla, así que el mod lee la X y la L y manda esos códigos. En `riotsquadmenu.gfx`, en memoria, WASD pasa a moverse y Esc a cerrar.
  El juego decide para quién es el teclado con una pila de contextos, y la sala comparte número con las pantallas de misión y de
  desafío. Si una de ellas se cierra mientras la sala está abierta, la deja sin teclado: el mod lo revisa y se lo devuelve.
- **Esperar en grupo (`group_wait.cpp`).** Cerrar la sala no es salir del grupo. El letrero es el original de "buscando partida": el mod
  cambia su texto (`CS_LOBBY_SEARCHING`) y lo enseña 4 de cada 7 segundos. Si el anfitrión empieza, quien esperaba entra solo.
- **Cambio de modo (`mode_switch.cpp`).** Pasa de la campaña a Chaos Squad, y al revés, detrás de la pantalla de carga.
- **Misiones (`mission_world.cpp`, `campaign_guard.cpp`).** Los dos modos comparten el archivo de guardado. El mod reinicia las misiones de
  Chaos Squad al empezar una ronda y protege el estado de las de la campaña.
- **Personaje (`hero_look.cpp`).** El juego tiene una ficha para cada modo, y la de Chaos Squad empieza vacía. El mod le copia el cuerpo de
  tu campaña.
- **Morir (`solo_rules.cpp`).** En grupo, la misión fracasa si todos caen a la vez, como en el original. En solitario, morir no la hace
  fracasar.
- **Inactividad.** El juego expulsaba al jugador a los 5 minutos y 10 segundos. Está desactivado.
- **Misión atorada (`mission_rescue.cpp`).** Las misiones no tienen un límite de tiempo general. Ctrl + F8 da por fallida la actual.
- **Scavenger Scramble.** Son 5 rondas que piden el 60, 65, 75, 80 y 85 % de los puntos. La primera dura 90 segundos, y cada una de las
  siguientes, el tiempo que sobró más 30.

## Partidas guardadas

El mod usa tu partida normal, la misma que sin el mod.

- **Protección (`save_keeper.cpp`).** Al guardar, el juego borra el archivo anterior, y si guarda dos veces en el mismo segundo puede borrar
  el nuevo. El mod mueve lo borrado a `SunsetOnline_partidas` (las últimas 500) y nunca deja borrar la última partida completa. Por eso,
  borrar tu única partida desde el menú del juego no tiene efecto. Las partidas dañadas no salen en la lista, y al abrir el juego se
  copian todas a `SunsetOnline_respaldos` si cambiaron (los últimos 10 respaldos).
- **Sesiones (`session_saves.cpp`).** En la partida de otro o en Chaos Squad, el juego guarda en `SunsetOnline_sesion` y tu partida no se
  toca. Al volver al menú principal se unen las dos: tu personaje como quedó (dinero, armas, ropa, nivel) con las misiones de tu historia.
  Lo que se completa en la historia del anfitrión no cuenta en la tuya. Si el juego se cierra a la mitad, la unión se hace al abrirlo.
  Funciona igual que en Sunset Overdrive Reborn.
- **Progreso en grupo (`session_saver.cpp`).** Durante una sesión pide un guardado cada 5 minutos y si se corta la conexión.
- **Desarrollo (`own_saves.cpp`).** Con `carpeta_propia=1`, la copia de pruebas guarda aparte, en `SunsetOnline_perfil`. La primera vez copia
  ahí tus partidas, y la normal solo se lee.

## Preparar una versión

`tools/make_package.sh` arma el `.zip` con los archivos, los ajustes y las instrucciones. Es el mismo para todos los jugadores. Cada versión se publica en
[Releases](https://github.com/ZappyCrawdad/SunsetOnline/releases) con su lista de cambios.
