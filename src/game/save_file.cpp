#include "game/save_file.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <vector>

namespace so::game::save_file {
namespace {

constexpr std::string_view kMagic = "1TAD";
constexpr size_t kSizeOffset = 8;   // Tamaño sin el relleno ni la suma del final.
constexpr size_t kCountOffset = 12;
constexpr size_t kTableOffset = 16;
constexpr uint32_t kMaxSections = 64;
constexpr size_t kAlignment = 16;
constexpr size_t kChecksumSize = sizeof(uint64_t);

constexpr uint32_t kMissionsId = 0xEB364589;  // "M9SN": el estado de cada misión.
constexpr uint32_t kGameId = 0xD436A987;      // "GAME": datos generales.
constexpr size_t kGameHeaderSize = 0x60;      // Si coincide, las dos partidas tienen la misma forma.
constexpr size_t kPendingMissionOffset = 0x70;
constexpr size_t kPendingMissionSize = 12;

struct Section {
  uint32_t id;
  uint32_t offset;
  uint32_t size;
};
static_assert(sizeof(Section) == 12);

template <class T>
T Read(std::string_view data, size_t offset) {
  T value;
  std::memcpy(&value, data.data() + offset, sizeof(value));
  return value;
}

template <class T>
void Write(std::string& data, size_t offset, const T& value) {
  std::memcpy(data.data() + offset, &value, sizeof(value));
}

// CRC-64, con el mismo valor inicial que usa el juego.
constexpr uint64_t kPolynomial = 0xC96C5795D7870F42;

constexpr std::array<uint64_t, 256> MakeChecksumTable() {
  std::array<uint64_t, 256> table{};
  for (size_t i = 0; i < table.size(); ++i) {
    uint64_t value = i;
    for (int bit = 0; bit < 8; ++bit) {
      value = (value >> 1) ^ ((value & 1) != 0 ? kPolynomial : 0);
    }
    table[i] = value;
  }
  return table;
}

uint64_t Checksum(std::string_view data) {
  static constexpr auto kTable = MakeChecksumTable();
  uint64_t sum = kPolynomial;
  for (const char byte : data) {
    sum = kTable[(sum ^ static_cast<uint8_t>(byte)) & 0xFF] ^ (sum >> 8);
  }
  return sum;
}

std::optional<std::vector<Section>> Sections(std::string_view save) {
  if (!IsWhole(save)) {
    return std::nullopt;
  }
  const auto count = Read<uint32_t>(save, kCountOffset);
  const size_t tableEnd = kTableOffset + count * sizeof(Section);
  const size_t dataEnd = save.size() - kChecksumSize;
  if (count == 0 || count > kMaxSections || tableEnd > dataEnd) {
    return std::nullopt;
  }
  std::vector<Section> sections(count);
  std::memcpy(sections.data(), save.data() + kTableOffset, count * sizeof(Section));
  const bool valid = std::ranges::all_of(sections, [&](const Section& s) {
    return s.offset >= tableEnd && uint64_t{s.offset} + s.size <= dataEnd;
  });
  return valid ? std::optional(std::move(sections)) : std::nullopt;
}

// Los datos de una sección, o vacío si no está.
std::string_view Find(std::string_view save, const std::vector<Section>& sections, uint32_t id) {
  const auto it = std::ranges::find(sections, id, &Section::id);
  return it == sections.end() ? std::string_view{} : save.substr(it->offset, it->size);
}

void PadTo16(std::string& data) { data.resize((data.size() + kAlignment - 1) / kAlignment * kAlignment, '\0'); }

// "GAME" con la misión pendiente de la otra partida.
std::string WithPendingMission(std::string_view game, std::string_view story) {
  std::string result(game);
  constexpr size_t kEnd = kPendingMissionOffset + kPendingMissionSize;
  if (game.size() >= kEnd && story.size() >= kEnd && game.substr(0, kGameHeaderSize) == story.substr(0, kGameHeaderSize)) {
    result.replace(kPendingMissionOffset, kPendingMissionSize, story.substr(kPendingMissionOffset, kPendingMissionSize));
  }
  return result;
}

}  // namespace

bool IsWhole(std::string_view save) {
  if (!save.starts_with(kMagic) || save.size() < kTableOffset + kChecksumSize) {
    return false;
  }
  const size_t bodySize = save.size() - kChecksumSize;
  return Read<uint64_t>(save, bodySize) == Checksum(save.substr(0, bodySize));
}

std::optional<std::string> WithStoryOf(std::string_view character, std::string_view story) {
  auto sections = Sections(character);
  const auto storySections = Sections(story);
  if (!sections || !storySections) {
    return std::nullopt;
  }
  const std::string_view missions = Find(story, *storySections, kMissionsId);
  if (missions.empty() || Find(character, *sections, kMissionsId).empty()) {
    return std::nullopt;
  }

  // Volvemos a escribir las secciones en el mismo orden: la de misiones puede cambiar de tamaño.
  std::vector<Section*> order;
  for (Section& section : *sections) {
    order.push_back(&section);
  }
  std::ranges::sort(order, {}, &Section::offset);
  std::string result(character.substr(0, order.front()->offset));
  for (Section* section : order) {
    std::string data(character.substr(section->offset, section->size));
    if (section->id == kMissionsId) {
      data = missions;
    } else if (section->id == kGameId) {
      data = WithPendingMission(data, Find(story, *storySections, kGameId));
    }
    PadTo16(result);
    section->offset = static_cast<uint32_t>(result.size());
    section->size = static_cast<uint32_t>(data.size());
    result += data;
  }
  Write(result, kSizeOffset, static_cast<uint32_t>(result.size()));
  std::memcpy(result.data() + kTableOffset, sections->data(), sections->size() * sizeof(Section));
  PadTo16(result);
  const uint64_t checksum = Checksum(result);
  result.append(reinterpret_cast<const char*>(&checksum), sizeof(checksum));
  return result;
}

}  // namespace so::game::save_file
