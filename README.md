# SunsetOnline

**Español** · [English](README.en.md)

> **In English:** SunsetOnline is an unofficial mod that brings multiplayer back to Sunset Overdrive on Steam (PC): the campaign in a group
> and Chaos Squad, over the internet or LAN. Read the **[full guide in English](README.en.md)**, or go to the
> **[downloads](https://github.com/ZappyCrawdad/SunsetOnline/releases)**.

Mod no oficial que devuelve el multijugador a **Sunset Overdrive** en Steam (PC). Permite jugar la campaña en grupo y
recupera **Chaos Squad** (Pelotón Caos), el modo cooperativo que la versión de PC no incluye en sus menús.

> [!WARNING]
> El mod está en desarrollo. Se puede jugar, pero todavía hay errores. Guarda una copia de tu partida antes de usarlo.

**[Descargas y novedades de cada versión](https://github.com/ZappyCrawdad/SunsetOnline/releases)** ·
[Cómo funciona por dentro](docs/COMO_FUNCIONA.md)

<p align="center"><img src="docs/img/separador_principal.webp" alt="" width="100%"></p>

## Qué puedes hacer

- **Jugar por internet** con invitaciones de Steam, sin abrir puertos, o en red local (LAN).
- **Compartir la campaña:** misiones, enemigos, personajes y desafíos.
- **Jugar Chaos Squad:** misiones, puntuación, votación y Defensa Nocturna, desde el menú de pausa.
- **Conservar tu progreso:** cada jugador guarda su personaje, su dinero y sus compras en su propia PC.
- **Viajar por separado:** el viaje rápido mueve solo a quien lo usa.
- **Ver a tu grupo en el mapa:** cada jugador sale en el minimapa y con una flecha de color en el mapa de la pausa.

## Capturas

<table>
  <tr>
    <td width="50%"><img src="docs/img/captura_ciudad.webp" alt="Tres jugadores en una calle de Sunset City durante una misión"><br><b>La campaña, en grupo.</b> Tres jugadores en la misma misión.</td>
    <td width="50%"><img src="docs/img/captura_azotea.webp" alt="Un jugador salta por los aires mientras los otros dos están en una azotea"><br><b>Cada quien a su ritmo.</b> Todos se mueven libres y con su nombre a la vista.</td>
  </tr>
  <tr>
    <td width="50%"><img src="docs/img/captura_grupo.webp" alt="Dos personajes con ropa y peinado distintos, uno junto al otro"><br><b>Tu propio personaje.</b> Cada jugador entra con el suyo y con su ropa.</td>
    <td width="50%"><img src="docs/img/captura_puntuacion.webp" alt="Tabla de puntuación de Pelotón Caos con tres jugadores"><br><b>Chaos Squad.</b> La puntuación al terminar una misión.</td>
  </tr>
  <tr>
    <td width="50%"><img src="docs/img/captura_sala.webp" alt="Sala de Pelotón Caos con la lista de distritos y de jugadores"><br><b>La sala de Chaos Squad.</b> Aquí el anfitrión elige el distrito e invita a sus amigos.</td>
    <td width="50%"><img src="docs/img/captura_votacion.webp" alt="Votación entre dos misiones de Pelotón Caos"><br><b>Votación.</b> El grupo elige la siguiente misión.</td>
  </tr>
</table>

En las capturas cambiamos los nombres de los jugadores.

## Estado

| Función | Estado |
| --- | --- |
| Dos jugadores en red local | Funciona |
| Dos jugadores por internet (Steam) | Funciona, en pruebas |
| Campaña en grupo | Funciona, en pruebas |
| Chaos Squad con dos jugadores | Se puede jugar, con errores conocidos |
| Tres jugadores por internet | Se puede jugar, con errores conocidos |
| Más de tres jugadores | Sin probar |
| Misiones de los DLC en grupo | Sin probar |

<p align="center"><img src="docs/img/separador.webp" alt="" width="100%"></p>

## Instalar

Necesitas tu propia copia de Sunset Overdrive en Steam. Todos los jugadores deben usar **la misma versión** del mod.

1. Descarga el `.zip` de la [última versión](https://github.com/ZappyCrawdad/SunsetOnline/releases) y descomprímelo.
2. En Steam, haz clic derecho en Sunset Overdrive, **Administrar**, **Ver archivos locales**. Se abre la carpeta de `Sunset.exe`.
3. Copia ahí `XInput9_1_0.dll`, `SunsetOnline.dll` y `SunsetOnline.ini`.
4. Haz una copia de `commandline.txt`. Después agrega esto al final de su línea, sin borrar lo que ya tiene:

   ```
   -riot_squad -lan -cryptography none
   ```

El `.zip` trae las instrucciones completas en `LEEME.txt` (en inglés, `README_EN.txt`) y los códigos SHA-256 para comprobar los archivos.

**Desinstalar:** borra esos tres archivos y vuelve a poner tu `commandline.txt` original.

## Jugar en grupo

No hay que elegir papel: quien invita es el **anfitrión** y quien se une es el **invitado**. Al dejar el grupo, cada quien vuelve a ser anfitrión de su propia partida.

**Por internet**

1. El anfitrión entra a su partida e invita con **Ctrl + F10**, o desde la lista de amigos de Steam.
2. El invitado acepta la invitación, en el menú principal o jugando solo. El juego entra y se une sin que haga nada más.

**En red local**

1. El anfitrión entra a su partida.
2. El invitado entra a la suya y pulsa **Ctrl + F9**. El juego sale al menú, vuelve a entrar y se une solo.

En los dos casos, el juego del invitado vuelve un momento al menú antes de unirse. Es normal. Si la invitación es para Chaos Squad, primero espera en su partida a que el anfitrión empiece.

**Las misiones** son las de la historia del anfitrión. Si estás cerca de quien la empezó, ven la escena y juegan juntos. Si estás lejos, sigues a lo tuyo y puedes
acercarte a ayudar.

## Jugar Chaos Squad

- **Entrar:** usa la pestaña **Pelotón Caos** del menú de pausa.
- **La sala:** es la original del juego. El anfitrión marca un distrito, invita a sus amigos y empieza con el botón de buscar partida.
- **Invitados:** al aceptar la invitación en el menú principal, la sala se abre sola. Si la aceptas jugando tu campaña, sigues en ella. En los dos casos entras a la partida cuando el anfitrión empieza.
- **Cerrar no es salir:** si cierras la sala sigues en el grupo, y un letrero pequeño aparece y desaparece abajo a la derecha mientras esperas. Para salir del grupo, pulsa L en la sala.
- **Teclas de la sala:** WASD o flechas para moverte, Enter para elegir, X para invitar, L para dejar el grupo y Esc para cerrar.
- **Salir:** usa la misma pestaña de la pausa, o la última opción de **Opciones**. Vuelves a tu campaña.

Hace falta tener una partida guardada de la campaña.

## Teclas

| Tecla | Quién | Qué hace |
| --- | --- | --- |
| **Ctrl + F9** | Quien se une | Busca una partida en la red local y se une |
| **Ctrl + F10** | Anfitrión | Abre la ventana de Steam para invitar amigos |
| **Ctrl + F8** (2 segundos) | Anfitrión | Da por fallida una misión atorada de Chaos Squad, para que la ronda siga |

## Si algo falla

El mod escribe lo que pasa en `SunsetOnline.log`, junto a `Sunset.exe`. Cópialo antes de volver a abrir el juego, porque se reemplaza.
Puede incluir direcciones IP y nombres de Steam: compártelo solo con alguien de confianza y no lo publiques.

<p align="center"><img src="docs/img/separador.webp" alt="" width="100%"></p>

## Para programadores

Está hecho en C++20. Con Visual Studio 2022 (carga de trabajo "Desarrollo para el escritorio con C++"), elige
*Archivo → Abrir → Carpeta* y después *Compilar → Compilar todo*. Por línea de comandos:

```
cmake -S . -B build
cmake --build build --config Release
```

[docs/COMO_FUNCIONA.md](docs/COMO_FUNCIONA.md) explica las partes del mod y lo que sabemos del juego.

**Reglas del proyecto**

- Nunca se suben archivos del juego (ejecutables, recursos o volcados de memoria).
- Las direcciones del juego están en `src/`, junto al código que las usa. Las principales están en `src/game/`.
- Los cambios de cada versión se escriben en [Releases](https://github.com/ZappyCrawdad/SunsetOnline/releases), no en este archivo.

## Créditos

Varias soluciones se basan en [Sunset Overdrive Reborn](https://github.com/KowabungaOfficial/Sunset-Overdrive-Reborn), de Kowabunga
(ver [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md)).

Este proyecto no está afiliado con los creadores ni los dueños de Sunset Overdrive. Las marcas son de sus respectivos dueños.
