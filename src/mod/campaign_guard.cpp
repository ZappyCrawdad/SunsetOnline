#include "mod/campaign_guard.hpp"

#include "core/log.hpp"

#include <cstddef>
#include <vector>

namespace so::campaign_guard {

const uintptr_t kSaveMissionsRva = 0x2C9C40;
const std::array<uint8_t, 10> kSaveMissionsExpected{
    0x48, 0x89, 0x5C, 0x24, 0x18,  // mov [rsp+18h], rbx
    0x48, 0x89, 0x6C, 0x24, 0x20,  // mov [rsp+20h], rbp
};
void (*g_originalSaveMissions)(void*, void*) = nullptr;

namespace {

// El "flujo" donde el juego escribe los datos: un bloque de memoria y cuánto
// llevamos escrito. Solo nombramos los campos que usamos.
struct Stream {
  void* owner;
  uint8_t* data;
  uint32_t capacity;
  uint32_t unknown1[2];
  uint32_t used;
  uint32_t alignment;
  uint8_t unknown2[0x3A];
  uint16_t flags;
  uint8_t unknown3[0x100];
};
static_assert(offsetof(Stream, data) == 0x08);
static_assert(offsetof(Stream, capacity) == 0x10);
static_assert(offsetof(Stream, used) == 0x1C);
static_assert(offsetof(Stream, alignment) == 0x20);
static_assert(offsetof(Stream, flags) == 0x5E);

constexpr uint16_t kFlagSwapBytes = 0x1;  // Escribe los números con los bytes al revés.
constexpr uint16_t kFlagOverflow = 0x4;   // No cupo todo.
constexpr uint32_t kAlignment = 0x10;
constexpr size_t kMaxSnapshotSize = 1024 * 1024;

// WriteBytes(flujo, datos, tamaño, alineación) -> true si cupo.
constexpr uintptr_t kWriteBytesRva = 0x1E66A30;

uintptr_t g_exeBase = 0;
std::vector<uint8_t> g_snapshot;

}  // namespace

void Init(uintptr_t exeBase) { g_exeBase = exeBase; }

void Capture(void* missionManager) {
  g_snapshot.clear();
  if (!g_originalSaveMissions) {
    log::Warn("[Guardado] El desvío aún no está instalado; las misiones de la campaña NO están protegidas");
    return;
  }
  std::vector<uint8_t> buffer(kMaxSnapshotSize);
  Stream stream{};
  stream.data = buffer.data();
  stream.capacity = static_cast<uint32_t>(buffer.size());
  stream.alignment = kAlignment;
  g_originalSaveMissions(missionManager, &stream);
  if ((stream.flags & kFlagOverflow) != 0 || stream.used == 0) {
    log::Warn("[Guardado] No pude hacer la foto de las misiones; la campaña NO está protegida");
    return;
  }
  buffer.resize(stream.used);
  g_snapshot = std::move(buffer);
  log::Info("[Guardado] Foto de las misiones de la campaña: {} bytes", g_snapshot.size());
}

void Release() { g_snapshot.clear(); }

void SaveMissionsDetour(void* missionManager, void* target) {
  auto* stream = static_cast<Stream*>(target);
  // Si algo no es como esperamos, guardamos como siempre: mejor un guardado
  // normal que uno a medias.
  const bool usable = stream->used == 0 && (stream->flags & kFlagSwapBytes) == 0;
  if (g_snapshot.empty() || !usable) {
    if (!g_snapshot.empty()) {
      log::Warn("[Guardado] Flujo inesperado (usados = {}, opciones = 0x{:X}); guardo sin protección", stream->used,
                stream->flags);
    }
    g_originalSaveMissions(missionManager, target);
    return;
  }
  const auto writeBytes = reinterpret_cast<bool (*)(void*, const void*, int64_t, int64_t)>(g_exeBase + kWriteBytesRva);
  if (writeBytes(stream, g_snapshot.data(), static_cast<int64_t>(g_snapshot.size()), 1)) {
    log::Info("[Guardado] El juego guardó; las misiones de la campaña quedan como al empezar ({} bytes)", g_snapshot.size());
  } else {
    log::Warn("[Guardado] La foto no cupo; guardo sin protección");
    g_originalSaveMissions(missionManager, target);
  }
}

}  // namespace so::campaign_guard
