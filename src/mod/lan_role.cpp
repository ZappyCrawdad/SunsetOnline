#include "mod/lan_role.hpp"

#include "core/log.hpp"

#include <atomic>

namespace so {
namespace {

std::atomic<LanRole> g_role{LanRole::Off};

bool JoinsAnother(LanRole role) { return role == LanRole::Join || JoinsFromGameplay(role); }

}  // namespace

const char* LanRoleName(LanRole role) {
  switch (role) {
    case LanRole::Off:    return "apagado";
    case LanRole::Search: return "buscar (menú principal)";
    case LanRole::Host:   return "anfitrión: hospedar la partida";
    case LanRole::Join:   return "buscar al arrancar y unirse a la primera partida";
    case LanRole::JoinLate: return "cargar el mundo solo y, ya en la partida, unirse a la primera encontrada";
    case LanRole::JoinOnKey: return "invitado: jugar solo y unirse con Ctrl + F9 o una invitación de Steam";
  }
  return "?";
}

namespace lan_role {

void Init(LanRole role, bool autoJoin) {
  if (!autoJoin && JoinsAnother(role)) {
    role = LanRole::Host;
  }
  g_role = role;
  log::Info("[LAN] Papel de esta PC: {}", LanRoleName(role));
}

LanRole Current() { return g_role; }

bool CanSwitch() { return g_role == LanRole::Host || g_role == LanRole::JoinOnKey; }

void Switch() {
  const LanRole role = g_role == LanRole::Host ? LanRole::JoinOnKey : LanRole::Host;
  g_role = role;
  log::Info("[LAN] Esta PC cambia de papel: {}", LanRoleName(role));
}

}  // namespace lan_role
}  // namespace so
