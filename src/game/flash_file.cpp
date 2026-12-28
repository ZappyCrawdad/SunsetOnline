#include "game/flash_file.hpp"

#include <algorithm>
#include <cstring>

namespace so::game::flash {
namespace {

constexpr uint32_t kEndTag = 0;
constexpr uint32_t kShowFrameTag = 1;
constexpr uint32_t kSpriteTag = 39;      // Un símbolo con su propia línea de tiempo.
constexpr uint32_t kDoAbcTag = 82;       // La etiqueta que contiene el código ActionScript 3.
constexpr uint32_t kLongTagLength = 63;  // "La longitud va aparte, en 4 bytes".
constexpr size_t kFileLengthOffset = 4;  // Longitud total del archivo, en la cabecera.

// Lee en orden, sin salirse nunca del archivo.
class Reader {
 public:
  Reader(const Bytes& bytes, size_t position) : bytes_(bytes), position_(position) {}

  bool Ok() const { return ok_; }
  size_t Position() const { return position_; }

  void Skip(uint64_t count) {
    if (count > bytes_.size() - position_) {
      ok_ = false;
      position_ = bytes_.size();
    } else {
      position_ += static_cast<size_t>(count);
    }
  }
  uint8_t Byte() {
    if (position_ >= bytes_.size()) {
      ok_ = false;
      return 0;
    }
    return bytes_[position_++];
  }
  uint32_t Fixed(int size) {
    uint32_t value = 0;
    for (int i = 0; i < size; ++i) {
      value |= static_cast<uint32_t>(Byte()) << (8 * i);
    }
    return value;
  }
  uint32_t Number() {
    uint32_t value = 0;
    for (int shift = 0; shift < 35; shift += 7) {
      const uint8_t byte = Byte();
      value |= static_cast<uint32_t>(byte & 0x7F) << shift;
      if ((byte & 0x80) == 0) {
        break;
      }
    }
    return value;
  }

 private:
  const Bytes& bytes_;
  size_t position_;
  bool ok_ = true;
};

struct Tag {
  size_t lengthField = 0;  // Dónde está apuntada la longitud de la etiqueta.
  size_t begin = 0;
  size_t end = 0;
};

// Busca la primera etiqueta de ese tipo que cumpla `matches(principio, longitud)`.
template <typename Predicate>
std::optional<Tag> FindTag(const Bytes& file, uint32_t type, Predicate matches) {
  constexpr size_t kFirstField = 8;
  if (file.size() <= kFirstField || std::memcmp(file.data(), "GFX", 3) != 0) {
    return std::nullopt;  // "CFX" sería un archivo comprimido.
  }
  // Cabecera: el tamaño del escenario (campos de N bits), fotogramas por segundo y su número.
  const size_t bits = file[kFirstField] >> 3;
  Reader reader(file, kFirstField);
  reader.Skip((5 + 4 * bits + 7) / 8 + 4);
  while (reader.Ok() && reader.Position() < file.size()) {
    const uint32_t header = reader.Fixed(2);
    const size_t lengthField = reader.Position();
    uint32_t length = header & 0x3F;
    const bool isLong = length == kLongTagLength;
    if (isLong) {
      length = reader.Fixed(4);
    }
    const size_t begin = reader.Position();
    reader.Skip(length);
    if (reader.Ok() && isLong && (header >> 6) == type && matches(begin, length)) {
      return Tag{lengthField, begin, begin + length};
    }
  }
  return std::nullopt;
}

std::optional<Tag> FindCode(const Bytes& file) {
  return FindTag(file, kDoAbcTag, [](size_t, uint32_t) { return true; });
}

std::optional<Tag> FindSprite(const Bytes& file, uint16_t id) {
  return FindTag(file, kSpriteTag, [&](size_t begin, uint32_t length) {
    return length >= 2 && Reader(file, begin).Fixed(2) == id;
  });
}

// Comprueba que las etiquetas del símbolo sigan encadenadas hasta el final. Si a una le
// sobra o le falta un byte, el juego lee mal todas las siguientes y no dibuja nada.
bool IsWellFormed(const Bytes& file, const Tag& sprite) {
  Reader reader(file, sprite.begin);
  reader.Skip(4);  // Número del símbolo y de fotogramas.
  uint32_t frames = 0;
  while (reader.Ok() && reader.Position() < sprite.end) {
    const uint32_t header = reader.Fixed(2);
    const uint32_t length = (header & 0x3F) == kLongTagLength ? reader.Fixed(4) : header & 0x3F;
    const uint32_t type = header >> 6;
    if (type == kEndTag) {
      return length == 0 && reader.Position() == sprite.end && frames == Reader(file, sprite.begin + 2).Fixed(2);
    }
    frames += type == kShowFrameTag;
    reader.Skip(length);
  }
  return false;
}

void Write32(Bytes& file, size_t position, uint32_t value) {
  for (int i = 0; i < 4; ++i) {
    file[position + i] = static_cast<uint8_t>(value >> (8 * i));
  }
}

// Cambia un trozo de una etiqueta y corrige la longitud de la etiqueta y del archivo.
void Splice(Bytes& file, const Tag& tag, size_t position, size_t oldSize, const Bytes& replacement) {
  const auto begin = file.begin() + static_cast<std::ptrdiff_t>(position);
  const auto next = file.erase(begin, begin + static_cast<std::ptrdiff_t>(oldSize));
  file.insert(next, replacement.begin(), replacement.end());
  Write32(file, tag.lengthField, static_cast<uint32_t>(tag.end - tag.begin + replacement.size() - oldSize));
  Write32(file, kFileLengthOffset, static_cast<uint32_t>(file.size()));
}

// Dónde está `piece`, si aparece una sola vez.
std::optional<size_t> FindOnce(std::span<const uint8_t> bytes, std::span<const uint8_t> piece) {
  const auto found = std::ranges::search(bytes, piece);
  if (found.empty() || !std::ranges::search(found.end(), bytes.end(), piece.begin(), piece.end()).empty()) {
    return std::nullopt;
  }
  return static_cast<size_t>(found.begin() - bytes.begin());
}

}  // namespace

void AppendNumber(Bytes& out, uint32_t value) {
  while (value > 0x7F) {
    out.push_back(static_cast<uint8_t>(value | 0x80));
    value >>= 7;
  }
  out.push_back(static_cast<uint8_t>(value));
}

std::optional<uint32_t> AddStrings(Bytes& file, std::span<const std::string_view> texts) {
  const auto code = FindCode(file);
  if (!code) {
    return std::nullopt;
  }
  Reader reader(file, code->begin);
  reader.Skip(4);  // Opciones de la etiqueta.
  while (reader.Ok() && reader.Byte() != 0) {
  }  // Nombre del bloque.
  reader.Skip(4);  // Versión.
  for (int pool = 0; pool < 2; ++pool) {  // Listas de enteros con y sin signo.
    for (uint32_t count = reader.Number(); reader.Ok() && count > 1; --count) {
      reader.Number();
    }
  }
  if (const uint32_t doubles = reader.Number(); doubles > 1) {
    reader.Skip((doubles - 1) * uint64_t{8});
  }
  // La lista de textos: cuántos hay (contando uno vacío que no se guarda) y los textos.
  const size_t countPosition = reader.Position();
  const uint32_t count = reader.Number();
  const size_t firstText = reader.Position();
  for (uint32_t i = 1; reader.Ok() && i < count; ++i) {
    reader.Skip(reader.Number());
  }
  const size_t end = reader.Position();
  if (!reader.Ok() || count == 0 || end > code->end) {
    return std::nullopt;
  }

  Bytes pool;
  AppendNumber(pool, count + static_cast<uint32_t>(texts.size()));
  pool.insert(pool.end(), file.begin() + static_cast<std::ptrdiff_t>(firstText),
              file.begin() + static_cast<std::ptrdiff_t>(end));
  for (std::string_view text : texts) {
    AppendNumber(pool, static_cast<uint32_t>(text.size()));
    pool.insert(pool.end(), text.begin(), text.end());
  }
  Splice(file, *code, countPosition, end - countPosition, pool);
  return count;
}

bool ReplaceMethodStart(Bytes& file, std::span<const uint8_t> original, std::span<const uint8_t> replacement) {
  return ReplaceInMethod(file, original, original, replacement);
}

bool ReplaceInMethod(Bytes& file, std::span<const uint8_t> start, std::span<const uint8_t> original,
                     std::span<const uint8_t> replacement) {
  const auto code = FindCode(file);
  const auto method = code ? FindOnce(file, start) : std::nullopt;
  // Justo antes del código está su longitud. Su último byte es menor que 0x80 y los anteriores no.
  if (!method || *method <= code->begin || *method + start.size() > code->end || file[*method - 1] >= 0x80) {
    return false;
  }
  size_t lengthPosition = *method - 1;
  while (lengthPosition > code->begin && file[lengthPosition - 1] >= 0x80) {
    --lengthPosition;
  }
  const uint32_t length = Reader(file, lengthPosition).Number();
  if (length > code->end - *method) {
    return false;
  }
  const std::span<const uint8_t> body(file.data() + *method, length);
  const auto piece = FindOnce(body, original);
  if (!piece) {
    return false;
  }

  Bytes bytes;
  AppendNumber(bytes, static_cast<uint32_t>(length - original.size() + replacement.size()));
  bytes.insert(bytes.end(), body.begin(), body.begin() + static_cast<std::ptrdiff_t>(*piece));
  bytes.insert(bytes.end(), replacement.begin(), replacement.end());
  Splice(file, *code, lengthPosition, *method - lengthPosition + *piece + original.size(), bytes);
  return true;
}

bool ReplaceInSprite(Bytes& file, uint16_t spriteId, std::span<const uint8_t> original,
                     std::span<const uint8_t> replacement) {
  const auto sprite = FindSprite(file, spriteId);
  if (!sprite) {
    return false;
  }
  const auto position =
      FindOnce(std::span<const uint8_t>(file.data() + sprite->begin, sprite->end - sprite->begin), original);
  if (!position) {
    return false;
  }
  Bytes patched = file;
  Splice(patched, *sprite, sprite->begin + *position, original.size(), Bytes(replacement.begin(), replacement.end()));
  const auto result = FindSprite(patched, spriteId);
  if (!result || !IsWellFormed(patched, *result)) {
    return false;
  }
  file = std::move(patched);
  return true;
}

bool ReplaceBytes(Bytes& file, std::span<const uint8_t> original, std::span<const uint8_t> replacement) {
  const auto position = FindOnce(file, original);
  if (!position || original.size() != replacement.size()) {
    return false;
  }
  std::ranges::copy(replacement, file.begin() + static_cast<std::ptrdiff_t>(*position));
  return true;
}

}  // namespace so::game::flash
