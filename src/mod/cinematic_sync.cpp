#include "mod/cinematic_sync.hpp"

#include "core/hook_installer.hpp"
#include "core/log.hpp"
#include "game/component.hpp"
#include "mod/scene_cast.hpp"

#include <array>
#include <cstddef>

namespace so::cinematic_sync {
namespace {

// MakeScene(datos, activa) -> actor de la escena.
constexpr uintptr_t kMakeSceneRva = 0x199E900;
constexpr std::array<uint8_t, 18> kMakeSceneExpected{
    0x48, 0x8B, 0xC4,                          // mov rax, rsp
    0x55, 0x57, 0x41, 0x56,                    // push rbp / rdi / r14
    0x48, 0x8D, 0x68, 0x98,                    // lea rbp, [rax-0x68]
    0x48, 0x81, 0xEC, 0x50, 0x01, 0x00, 0x00,  // sub rsp, 0x150
};
using MakeSceneFn = void* (*)(void* data, bool active);
constexpr size_t kDataFileIdOffset = 0x10;

// Cinematic::Update(escena, segundos)
constexpr uintptr_t kUpdateRva = 0x19A1DE0;
constexpr std::array<uint8_t, 8> kUpdateExpected{
    0x48, 0x8B, 0xC4,        // mov rax, rsp
    0x57,                    // push rdi
    0x48, 0x83, 0xEC, 0x60,  // sub rsp, 0x60
};
using UpdateFn = void (*)(void* scene, float seconds);

// Cinematic::FollowHost(escena): copia el estado de la escena del anfitrión.
constexpr uintptr_t kFollowHostRva = 0x19A4D40;
constexpr std::array<uint8_t, 9> kFollowHostExpected{
    0x40, 0x53,              // push rbx
    0x48, 0x83, 0xEC, 0x20,  // sub rsp, 0x20
    0x8B, 0x41, 0x50,        // mov eax, [rcx+0x50]
};
using FollowHostFn = void (*)(void* scene);

constexpr uintptr_t kSceneTypeRva = 0x44E6C10;
constexpr size_t kStateOffset = 0x50;
constexpr int32_t kStateLoading = 1;
constexpr int32_t kStateReady = 6;  // Lista, todavía sin empezar.
constexpr size_t kFileKeyOffset = 0x58;
constexpr size_t kFileOffset = 0x60;
constexpr size_t kShotOffset = 0x68;
constexpr size_t kHostStateOffset = 0x238;
constexpr size_t kHostShotOffset = 0x244;

// La tabla de archivos de escenas ya cargados: se busca por id % tamaño y, si
// esa casilla es de otro, en las siguientes.
constexpr uintptr_t kFilesRva = 0x37AA970;
struct SceneFiles {
  uint8_t unknown1[0x10];
  const uint32_t* ids;
  const uint32_t* slots;
  uint32_t unknown2;
  uint32_t size;
  uint8_t unknown3[0x18];
  uint8_t* records;
  uint64_t recordSize;
};
static_assert(offsetof(SceneFiles, ids) == 0x10);
static_assert(offsetof(SceneFiles, size) == 0x24);
static_assert(offsetof(SceneFiles, records) == 0x40);
constexpr uint8_t kFileLoaded = 3;      // Primer byte del registro.
constexpr size_t kFileOwnKeyOffset = 0x04;

struct WaitingScene {
  void* scene = nullptr;
  uint32_t fileId = 0;
};

uintptr_t g_exeBase = 0;
bool g_makeHooked = false;
bool g_updateHooked = false;
bool g_followHooked = false;
MakeSceneFn g_originalMakeScene = nullptr;
UpdateFn g_originalUpdate = nullptr;
FollowHostFn g_originalFollowHost = nullptr;

// Solo en el hilo del juego.
std::array<WaitingScene, 16> g_waiting{};
size_t g_nextWaiting = 0;

template <class T>
T& Field(void* object, size_t offset) {
  return *reinterpret_cast<T*>(static_cast<uint8_t*>(object) + offset);
}

bool HasFile(void* scene) {
  void* file = Field<void*>(scene, kFileOffset);
  return file && Field<uint32_t>(file, kFileOwnKeyOffset) == Field<uint32_t>(scene, kFileKeyOffset);
}

void* FindLoadedFile(uint32_t id) {
  const auto& files = *reinterpret_cast<const SceneFiles*>(g_exeBase + kFilesRva);
  if (id == 0 || !files.ids || !files.slots || files.size == 0) {
    return nullptr;
  }
  uint32_t index = id % files.size;
  for (uint32_t checked = 0; checked < files.size && files.ids[index] != 0; ++checked) {
    if (files.ids[index] == id) {
      uint8_t* record = files.records + files.slots[index] * files.recordSize;
      return record[0] == kFileLoaded ? record : nullptr;
    }
    index = (index + 1) % files.size;
  }
  return nullptr;
}

WaitingScene* FindWaiting(void* scene) {
  for (WaitingScene& waiting : g_waiting) {
    if (waiting.scene == scene) {
      return &waiting;
    }
  }
  return nullptr;
}

void* MakeSceneDetour(void* data, bool active) {
  const uint32_t fileId = data ? Field<uint32_t>(data, kDataFileIdOffset) : 0;
  alignas(16) scene_cast::SceneData translated;
  void* actor = g_originalMakeScene(scene_cast::FindCast(data, translated), active);
  void* scene = actor ? game::FindComponent(g_exeBase, actor, kSceneTypeRva) : nullptr;
  if (scene) {
    // La memoria de una escena vieja se reutiliza: su apunte ya no vale.
    if (WaitingScene* old = FindWaiting(scene)) {
      *old = {};
    }
    if (!HasFile(scene)) {
      g_waiting[g_nextWaiting++ % g_waiting.size()] = {scene, fileId};
      log::Info("[Escena] La escena 0x{:08X} espera a que cargue su parte de la ciudad", fileId);
    }
  }
  return actor;
}

void UpdateDetour(void* scene, float seconds) {
  if (Field<int32_t>(scene, kStateOffset) == kStateLoading && !HasFile(scene)) {
    WaitingScene* waiting = FindWaiting(scene);
    void* file = waiting ? FindLoadedFile(waiting->fileId) : nullptr;
    if (!file) {
      return;
    }
    Field<uint32_t>(scene, kFileKeyOffset) = Field<uint32_t>(file, kFileOwnKeyOffset);
    Field<void*>(scene, kFileOffset) = file;
    log::Info("[Escena] La escena 0x{:08X} ya puede empezar", waiting->fileId);
    *waiting = {};
  }
  g_originalUpdate(scene, seconds);
}

void FollowHostDetour(void* scene) {
  // El juego solo cambia de toma si la del anfitrión es distinta, y una escena
  // sin empezar ya dice estar en la primera. Le quitamos la toma para que cuente.
  const int32_t hostShot = Field<int32_t>(scene, kHostShotOffset);
  if (Field<int32_t>(scene, kStateOffset) == kStateReady && Field<int32_t>(scene, kHostStateOffset) != kStateReady &&
      hostShot >= 0 && Field<int32_t>(scene, kShotOffset) == hostShot) {
    Field<int32_t>(scene, kShotOffset) = -1;
  }
  g_originalFollowHost(scene);
}

}  // namespace

void Init(uintptr_t exeBase) {
  g_exeBase = exeBase;
  scene_cast::Init(exeBase);
}

void Tick() {
  if (!g_makeHooked) {
    g_makeHooked = hook::Install("Escena", "creación de escenas", g_exeBase + kMakeSceneRva, kMakeSceneExpected,
                                 &MakeSceneDetour, &g_originalMakeScene);
  }
  // Los nombres que pone scene_cast los traduce MakeSceneDetour: sin él, no se pueden usar.
  if (g_originalMakeScene) {
    scene_cast::Tick();
  }
  // Sin los apuntes de MakeScene, una escena que espera no arrancaría nunca.
  if (g_originalMakeScene && !g_updateHooked) {
    g_updateHooked = hook::Install("Escena", "avance de las escenas", g_exeBase + kUpdateRva, kUpdateExpected,
                                   &UpdateDetour, &g_originalUpdate);
  }
  if (!g_followHooked) {
    g_followHooked = hook::Install("Escena", "escenas del anfitrión", g_exeBase + kFollowHostRva, kFollowHostExpected,
                                   &FollowHostDetour, &g_originalFollowHost);
  }
}

}  // namespace so::cinematic_sync
