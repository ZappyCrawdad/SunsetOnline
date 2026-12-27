# SunsetOnline

Mod para intentar devolver el multijugador (Chaos Squad) a Sunset Overdrive en Steam PC.

**Versión 0.41.0: multijugador LAN funcionando entre dos PCs, y primer intento de Chaos Squad** (se ven, se mueven juntos y aguanta). Además de observar el juego y su red
(`SunsetOnline.log`), el mod puede usar las funciones de LAN del juego según `lan_role` en el
`.ini`. En `commandline.txt` hacen falta `-lan` y `-cryptography none` en **todas** las PCs
(el cifrado de fábrica usaba una clave del servicio en línea, que ya no existe):

| `lan_role` | Qué hace |
| --- | --- |
| 0 | Nada |
| 1 | En el menú principal, busca partidas en la red local |
| 2 | Cuando el juego hospeda (al llegar al menú), crea una partida de red LAN. Ya en la partida, se busca a sí mismo |
| 3 | Busca al arrancar y, cuando el juego vaya a hospedar, se une a la primera partida encontrada |
| 4 | **Invitado recomendado.** Carga su propio mundo como si jugara solo; 2 s después de entrar busca la partida, el juego vuelve un momento al menú y ahí se une |
| 5 | Como el 4, pero juega solo hasta que pulses **Ctrl + F9** dentro de la partida; entonces busca y se une. Si no encuentra nada, puedes volver a pulsarlo |

El mod también corrige errores del juego que solo aparecen en red (`src/mod/game_fixes.cpp`):
la lista de misiones que cerraba al anfitrión (ahora se envía lo que cabe en el mensaje) y varios punteros nulos que cerraban al invitado.
Si el juego se congela, `src/mod/hang_watcher.cpp` escribe en el log dónde está cada hilo
(también con Ctrl + F12).

Si abres dos copias del juego en el mismo PC, la segunda usa `lan_role_2` y escribe
`SunsetOnline_2.log`.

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

## Jugar por LAN (dos PCs en la misma red)

En las dos PCs, en tu copia de pruebas:

1. Instala los 3 archivos (ver abajo).
2. `commandline.txt` debe tener `-riot_squad -lan -cryptography none`.
3. En `SunsetOnline.ini`: el **anfitrión** usa `lan_role=2` y cada **invitado** `lan_role=4`
   (se une solo) o `lan_role=5` (se une cuando pulsa Ctrl + F9). Puede haber varios invitados.
4. Abre primero el anfitrión y entra a la partida. Después abre el invitado: entrará solo al
   mundo, volverá un momento al menú y se unirá a la partida del anfitrión.

## Chaos Squad (experimental, 0.35)

El juego decide el "tipo de partida" en `ModeLobby_StartGame` (0 = campaña, 1 = Chaos Squad).
En PC esa función sigue sabiendo arrancar Chaos Squad, pero nadie la llama con un 1: el menú y
las cabinas que lo hacían en Xbox se quitaron. Con `chaos_squad=1` en `SunsetOnline.ini` (solo
en quien hospeda), el mod cambia ese 0 por un 1, siempre que el juego tenga un mundo de
Chaos Squad. Si no lo tiene, sigue con la campaña y lo apunta en el log (`[Chaos]`).

Estado (0.41): el modo arranca (se ve la tabla de puntuación de Chaos Squad en la pausa, que se
cierra con B del control), pero todavía no empieza ninguna misión. El mod apunta en el log el
estado del "director" de Chaos Squad (`GameManagerRiotSquad`, byte +0x88) para saber dónde espera. Se quedaba en el paso 2, esperando una "zona" que en Xbox elegía la cabina; la 0.37 elige la zona `chaos_area` (0 = la primera). Sin misión elegida el director saltaba directo a la defensa nocturna; en realidad el director busca una misión de tipo "primera" (kFirst) y la zona no tiene ninguna disponible; la 0.39 convierte en memoria una misión normal (kMiddle) en primera, rotando en cada ronda. Con eso arranca la misión, pero el director se queda en el paso 3 (llevar al equipo a la zona) y un muro invisible impide llegar; en realidad el paso 3 es "misión en curso" y no tiene punto de traslado (0); la 0.41 guarda el hash de la misión en manager+0x100 (para que al terminarla el director avance) y apunta su estado en el gestor de misiones.

## Instalar (en tu copia de pruebas, nunca en la de Steam)

1. Copia estos 3 archivos de `dist/` a la carpeta donde está `Sunset.exe`:
   `XInput9_1_0.dll`, `SunsetOnline.dll`, `SunsetOnline.ini`.
2. Abre el juego como siempre.
3. Mira `SunsetOnline.log` en esa misma carpeta.

**Desinstalar:** borra esos 3 archivos (y `SunsetOnline.log`). El juego queda como estaba.

## Compilar tú mismo

Con Visual Studio 2022 (carga de trabajo "Desarrollo para el escritorio con C++"):
*Archivo → Abrir → Carpeta*, elige esta carpeta, espera a que configure CMake y pulsa
*Compilar → Compilar todo*.

Por línea de comandos:

```
cmake -S . -B build
cmake --build build --config Release
```

## Reglas del proyecto

- Nunca se suben archivos del juego (exe, DLLs, dumps, assets) al repositorio.
- Las direcciones del juego viven en `src/game/` y en `ghidra_scripts/symbols.csv`. Si cambia una, se cambia en los dos sitios.
- Si el juego se actualiza, el mod detecta la versión y no hace nada hasta que se actualicen las direcciones.
