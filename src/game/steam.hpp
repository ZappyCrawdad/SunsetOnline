#pragma once

// Lo que necesitamos de Steam: el nombre del jugador, su número (SteamID) y
// abrir un perfil. Usamos la conexión con Steam que ya abrió el juego.

#include <cstdint>
#include <string>

namespace so::steam {

void Init(uintptr_t exeBase);

// Nombre que el jugador tiene en Steam (UTF-8). Vacío si Steam no responde.
std::string PersonaName();

// SteamID del jugador. 0 si Steam no responde.
uint64_t MyId();

// Abre un perfil en la capa de Steam (shift + tab). Si la capa no está activa,
// lo abre en la ventana de Steam.
void OpenProfile(uint64_t steamId);

// Las interfaces que ya abrió el juego (nullptr si Steam no responde).
void* Client();   // ISteamClient
void* Friends();  // ISteamFriends

}  // namespace so::steam
