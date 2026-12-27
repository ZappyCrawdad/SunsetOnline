#include "mod/class_probe.hpp"

#include "core/log.hpp"
#include "game/game_info.hpp"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <format>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace so {
namespace {

constexpr int kTicksBeforeScan = 16;  // Unos 8 s después de entrar a jugar.
constexpr size_t kChunk = 64 * 1024;  // Leemos las globales en bloques.
constexpr size_t kMaxHits = 60;
constexpr std::array<std::string_view, 3> kInteresting{"GameManager", "RiotSquad", "Mission"};

bool IsInteresting(const std::string& name) {
  for (const auto word : kInteresting) {
    if (name.find(word) != std::string::npos) {
      return true;
    }
  }
  return false;
}

// Sección .data de Sunset.exe (las variables globales). La tomamos de la
// copia descifrada del exe porque la cabecera en memoria no es fiable.
constexpr uintptr_t kDataRva = 0x30FF000;
constexpr size_t kDataSize = 0x14AD000;
// Cuántos bytes de cada objeto revisamos buscando punteros a otros objetos.
constexpr size_t kObjectBytes = 0x400;

bool LooksLikeHeap(const memory::Module& exe, uintptr_t value) {
  return value >= 0x10000 && value < 0x7FF000000000 && (value & 7) == 0 && !memory::Contains(exe, value);
}

// Recuerda el nombre de clase de cada tabla virtual para no leer el RTTI
// miles de veces. Guarda "" cuando la tabla no tiene nombre.
class ClassNames {
 public:
  explicit ClassNames(const memory::Module& exe) : exe_(exe) {}

  // Devuelve el nombre si "object" es un objeto con tabla virtual en el exe.
  const std::string* Of(uintptr_t object) {
    const auto vtable = memory::SafeRead<uintptr_t>(object);
    if (!vtable || !memory::Contains(exe_, *vtable)) {
      return nullptr;
    }
    auto [it, isNew] = cache_.try_emplace(*vtable);
    if (isNew) {
      it->second = memory::ClassName(exe_, object).value_or("");
    }
    return it->second.empty() ? nullptr : &it->second;
  }

 private:
  const memory::Module& exe_;
  std::unordered_map<uintptr_t, std::string> cache_;
};

}  // namespace

ClassProbe::ClassProbe(const memory::Module& exe) : exe_(exe) {}

void ClassProbe::Tick() {
  const bool inGameplay = game::IsCurrentMode(exe_, game::GameMode::Gameplay);
  if (inGameplay != wasInGameplay_) {
    wasInGameplay_ = inGameplay;
    ticksInGameplay_ = 0;
    scanned_ = false;
  }
  if (inGameplay && !scanned_ && ++ticksInGameplay_ >= kTicksBeforeScan) {
    scanned_ = true;
    Scan();
  }
}

// Dos niveles: global -> objeto -> objeto. Los gestores de partida no viven
// en una global directa (la 0.23 no encontró ninguno), sino dentro de otro
// objeto, así que también miramos los punteros que hay dentro de cada objeto.
void ClassProbe::Scan() const {
  log::Info("[sonda] Buscando gestores de partida (dos niveles)...");
  ClassNames names(exe_);
  std::set<std::string> seenLines;
  std::unordered_set<uintptr_t> visited;
  std::vector<uint8_t> buffer(kChunk);
  size_t hits = 0;

  const auto report = [&](const std::string& line) {
    if (hits < kMaxHits && seenLines.insert(line).second) {
      log::Info("[sonda]   {}", line);
      ++hits;
    }
  };

  const uintptr_t start = exe_.base + kDataRva;
  for (size_t offset = 0; offset < kDataSize && hits < kMaxHits; offset += kChunk) {
    const size_t length = std::min(kChunk, kDataSize - offset);
    if (!memory::SafeCopy(start + offset, buffer.data(), length)) {
      continue;
    }
    for (size_t k = 0; k + 8 <= length && hits < kMaxHits; k += 8) {
      uintptr_t object = 0;
      std::memcpy(&object, buffer.data() + k, sizeof(object));
      if (!LooksLikeHeap(exe_, object) || !visited.insert(object).second) {
        continue;
      }
      const std::string* outer = names.Of(object);
      if (!outer) {
        continue;
      }
      const std::string global = memory::Describe(exe_, start + offset + k, "Sunset.exe");
      if (IsInteresting(*outer)) {
        report(std::format("{} -> {}", global, *outer));
      }
      // Segundo nivel: punteros dentro del objeto.
      std::array<uintptr_t, kObjectBytes / 8> fields{};
      if (!memory::SafeCopy(object, fields.data(), sizeof(fields))) {
        continue;
      }
      for (size_t f = 1; f < fields.size(); ++f) {
        if (!LooksLikeHeap(exe_, fields[f])) {
          continue;
        }
        const std::string* inner = names.Of(fields[f]);
        if (inner && IsInteresting(*inner)) {
          report(std::format("{} -> {} +0x{:X} -> {}", global, *outer, f * 8, *inner));
        }
      }
    }
  }
  log::Info("[sonda] Listo: {} resultados, {} objetos revisados", hits, visited.size());
}

}  // namespace so
