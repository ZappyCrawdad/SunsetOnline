# Pendientes

Actualizado con la versión 0.97.5.

## Por programar

### Chaos Squad
- [ ] Defensa Nocturna empezada por el invitado: al perder, los resultados salen hasta que se acaba el tiempo.
- [ ] Cabinas de fotos: entrar a Chaos Squad desde la ciudad, como en Xbox.
- [ ] Sala original de Chaos Squad ("Chaos Squad Lobby": distritos, pública o privada, invitar). Sigue en el juego
  (`PopupRiotSquadMenuUI`, película `riotSquadMenu`, objeto 0x3C19210; se abre con 0x4E5DA0(popup, 0) y vtbl+0x40), pero nada la
  abre y su "Search" (0x4E5310) solo busca, nunca crea partida. Idea: abrirla en lugar de "Distrito del Caos", usar los distritos
  marcados, que "Search" inicie como anfitrión y "Send Invite" abra la invitación de Steam. Probar primero si abre en el menú principal.

### Multijugador
- [ ] Pantallas que salen en la PC 1 y no en la PC 2.
- [ ] Vista aérea que se queda en el invitado al cancelar un desafío: confirmar si sigue pasando y arreglarla.
- [ ] Objetos de la ciudad que un guion mueve o anima (puertas): el invitado aún no los ve igual.
- [ ] La posición del anfitrión y los objetos de la ciudad solo viajan por Steam, no en red local.
- [ ] NPCs que desaparecen en el invitado. Desde la 0.96.7 el registro del invitado (`[Personas]`, `people_watch.cpp`) dice el motivo:
  no se pudo crear, lo quitó el anfitrión o esta PC descargó su zona. No hace falta el registro del anfitrión. Dato: el juego
  ata cada personaje a una zona de la ciudad y solo existe en las PCs que la tienen cargada.
  Si el invitado se alejaba, el anfitrión no tenía cargada esa zona: la 0.97.1 lo corrige. Confirmar si aún pasa.
- [ ] Más de 2 jugadores: nunca se ha intentado.
- [ ] Misiones de los DLC en grupo.
- [ ] Posible cierre del invitado si el anfitrión tiene más de 64 misiones completadas (Reborn lo arregló).

### Detalles
- [ ] Animaciones de entrada y salida del viaje rápido en grupo (la 0.95 se las salta).

## Por probar

### Una PC
- [ ] El menú principal: "Distrito del Caos" y "En grupo" cambian al pulsarlas, y "Salir" se ve (0.96).
- [ ] Cambiar entre anfitrión e invitado y entrar a la partida (0.96).
- [ ] Los distritos 2, 3 y 4 de Chaos Squad (0.96).
- [ ] En la copia de prueba (`carpeta_propia=1`), la partida se guarda en `SunsetOnline_perfil` y la normal no cambia (0.96).
- [ ] Guardar a mano en la campaña después de salir de Chaos Squad, sin que se cierre el juego (0.93).

### Dos PCs
- [ ] Jugar un rato largo como invitado sin que el juego se cierre (lista de objetos, 0.96.2). Si el registro dice `[Objetos]`, buscar qué escribe sobre los huecos libres.
- [x] Viaje rápido por separado (0.95).
- [ ] Una ronda completa de Chaos Squad: Defensa Nocturna, premio final, votación y que la segunda ronda empiece (0.96).
- [ ] "Escort the Scouts" (distrito 2): que los exploradores no desaparezcan (0.97.5, `zone_keeper.cpp`; antes no los detectaba). El arreglo actúa en el
  **anfitrión**: esa PC debe tener la versión nueva. Prueba: que el anfitrión se adelante bastante a la escolta. La causa salió de leer
  el código, falta confirmarla jugando; si pasa otra vez, el registro del anfitrión lo cuenta en las líneas `[Aliados]`.
- [ ] Exploradores sin cuerpo (visto en "Defend the Garage", distrito 2, 29 dic, en la PC 1 como invitada; en la PC 2, anfitriona, no se miró): sin causa todavía. Repetir esa misión con la 0.97.5 en las
  dos PCs, anotar en cuál se ven mal y comparar las líneas `[Ropa]` de los dos registros. En esta misión no caminan: defienden el garaje.
- [ ] Morir en Chaos Squad con los dos dentro (0.97.2): si muere uno, la misión sigue; si mueren los dos a la vez, fracasa (es la
  regla original). Morir mientras el otro aún carga ya no la hace fracasar.
- [ ] Morir lejos del inicio de la misión ya no reinicia el mundo (0.97.2). Si pasa, el registro del anfitrión lo dice:
  `[Zonas] El juego no encontró dónde reaparecer`.
- [ ] El invitado ya no cae bajo el mapa cuando el mundo se vuelve a cargar (0.97.2).
- [ ] El anfitrión ya no se cierra en Sunset.exe+0x12B9847 (0.97.2, arreglo 17: barreras de visión).
- [ ] Jugar más de 6 minutos seguidos en Chaos Squad sin que la partida se cierre sola (0.97.1). El juego sacaba al anfitrión por
  inactividad 5 min 10 s después de entrar, aunque se moviera (29 dic, 18:39 y 20:12).
- [ ] El invitado se adelanta más de 150 m y puede columpiarse y deslizarse por los rieles (0.97.1, `zone_keeper.cpp`). El arreglo
  actúa en el anfitrión, líneas `[Zonas]`. Vigilar los tirones del anfitrión: carga más ciudad que antes.
- [ ] Separarse mucho (más de 400 m) sin que el anfitrión se cierre en Sunset.exe+0x5B3480 (0.97.3): límite de 12 zonas y arreglo 18.
  Las líneas `[Zonas]` dicen cuántos objetos hay; no deberían pasar de unos 135000 de 151552.
- [ ] Salir de la partida del anfitrión y volver a unirse con otra invitación, sin cerrar el juego (0.97.0).
- [ ] El invitado sale de Pelotón Caos por la pestaña de la pausa y por las opciones: las dos lo regresan a su campaña, y el
  anfitrión sigue jugando (0.97.4).
- [ ] Ctrl + F8 (anfitrión, 2 segundos) da por fallida una misión atorada y la ronda sigue (0.96.6).
- [ ] Recolectar puntos: ¿cuentan los que recoge la PC 2? (el log del anfitrión lo apunta con `[Recolectar]`).
- [ ] Estructura que hay que destruir: ¿baja su vida con los dos jugadores?
- [ ] Lo que compra o gasta la PC 2 sigue ahí al volver a su partida (0.94).
- [ ] El cuerpo y la ropa de cada quien se ven bien en las dos pantallas (0.92).
- [ ] Personas y enemigos ya no desaparecen en la PC 2, y las escenas también salen ahí (0.86).
- [ ] La PC 2 ya no entra sola a la partida de la PC 1 (0.96).
- [ ] La PC 2 como anfitrión, elegido en el menú (0.96).

### Con un amigo por internet
- [ ] Entrar a la partida cuando el anfitrión ya se alejó de donde empezó (0.96.4; en la 0.96.3 la parte de la posición no se instalaba).
- [ ] El invitado ya no ve objetos de más, como la decoración de la Defensa Nocturna (0.96.4).
- [ ] En las escenas, los enemigos ya no salen como otros objetos (0.96.5).
- [ ] Unirse ya no se queda unos 10 segundos esperando la ciudad (0.96.4).
- [ ] Repetir la partida por invitación de Steam con la versión actual.
