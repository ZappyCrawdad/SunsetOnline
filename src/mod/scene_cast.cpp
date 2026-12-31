#include "mod/scene_cast.hpp"

#include "core/hook_installer.hpp"
#include "core/log.hpp"
#include "game/actors.hpp"
#include "game/session.hpp"

#include <cstring>

namespace so::scene_cast {
namespace {

namespace actors = game::actors;
using actors::Actor;

// Crea algo en todas las PCs: (sistema, datos, tamaño, función que lo crea, opciones).
constexpr uintptr_t kNetSpawnRva = 0x1256580;
constexpr std::array<uint8_t, 16> kNetSpawnExpected{
    0x48, 0x8B, 0xC4,                                            // mov rax, rsp
    0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57,        // push rdi / r12 / r13 / r14 / r15
    0x48, 0x83, 0xEC, 0x40,                                      // sub rsp, 0x40
};
using NetSpawnFn = bool (*)(void* system, uint8_t* data, uint32_t size, void* create, void* options);
constexpr uintptr_t kCreateSceneRva = 0x624920;

// En los datos de una escena: cuántos papeles hay y, para cada uno, quién lo hace.
constexpr size_t kRoleCountOffset = 0x14;
constexpr size_t kRolesOffset = 0x3C;
constexpr size_t kMaxRoles = 8;
struct Role {
  uint32_t actor;
  uint32_t role;
};
static_assert(sizeof(Role) == sizeof(uint64_t));
static_assert(kRolesOffset + kMaxRoles * sizeof(Role) <= kSceneDataSize);

// Una referencia normal nunca usa los bits de arriba; con ellos marcamos las nuestras.
constexpr uint32_t kTagMask = 0xF0000000;
constexpr uint32_t kByNetId = 0x80000000;   // Lo demás es su número de red.
constexpr uint32_t kByFileId = 0x90000000;  // Lo demás dice en qué papel libre va su número de archivo.

constexpr int kMaxLogs = 10;

uintptr_t g_base = 0;
bool g_hooked = false;
NetSpawnFn g_original = nullptr;
int g_logs = 0;  // Solo en el hilo del juego.

uint32_t RoleCount(const uint8_t* data) { return *reinterpret_cast<const uint16_t*>(data + kRoleCountOffset); }
Role* RolesOf(uint8_t* data) { return reinterpret_cast<Role*>(data + kRolesOffset); }

// Solo los personajes creados durante la partida: son pocos y pasa al empezar una escena.
Actor* FindByNetId(uint32_t netId) {
  Actor* found = nullptr;
  actors::ForEach(g_base, [&](Actor& a) {
    if (a.netId == netId) {
      found = &a;
    }
  });
  return found;
}

// Anfitrión: pone a cada personaje un nombre que valga en todas las PCs.
void NameCast(uint8_t* data) {
  Role* roles = RolesOf(data);
  const size_t count = RoleCount(data);
  size_t spare = kMaxRoles;  // Los números de archivo van en los papeles sin usar, del último al primero.
  for (size_t i = 0; i < count; ++i) {
    Actor* a = actors::FindByRef(g_base, roles[i].actor);
    if (!a) {
      continue;
    }
    const uint64_t fileId = actors::FileIdOf(g_base, a);
    if (fileId != 0 && spare > count && actors::FindByFileId(g_base, fileId) == a) {
      --spare;
      std::memcpy(&roles[spare], &fileId, sizeof(fileId));
      roles[i].actor = kByFileId | static_cast<uint32_t>(spare);
    } else if (actors::IsShared(a) && (a->netId & kTagMask) == 0) {
      roles[i].actor = kByNetId | a->netId;
    }
  }
}

Actor* FindNamed(const Role* roles, uint32_t name) {
  const uint32_t value = name & ~kTagMask;
  if ((name & kTagMask) == kByNetId) {
    return FindByNetId(value);
  }
  uint64_t fileId = 0;
  if (value < kMaxRoles) {
    std::memcpy(&fileId, &roles[value], sizeof(fileId));
  }
  return actors::FindByFileId(g_base, fileId);
}

bool NetSpawnDetour(void* system, uint8_t* data, uint32_t size, void* create, void* options) {
  const bool isScene =
      data && size == kSceneDataSize && reinterpret_cast<uintptr_t>(create) == g_base + kCreateSceneRva;
  if (!isScene || RoleCount(data) == 0 || RoleCount(data) > kMaxRoles || game::session::PlayingAlone(g_base)) {
    return g_original(system, data, size, create, options);
  }
  alignas(16) SceneData copy;
  std::memcpy(copy.data(), data, copy.size());
  NameCast(copy.data());
  return g_original(system, copy.data(), size, create, options);
}

}  // namespace

void* FindCast(void* data, SceneData& copy) {
  const size_t count = data ? RoleCount(static_cast<const uint8_t*>(data)) : 0;
  if (count == 0 || count > kMaxRoles) {
    return data;
  }
  std::memcpy(copy.data(), data, copy.size());
  Role* roles = RolesOf(copy.data());
  int found = 0;
  int missing = 0;
  for (size_t i = 0; i < count; ++i) {
    if ((roles[i].actor & 0x80000000) == 0) {
      continue;
    }
    const Actor* a = FindNamed(roles, roles[i].actor);
    roles[i].actor = a ? actors::RefOf(a) : 0;
    ++(a ? found : missing);
  }
  if (found + missing == 0) {
    return data;
  }
  if (g_logs < kMaxLogs) {
    ++g_logs;
    log::Info("[Escena] Personajes de la escena: {} encontrados en esta PC, {} no están", found, missing);
  }
  return copy.data();
}

std::vector<Actor*> ActorsIn(void* data) {
  std::vector<Actor*> found;
  const size_t count = RoleCount(static_cast<const uint8_t*>(data));
  for (size_t i = 0; count <= kMaxRoles && i < count; ++i) {
    if (Actor* a = actors::FindByRef(g_base, RolesOf(static_cast<uint8_t*>(data))[i].actor)) {
      found.push_back(a);
    }
  }
  return found;
}

void Init(uintptr_t exeBase) { g_base = exeBase; }

void Tick() {
  if (!g_hooked) {
    g_hooked = hook::Install("Escena", "personajes de las escenas", g_base + kNetSpawnRva, kNetSpawnExpected,
                             &NetSpawnDetour, &g_original);
  }
}

}  // namespace so::scene_cast
