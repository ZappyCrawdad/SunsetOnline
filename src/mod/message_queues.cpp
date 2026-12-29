#include "mod/message_queues.hpp"

#include "core/hook_installer.hpp"
#include "core/log.hpp"

#include <windows.h>

#include <array>
#include <atomic>
#include <cstddef>

namespace so::message_queues {
namespace {

// Reset(cola): el juego la llama al preparar cada partida, cuando la cola está
// vacía. Es el único momento seguro para cambiarle la memoria.
constexpr uintptr_t kResetRva = 0x1E5AD10;
constexpr std::array<uint8_t, 14> kResetExpected{
    0x8B, 0x41, 0x0C,                          // mov eax, [rcx+0x0C]
    0x48, 0xC1, 0xE0, 0x20,                    // shl rax, 0x20
    0xC7, 0x41, 0x10, 0x00, 0x00, 0x00, 0x00,  // mov dword ptr [rcx+0x10], 0
};
using ResetFn = void (*)(void* queue);

struct Queue {
  uint8_t* buffer;
  uint32_t unknown;
  uint32_t capacity;
};
static_assert(offsetof(Queue, capacity) == 0x0C);

constexpr uintptr_t kToEveryoneRva = 0x4283F80;
constexpr uintptr_t kOutgoingRva = 0x4284010;
constexpr uintptr_t kServerRva = 0x4284088;       // Puntero al que responde a quien acaba de cargar...
constexpr size_t kServerAnswersOffset = 0x4B0;  // ...y dentro, el puntero a su cola.
constexpr uint32_t kSmallCapacity = 32 * 1024;
constexpr uint32_t kAnswersCapacity = 256 * 1024;
constexpr uint32_t kNewCapacity = 8 * 1024 * 1024;

// Donde el juego avisa de que un mensaje no cupo y lo tira (dos llamadas a su log).
constexpr uintptr_t kGameLogRva = 0x18584F0;
constexpr std::array<uintptr_t, 2> kDroppedCallRvas{0x1858646, 0x185885A};

struct BigQueue {
  const char* name;
  uint32_t originalCapacity;
  void* buffer = nullptr;  // Se reserva una vez y se reutiliza en cada partida.
};
std::array<BigQueue, 3> g_queues{{
    {"para todos", kSmallCapacity},
    {"de salida", kSmallCapacity},
    {"de respuestas", kAnswersCapacity},
}};

uintptr_t g_exeBase = 0;
bool g_resetHooked = false;
std::array<bool, kDroppedCallRvas.size()> g_dropHooked{};
ResetFn g_originalReset = nullptr;
std::atomic<uint32_t> g_dropped{0};

BigQueue* FindQueue(uintptr_t queue) {
  if (queue == g_exeBase + kToEveryoneRva) {
    return &g_queues[0];
  }
  if (queue == g_exeBase + kOutgoingRva) {
    return &g_queues[1];
  }
  const auto server = *reinterpret_cast<const uintptr_t*>(g_exeBase + kServerRva);
  if (server != 0 && queue == *reinterpret_cast<const uintptr_t*>(server + kServerAnswersOffset)) {
    return &g_queues[2];
  }
  return nullptr;
}

void Enlarge(Queue& queue, BigQueue& big) {
  if (!queue.buffer || queue.capacity != big.originalCapacity) {
    return;  // Aún sin preparar, o ya es la nuestra.
  }
  if (!big.buffer) {
    big.buffer = VirtualAlloc(nullptr, kNewCapacity, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
  }
  if (!big.buffer) {
    log::Warn("[Colas] Sin memoria para agrandar la cola {}", big.name);
    return;
  }
  queue.buffer = static_cast<uint8_t*>(big.buffer);
  queue.capacity = kNewCapacity;
  log::Info("[Colas] Cola {}: de {} KB a {} KB", big.name, big.originalCapacity / 1024, kNewCapacity / 1024);
}

void ResetDetour(void* queue) {
  if (BigQueue* big = FindQueue(reinterpret_cast<uintptr_t>(queue))) {
    Enlarge(*static_cast<Queue*>(queue), *big);
  }
  g_originalReset(queue);
}

void OnMessageDropped() {
  const uint32_t count = ++g_dropped;
  if (count <= 5 || count % 100 == 0) {
    log::Warn("[Colas] El juego tiró un mensaje para los demás jugadores porque no cabía (van {})", count);
  }
}

}  // namespace

void Init(uintptr_t exeBase) { g_exeBase = exeBase; }

void Tick() {
  if (!g_resetHooked) {
    g_resetHooked = hook::Install("Colas", "colas de mensajes", g_exeBase + kResetRva, kResetExpected, &ResetDetour,
                                  &g_originalReset);
  }
  for (size_t i = 0; i < kDroppedCallRvas.size(); ++i) {
    if (!g_dropHooked[i]) {
      g_dropHooked[i] = hook::RedirectCall(g_exeBase + kDroppedCallRvas[i], g_exeBase + kGameLogRva,
                                           reinterpret_cast<const void*>(&OnMessageDropped)) !=
                        hook::CallHookResult::NotReady;
    }
  }
}

}  // namespace so::message_queues
