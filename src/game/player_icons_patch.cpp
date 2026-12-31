#include "game/player_icons_patch.hpp"

#include <array>
#include <span>
#include <string>
#include <string_view>

namespace so::game::player_icons_patch {
namespace {

using flash::Bytes;

// El símbolo del mapa y, en él, la etiqueta que coloca la flecha de esta PC. Es la última.
constexpr uint16_t kMapSprite = 96;
constexpr std::array<uint8_t, 28> kOwnArrow{0xBF, 0x06, 0x16, 0x00, 0x00, 0x00, 0x26, 0x13, 0x00, 0x5F,
                                            0x00, 0x20, 0x96, 0x00, 0x24, 0x18, 'p',  'l',  'a',  'y',
                                            'e',  'r',  'I',  'c',  'o',  'n',  '0',  0x00};
constexpr uint16_t kOwnArrowDepth = 0x13;
constexpr uint16_t kArrowSymbol = 0x5F;

// PlacePlayerIcon es privada: solo el propio menú puede llamarla. Su nombre completo es
// {tipo, espacio, texto}; con el espacio 1, el público, el mod también puede. Son los nombres
// de esa función y de la siguiente. El 1 se escribe en dos bytes para no mover nada.
constexpr std::array<uint8_t, 10> kPrivateName{0x07, 0xCD, 0x02, 0xF7, 0x14, 0x07, 0xCD, 0x02, 0xF8, 0x14};
constexpr std::array<uint8_t, 10> kPublicName{0x07, 0x81, 0x00, 0xF7, 0x14, 0x07, 0xCD, 0x02, 0xF8, 0x14};

// El punto de un jugador en el minimapa es el fotograma "down" de este símbolo.
constexpr uint16_t kDotSprite = 148;
constexpr std::array<uint8_t, 11> kDownLabel{0xFF, 0x0A, 0x05, 0x00, 0x00, 0x00, 'd', 'o', 'w', 'n', 0x00};
constexpr uint16_t kDotDepth = 1;
constexpr double kDotScale = 1.8;

// PlaceObject2: coloca un símbolo, o cambia el que ya está en esa profundidad.
constexpr uint16_t kPlaceTag = 26;
constexpr uint8_t kMove = 0x01;
constexpr uint8_t kHasSymbol = 0x02;
constexpr uint8_t kHasMatrix = 0x04;
constexpr uint8_t kHasColor = 0x08;
constexpr uint8_t kHasName = 0x20;

// Por cuánto se multiplica cada color. El negro del dibujo se queda negro.
struct Tint {
  double red, green, blue;
};
constexpr std::array<Tint, kMaxPlayers> kTints{{
    {1.00, 0.80, 0.10},  // Amarillo
    {0.25, 0.80, 1.00},  // Celeste
    {1.00, 0.40, 0.70},  // Rosa
    {0.50, 0.95, 0.25},  // Verde
    {1.00, 0.55, 0.15},  // Naranja
    {0.70, 0.50, 1.00},  // Morado
    {1.00, 0.30, 0.30},  // Rojo
    {0.20, 0.90, 0.75},  // Turquesa
}};
constexpr Tint kDotTint{0.45, 1.00, 1.75};  // El verde del punto se vuelve celeste.

// Flash guarda las matrices y los colores en campos que no miden bytes completos.
class BitWriter {
 public:
  void Write(int32_t value, int bits) {
    for (int bit = bits - 1; bit >= 0; --bit) {
      if (used_ % 8 == 0) {
        bytes_.push_back(0);
      }
      bytes_.back() |= static_cast<uint8_t>(((value >> bit) & 1) << (7 - used_ % 8));
      ++used_;
    }
  }
  const Bytes& Result() const { return bytes_; }

 private:
  Bytes bytes_;
  int used_ = 0;
};

Bytes Matrix(double scale, int x, int y) {
  constexpr int kBits = 20;
  constexpr int kTwips = 20;  // Unidades por píxel.
  const auto fixed = static_cast<int32_t>(scale * 0x10000);
  BitWriter out;
  out.Write(1, 1);  // Lleva escala.
  out.Write(kBits, 5);
  out.Write(fixed, kBits);
  out.Write(fixed, kBits);
  out.Write(0, 1);  // Sin giro.
  out.Write(kBits, 5);
  out.Write(x * kTwips, kBits);
  out.Write(y * kTwips, kBits);
  return out.Result();
}

Bytes Color(const Tint& tint) {
  constexpr int kBits = 10;
  constexpr double kOne = 256;
  BitWriter out;
  out.Write(0, 1);  // Nada que sumar.
  out.Write(1, 1);  // Sí que multiplicar.
  out.Write(kBits, 4);
  for (const double part : {tint.red, tint.green, tint.blue, 1.0}) {
    out.Write(static_cast<int32_t>(part * kOne), kBits);
  }
  return out.Result();
}

void Append(Bytes& out, std::span<const uint8_t> bytes) { out.insert(out.end(), bytes.begin(), bytes.end()); }

void Append16(Bytes& out, uint16_t value) {
  out.push_back(static_cast<uint8_t>(value));
  out.push_back(static_cast<uint8_t>(value >> 8));
}

Bytes PlaceTag(const Bytes& body) {
  constexpr uint16_t kLongLength = 0x3F;  // "La longitud va aparte, en 4 bytes".
  Bytes tag;
  Append16(tag, static_cast<uint16_t>(kPlaceTag << 6 | kLongLength));
  Append16(tag, static_cast<uint16_t>(body.size()));
  Append16(tag, 0);
  Append(tag, body);
  return tag;
}

Bytes PlaceArrow(int number) {
  constexpr int kOutOfSight = -20000;
  const std::string name = "playerIcon" + std::to_string(number);
  Bytes body{kHasSymbol | kHasMatrix | kHasColor | kHasName};
  Append16(body, static_cast<uint16_t>(kOwnArrowDepth + number));
  Append16(body, kArrowSymbol);
  Append(body, Matrix(1.0, kOutOfSight, kOutOfSight));
  Append(body, Color(kTints[static_cast<size_t>(number - 1)]));
  body.insert(body.end(), name.begin(), name.end());
  body.push_back(0);
  return PlaceTag(body);
}

}  // namespace

bool AddMapArrows(Bytes& map) {
  Bytes arrows(kOwnArrow.begin(), kOwnArrow.end());
  for (int number = 1; number <= kMaxPlayers; ++number) {
    Append(arrows, PlaceArrow(number));
  }
  return flash::ReplaceBytes(map, kPrivateName, kPublicName) &&
         flash::ReplaceInSprite(map, kMapSprite, kOwnArrow, arrows);
}

bool EnlargeRadarDots(Bytes& radar) {
  Bytes body{kMove | kHasMatrix | kHasColor};
  Append16(body, kDotDepth);
  Append(body, Matrix(kDotScale, 0, 0));
  Append(body, Color(kDotTint));
  Bytes frame(kDownLabel.begin(), kDownLabel.end());
  Append(frame, PlaceTag(body));
  return flash::ReplaceInSprite(radar, kDotSprite, kDownLabel, frame);
}

}  // namespace so::game::player_icons_patch
