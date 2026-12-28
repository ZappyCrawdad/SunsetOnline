#include "mod/chaos_background.hpp"

#include "core/hook_installer.hpp"
#include "core/log.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstring>
#include <fstream>
#include <iterator>
#include <span>
#include <vector>

namespace so::chaos_background {
namespace {

constexpr const char* kFileName = "chaos_squad_fondo.bc7";
constexpr size_t kPixelBytes = 1920 * 1080;  // BC7: un byte por píxel.

// Texture::Load(imagen, datos): crea la imagen de la tarjeta de video.
constexpr uintptr_t kLoadTextureRva = 0x1850200;
constexpr std::array<uint8_t, 14> kLoadTextureExpected{
    0x48, 0x89, 0x4C, 0x24, 0x08,  // mov [rsp+8], rcx
    0x55, 0x53, 0x56, 0x57,        // push rbp, rbx, rsi, rdi
    0x48, 0x8D, 0x6C, 0x24, 0xF8,  // lea rbp, [rsp-8]
};

struct TextureData {
  void* unknown[2];
  const uint8_t* header;
  void* unknown2;
  const uint8_t* pixels;
};
static_assert(offsetof(TextureData, header) == 0x10);
static_assert(offsetof(TextureData, pixels) == 0x20);

using LoadTextureFn = uintptr_t (*)(void* texture, TextureData* data);

// Dentro de la cabecera (0x54 bytes): tamaño de los píxeles, ancho, alto y formato.
constexpr size_t kSizeOffset = 0x30;
constexpr size_t kWidthOffset = 0x3C;
constexpr size_t kHeightOffset = 0x3E;
constexpr size_t kFormatOffset = 0x44;
constexpr uint8_t kFormatBc7 = 98;

// Hay cientos de imágenes de ese tamaño: a la que buscamos la reconocemos por la
// huella (FNV-1a) de un trozo de su centro.
constexpr size_t kSampleOffset = kPixelBytes / 2;
constexpr size_t kSampleBytes = 4096;
constexpr uint64_t kSampleHash = 0x7C41339353695DD8;

uintptr_t g_exeBase = 0;
bool g_hooked = false;
std::vector<uint8_t> g_pixels;
LoadTextureFn g_originalLoadTexture = nullptr;
std::atomic<bool> g_logged{false};

uint64_t Fingerprint(std::span<const uint8_t> bytes) {
  uint64_t hash = 0xCBF29CE484222325;
  for (const uint8_t byte : bytes) {
    hash = (hash ^ byte) * 0x100000001B3;
  }
  return hash;
}

template <class T>
T ReadField(const uint8_t* bytes, size_t offset) {
  T value;
  std::memcpy(&value, bytes + offset, sizeof(value));
  return value;
}

bool IsOurs(const TextureData& data) {
  return data.header && data.pixels && ReadField<uint16_t>(data.header, kWidthOffset) == 1920 &&
         ReadField<uint16_t>(data.header, kHeightOffset) == 1080 && data.header[kFormatOffset] == kFormatBc7 &&
         ReadField<uint32_t>(data.header, kSizeOffset) == kPixelBytes &&
         Fingerprint({data.pixels + kSampleOffset, kSampleBytes}) == kSampleHash;
}

uintptr_t LoadTextureDetour(void* texture, TextureData* data) {
  if (!data || !IsOurs(*data)) {
    return g_originalLoadTexture(texture, data);
  }
  if (!g_logged.exchange(true)) {
    log::Info("[Fondo] Pongo la imagen de {} en la pantalla de Pelotón Caos", kFileName);
  }
  const uint8_t* original = data->pixels;
  data->pixels = g_pixels.data();
  const uintptr_t result = g_originalLoadTexture(texture, data);
  data->pixels = original;  // El juego libera después su propia memoria.
  return result;
}

}  // namespace

void Init(uintptr_t exeBase, const std::filesystem::path& modDirectory) {
  g_exeBase = exeBase;
  std::ifstream file(modDirectory / kFileName, std::ios::binary);
  if (!file) {
    log::Info("[Fondo] No hay {}; la pantalla de Pelotón Caos usa su dibujo original", kFileName);
    return;
  }
  g_pixels.assign(std::istreambuf_iterator<char>(file), {});
  if (g_pixels.size() != kPixelBytes) {
    log::Warn("[Fondo] {} mide {} bytes y debería medir {}; no lo uso", kFileName, g_pixels.size(), kPixelBytes);
    g_pixels.clear();
  }
}

void Tick() {
  if (!g_hooked && !g_pixels.empty()) {
    g_hooked = hook::Install("Fondo", "cargar imágenes", g_exeBase + kLoadTextureRva, kLoadTextureExpected,
                             &LoadTextureDetour, &g_originalLoadTexture);
  }
}

bool Available() { return g_originalLoadTexture != nullptr; }

}  // namespace so::chaos_background
