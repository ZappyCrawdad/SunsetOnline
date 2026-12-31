#pragma once

// Ajustes del mod, leídos de SunsetOnline.ini. Si falta el archivo o una
// clave, se usa el valor por defecto que aparece aquí.

#include "core/log.hpp"

#include <filesystem>

namespace so {

struct Config {
  log::Level logLevel = log::Level::Info;
  bool watchGlobals = true;      // Vigilar las variables conocidas del juego.
  int watchIntervalMs = 500;     // Cada cuánto se revisan.
  bool watchNetwork = true;      // Vigilar el estado de la red del juego.
  bool spySockets = true;        // Apuntar lo que el juego hace con la red (sockets).

  // Solo para pruebas: guardar aparte y no tocar la partida normal (ver mod/own_saves.hpp).
  bool ownSaves = false;

  // Experimental: al llegar al menú principal, pasar al menú de desarrolladores
  // (ModeDebugFrontend), que es donde vive el lanzador de -auto_network_game.
  bool forceDebugFrontend = false;

  // Experimental: qué hacer con el multijugador LAN (necesita -lan en
  // commandline.txt). 0 = nada, 1 = buscar en el menú, 2 = hospedar y
  // buscarse, 3 = buscar y unirse. Ver mod/lan_experiment.hpp.
  int lanRole = 0;

  // Solo para pruebas: 1 = permitir los papeles que se unen solos (3 y 4). Con 0
  // se tratan como 5: nadie entra a la partida de otro sin pedirlo.
  bool autoJoin = false;

  // Experimental: ofrecer Chaos Squad en el menú principal (ver
  // mod/title_menu.hpp y mod/chaos_squad.hpp). La copia N usa chaos_squad_N si existe.
  bool chaosSquad = false;
  // Zona de la ciudad para Chaos Squad cuando nadie la elige (0 = la primera).
  int chaosArea = 0;

  // Tablas del juego más grandes, para que los jugadores puedan separarse (ver
  // mod/bigger_tables.hpp). Solo se apaga si el juego no abre.
  bool biggerTables = true;

  // Jugar por internet: salas e invitaciones de Steam (ver mod/steam_lobby.hpp).
  bool steamInvites = true;

  // `instance` es el número de esta copia del juego (1, 2...). La copia N
  // usa la clave lan_role_N si existe; si no, lan_role.
  static Config Load(const std::filesystem::path& iniFile, int instance);
};

// Guardan lo que el jugador elige en el menú, en el mismo archivo que leyó Load.
void SaveLanRole(int role);
void SaveChaosArea(int area);

}  // namespace so
