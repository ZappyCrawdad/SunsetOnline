#include "mod/game_fixes.hpp"

#include "core/byte_patch.hpp"
#include "core/call_hook.hpp"
#include "core/log.hpp"
#include "game/net_info.hpp"

#include <array>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <span>
#include <vector>

namespace so {
namespace {

// Un arreglo: dónde, qué bytes esperamos ahí y cómo construir los nuevos.
// `build` recibe la dirección real; devuelve vacío si no pudo prepararse.
struct Fix {
  const char* name;
  uint32_t rva;
  std::span<const uint8_t> expected;
  std::vector<uint8_t> (*build)(uintptr_t address);
};

// Añade "jmp [rip+0]; dq destino" (14 bytes): un salto a cualquier dirección.
void AppendAbsoluteJump(std::vector<uint8_t>& code, uintptr_t target) {
  const uint8_t jump[] = {0xFF, 0x25, 0x00, 0x00, 0x00, 0x00};
  code.insert(code.end(), std::begin(jump), std::end(jump));
  for (int i = 0; i < 8; ++i) {
    code.push_back(static_cast<uint8_t>(target >> (8 * i)));
  }
}

// Cambia `size` bytes por "jmp rel32 a `cave`" y rellena el resto con nop.
std::vector<uint8_t> JumpTo(uintptr_t address, const void* cave, size_t size) {
  std::vector<uint8_t> code(size, 0x90);
  const auto distance = static_cast<int32_t>(reinterpret_cast<intptr_t>(cave) - static_cast<intptr_t>(address + 5));
  code[0] = 0xE9;
  std::memcpy(code.data() + 1, &distance, sizeof(distance));
  return code;
}

// --- Arreglo 2: el invitado se cerraba a los pocos segundos de entrar -------
// En Sunset.exe+0x2111ABC el juego lee un objeto (r14) que a veces no existe
// (puntero nulo) y se cierra. Unas líneas después el propio juego sí comprueba
// si r14 es nulo, así que lo hacemos antes: si es nulo, saltamos el bloque
// que lo usa (hasta +0x2111B31, donde el código ya sabe manejarlo).
constexpr uint32_t kNullObjectRva = 0x2111ABC;
constexpr uint32_t kNullObjectResumeRva = 0x2111AC5;  // Instrucción siguiente a las que movemos.
constexpr uint32_t kNullObjectSkipRva = 0x2111B31;
constexpr std::array<uint8_t, 9> kNullObjectExpected{
    0x41, 0x8B, 0x4E, 0x2C,        // mov ecx, [r14+0x2C]
    0x48, 0x8D, 0x54, 0x24, 0x30,  // lea rdx, [rsp+0x30]
};

// Copia `cave` a memoria cercana y devuelve el salto (de `patchSize` bytes)
// que lo sustituye en `address`. El código de `cave` debe terminar saltando de
// vuelta al juego por su cuenta.
std::vector<uint8_t> InstallCave(uintptr_t address, size_t patchSize, const std::vector<uint8_t>& cave) {
  void* page = hook::AllocateCodeNear(address, cave.data(), cave.size());
  if (!page) {
    return {};
  }
  return JumpTo(address, page, patchSize);
}

// --- Arreglo 1: el anfitrión se cerraba cuando alguien se unía -------------
// Al unirse un jugador, el anfitrión le manda sus misiones activas en el
// mensaje "MissionStateActiveMissionStoreSync". NetMessage_WriteChunkedField
// parte cada misión (2 KB) en trozos de 32 bytes llamados "0_", "1_", ... y
// busca cada nombre en la plantilla del mensaje. La plantilla solo tiene
// hueco para 1 KB: para los trozos que no caben la búsqueda devuelve -1 y el
// juego copia el trozo ANTES de su tabla, pisando el puntero a la plantilla
// (EXCEPCIÓN 0xC0000005 en Sunset.exe+0x124CB4B).
// Versiones anteriores no mandaban la lista. Ahora comprobamos el índice: si
// no cabe, saltamos ese trozo (+0x124CB67, donde el juego pasa al siguiente).
// Así el invitado recibe todo lo que cabe en el mensaje.
constexpr uint32_t kChunkIndexRva = 0x124CAFB;
constexpr uint32_t kChunkIndexResumeRva = 0x124CB06;
constexpr uint32_t kChunkIndexSkipRva = 0x124CB67;
constexpr std::array<uint8_t, 11> kChunkIndexExpected{
    0x48, 0x63, 0xF0,                                // movsxd rsi, eax   (índice del trozo)
    0x80, 0xBC, 0x1E, 0x10, 0x04, 0x00, 0x00, 0x00,  // cmp byte [rsi+rbx+0x410], 0
};

std::vector<uint8_t> BuildChunkIndexFix(uintptr_t address) {
  const uintptr_t base = address - kChunkIndexRva;
  std::vector<uint8_t> cave{0x48, 0x8B, 0x0B,                          // mov rcx, [rbx]        (plantilla)
                            0x0F, 0xB6, 0x89, 0xEC, 0x00, 0x00, 0x00,  // movzx ecx, byte [rcx+0xEC] (nº de huecos)
                            0x39, 0xC8,                                // cmp eax, ecx (sin signo: -1 es enorme)
                            0x72, 0x0E};                               // jb +14 (cabe: seguir normal)
  AppendAbsoluteJump(cave, base + kChunkIndexSkipRva);  // No cabe: saltar este trozo.
  cave.insert(cave.end(), kChunkIndexExpected.begin(), kChunkIndexExpected.end());
  AppendAbsoluteJump(cave, base + kChunkIndexResumeRva);  // jmp no cambia los flags del cmp.
  return InstallCave(address, kChunkIndexExpected.size(), cave);
}


std::vector<uint8_t> BuildNullObjectFix(uintptr_t address) {
  const uintptr_t base = address - kNullObjectRva;
  std::vector<uint8_t> cave{0x4D, 0x85, 0xF6,  // test r14, r14
                            0x75, 0x0E};       // jnz +14 (saltar el "jmp" de abajo)
  AppendAbsoluteJump(cave, base + kNullObjectSkipRva);  // r14 nulo: saltar el bloque.
  cave.insert(cave.end(), kNullObjectExpected.begin(), kNullObjectExpected.end());  // Lo que había.
  AppendAbsoluteJump(cave, base + kNullObjectResumeRva);
  return InstallCave(address, kNullObjectExpected.size(), cave);
}

// --- Arreglo 3: el invitado se cerraba al cerrar una pantalla del menú -------
// Al quitar una pantalla de la pila de menús, el juego mira la que queda
// arriba sin comprobar que exista (Sunset.exe+0x1E84AB9, puntero nulo). Si la
// pila está vacía el propio juego deja esos dos valores en 0; hacemos lo mismo
// cuando la pantalla de arriba no existe.
constexpr uint32_t kUiStackTopRva = 0x1E84AB9;
constexpr uint32_t kUiStackTopResumeRva = 0x1E84AC1;
constexpr std::array<uint8_t, 8> kUiStackTopExpected{
    0x48, 0x8B, 0x69, 0x20,  // mov rbp, [rcx+0x20]
    0x4C, 0x8B, 0x75, 0x28,  // mov r14, [rbp+0x28]
};

std::vector<uint8_t> BuildUiStackTopFix(uintptr_t address) {
  const uintptr_t base = address - kUiStackTopRva;
  // rbp y r14 ya valen 0 aquí (el juego los pone a 0 justo antes).
  std::vector<uint8_t> cave{
      0x48, 0x85, 0xC9,        // test rcx, rcx
      0x74, 0x0D,              // jz fin (sin pantalla: rbp = r14 = 0)
      0x48, 0x8B, 0x69, 0x20,  // mov rbp, [rcx+0x20]
      0x48, 0x85, 0xED,        // test rbp, rbp
      0x74, 0x04,              // jz fin
      0x4C, 0x8B, 0x75, 0x28,  // mov r14, [rbp+0x28]
  };
  AppendAbsoluteJump(cave, base + kUiStackTopResumeRva);  // fin
  return InstallCave(address, kUiStackTopExpected.size(), cave);
}

// --- Arreglo 4: continuación del 3 ------------------------------------------
// Sin pantalla arriba, unas líneas después el juego avisa al resto del menú
// usando [rbp+0x20] (con rbp = 0) y se cierra dentro de Windows. Si rbp es 0,
// nos saltamos solo ese aviso (la llamada de Sunset.exe+0x1E84B0F).
constexpr uint32_t kUiStackNotifyRva = 0x1E84AF9;
constexpr uint32_t kUiStackNotifyResumeRva = 0x1E84B00;
constexpr uint32_t kUiStackNotifySkipRva = 0x1E84B15;
constexpr std::array<uint8_t, 7> kUiStackNotifyExpected{
    0x48, 0x8B, 0x8F, 0x90, 0xE5, 0x03, 0x00,  // mov rcx, [rdi+0x3E590]
};

std::vector<uint8_t> BuildUiStackNotifyFix(uintptr_t address) {
  const uintptr_t base = address - kUiStackNotifyRva;
  std::vector<uint8_t> cave{0x48, 0x85, 0xED,  // test rbp, rbp
                            0x75, 0x0E};       // jnz +14 (saltar el "jmp" de abajo)
  AppendAbsoluteJump(cave, base + kUiStackNotifySkipRva);  // rbp nulo: sin aviso.
  cave.insert(cave.end(), kUiStackNotifyExpected.begin(), kUiStackNotifyExpected.end());  // Lo que había.
  AppendAbsoluteJump(cave, base + kUiStackNotifyResumeRva);
  return InstallCave(address, kUiStackNotifyExpected.size(), cave);
}

// --- Arreglo 5: fin de una medición de la tarjeta gráfica sin medición -----
// En Sunset.exe+0x1E83443 el juego llama a ID3D11DeviceContext::End(consulta)
// (posición 0xE0 de la tabla de Direct3D 11), pero en el invitado la consulta
// no existe (puntero nulo) y Direct3D se cierra. Si es nula, no la cerramos.
constexpr uint32_t kGpuQueryEndRva = 0x1E83438;
constexpr uint32_t kGpuQueryEndResumeRva = 0x1E83449;
constexpr std::array<uint8_t, 17> kGpuQueryEndExpected{
    0x48, 0x8B, 0x4A, 0x20,              // mov rcx, [rdx+0x20]   (contexto de Direct3D)
    0x48, 0x8B, 0x52, 0x28,              // mov rdx, [rdx+0x28]   (la consulta)
    0x48, 0x8B, 0x01,                    // mov rax, [rcx]
    0xFF, 0x90, 0xE0, 0x00, 0x00, 0x00,  // call [rax+0xE0]       (End)
};

std::vector<uint8_t> BuildGpuQueryEndFix(uintptr_t address) {
  const uintptr_t base = address - kGpuQueryEndRva;
  std::vector<uint8_t> cave{
      0x48, 0x8B, 0x4A, 0x20,              // mov rcx, [rdx+0x20]
      0x48, 0x8B, 0x52, 0x28,              // mov rdx, [rdx+0x28]
      0x48, 0x85, 0xD2,                    // test rdx, rdx
      0x74, 0x0E,                          // jz fin (sin consulta)
      0x48, 0x85, 0xC9,                    // test rcx, rcx
      0x74, 0x09,                          // jz fin (sin contexto)
      0x48, 0x8B, 0x01,                    // mov rax, [rcx]
      0xFF, 0x90, 0xE0, 0x00, 0x00, 0x00,  // call [rax+0xE0]
  };
  AppendAbsoluteJump(cave, base + kGpuQueryEndResumeRva);  // fin
  return InstallCave(address, kGpuQueryEndExpected.size(), cave);
}

// --- Arreglo 6: la causa de fondo de los arreglos 3 y 4 ---------------------
// Al unirse, el juego cierra la pantalla "Conectando…" del menú en línea, pero
// nosotros nos unimos sin pasar por ese menú: la pila de pantallas está vacía.
// La función que quita la pantalla de arriba (Sunset.exe+0x1E84960) no lo
// comprueba: lee fuera de la pila, deja el contador en -1 y, más tarde, el
// juego escribe en memoria que no es suya. Si la pila está vacía, no hacemos nada.
constexpr uint32_t kUiStackPopRva = 0x1E84960;
constexpr uint32_t kUiStackPopResumeRva = 0x1E84965;
constexpr uint32_t kUiStackCountOffset = 0x398;  // Número de pantallas en la pila.
constexpr std::array<uint8_t, 5> kUiStackPopExpected{0x48, 0x89, 0x5C, 0x24, 0x08};  // mov [rsp+8], rbx

std::vector<uint8_t> BuildUiStackPopFix(uintptr_t address) {
  const uintptr_t base = address - kUiStackPopRva;
  std::vector<uint8_t> cave{0x48, 0x83, 0xB9};  // cmp qword [rcx+kUiStackCountOffset], 0
  for (int i = 0; i < 4; ++i) {
    cave.push_back(static_cast<uint8_t>(kUiStackCountOffset >> (8 * i)));
  }
  cave.insert(cave.end(), {0x00,         //   (el 0 de la comparación)
                           0x75, 0x01,   // jne +1 (hay pantallas: seguir normal)
                           0xC3});       // ret    (pila vacía: no hacer nada)
  cave.insert(cave.end(), kUiStackPopExpected.begin(), kUiStackPopExpected.end());  // Lo que había.
  AppendAbsoluteJump(cave, base + kUiStackPopResumeRva);
  return InstallCave(address, kUiStackPopExpected.size(), cave);
}

// --- Arreglo 7: la pila de pantallas crecía sin parar en el invitado -------
// Con cada evento de la interfaz (por ejemplo, mover el ratón) el juego busca
// la pantalla que debe recibirlo (Sunset.exe+0x21119F8). En el invitado no
// hay ninguna (puntero nulo), pero el juego igualmente añade a la pila una
// pantalla "vacía". Tras ~20 000 eventos la pila ya no cabe en memoria y el
// juego escribe fuera de ella (Sunset.exe+0x1E7FCF9). Arreglo: si no hay
// pantalla, ignoramos ese evento (saltamos hasta +0x2111B31, como el arreglo 2).
constexpr uint32_t kUiEventTargetRva = 0x2111A12;
constexpr uint32_t kUiEventTargetResumeRva = 0x2111A1A;
constexpr std::array<uint8_t, 8> kUiEventTargetExpected{
    0x4C, 0x8B, 0xF0,              // mov r14, rax   (la pantalla encontrada)
    0x48, 0x89, 0x4C, 0x24, 0x20,  // mov [rsp+0x20], rcx
};

std::vector<uint8_t> BuildUiEventTargetFix(uintptr_t address) {
  const uintptr_t base = address - kUiEventTargetRva;
  std::vector<uint8_t> cave{0x4C, 0x8B, 0xF0,  // mov r14, rax
                            0x48, 0x85, 0xC0,  // test rax, rax
                            0x75, 0x0E};       // jnz +14 (hay pantalla: seguir normal)
  AppendAbsoluteJump(cave, base + kNullObjectSkipRva);  // Sin pantalla: ignorar el evento.
  cave.insert(cave.end(), {0x48, 0x89, 0x4C, 0x24, 0x20});  // mov [rsp+0x20], rcx
  AppendAbsoluteJump(cave, base + kUiEventTargetResumeRva);
  return InstallCave(address, kUiEventTargetExpected.size(), cave);
}

// 8) Un evento del menú llega sin objeto de origen (rbx+0x20 es nulo) y el
// juego le pide su tipo sin comprobarlo (Sunset.exe+0x1E8852B). Arreglo: si
// es nulo, tratamos el evento por el camino normal "no especial" (+0x1E88621),
// el mismo que el juego usa para eventos que no le interesan.
constexpr uint32_t kUiEventSourceRva = 0x1E88527;
constexpr uint32_t kUiEventSourceResumeRva = 0x1E8852E;
constexpr uint32_t kUiEventSourceSkipRva = 0x1E88621;
constexpr std::array<uint8_t, 7> kUiEventSourceExpected{
    0x48, 0x8B, 0x4B, 0x20,  // mov rcx, [rbx+0x20]
    0x48, 0x8B, 0x01,        // mov rax, [rcx]
};

std::vector<uint8_t> BuildUiEventSourceFix(uintptr_t address) {
  const uintptr_t base = address - kUiEventSourceRva;
  std::vector<uint8_t> cave{0x48, 0x8B, 0x4B, 0x20,  // mov rcx, [rbx+0x20]
                            0x48, 0x85, 0xC9,        // test rcx, rcx
                            0x75, 0x0E};             // jnz +14 (hay objeto: seguir normal)
  AppendAbsoluteJump(cave, base + kUiEventSourceSkipRva);
  cave.insert(cave.end(), {0x48, 0x8B, 0x01});  // mov rax, [rcx]
  AppendAbsoluteJump(cave, base + kUiEventSourceResumeRva);
  return InstallCave(address, kUiEventSourceExpected.size(), cave);
}

// 9) Función pequeña que reenvía un evento del menú a un objeto (r9) sin
// comprobar que exista (Sunset.exe+0x1E8FDB7). Es una función "hoja" sin
// marco de pila, así que si r9 es nulo basta con volver con eax = 0.
constexpr uint32_t kUiForwardRva = 0x1E8FDB0;
constexpr uint32_t kUiForwardResumeRva = 0x1E8FDB7;
constexpr std::array<uint8_t, 7> kUiForwardExpected{
    0x48, 0x8B, 0x91, 0x68, 0x11, 0x00, 0x00,  // mov rdx, [rcx+0x1168]
};

std::vector<uint8_t> BuildUiForwardFix(uintptr_t address) {
  const uintptr_t base = address - kUiForwardRva;
  std::vector<uint8_t> cave{0x4D, 0x85, 0xC9,  // test r9, r9
                            0x75, 0x03,        // jnz +3 (hay objeto: seguir normal)
                            0x31, 0xC0,        // xor eax, eax
                            0xC3};             // ret
  cave.insert(cave.end(), kUiForwardExpected.begin(), kUiForwardExpected.end());
  AppendAbsoluteJump(cave, base + kUiForwardResumeRva);
  return InstallCave(address, kUiForwardExpected.size(), cave);
}

// 10) Al crear el control de animaciones de un personaje, el juego lee su
// modelo. Si no hay modelo usa el nombre "AnimControllerComponent:no_model",
// pero si el modelo existe y todavía no terminó de cargar (+0x80 nulo) se
// cerraba (Sunset.exe+0x1806841). Pasa en el invitado al cambiar de zona por
// Steam, porque los datos llegan un poco más tarde. Arreglo: tratarlo como
// "sin modelo" (+0x180684D). Ese nombre solo sirve para identificar el control.
constexpr uint32_t kAnimModelRva = 0x180683A;
constexpr uint32_t kAnimModelResumeRva = 0x1806848;
constexpr uint32_t kAnimModelNoModelRva = 0x180684D;
constexpr std::array<uint8_t, 14> kAnimModelExpected{
    0x48, 0x8B, 0x80, 0x80, 0x00, 0x00, 0x00,  // mov rax, [rax+0x80]
    0x4C, 0x8B, 0x48, 0x08,                    // mov r9, [rax+8]
    0x8B, 0x50, 0x04,                          // mov edx, [rax+4]
};

std::vector<uint8_t> BuildAnimModelFix(uintptr_t address) {
  const uintptr_t base = address - kAnimModelRva;
  std::vector<uint8_t> cave{0x48, 0x8B, 0x80, 0x80, 0x00, 0x00, 0x00,  // mov rax, [rax+0x80]
                            0x48, 0x85, 0xC0,                          // test rax, rax
                            0x74, 0x15,                                // jz +21 (al "sin modelo" de abajo)
                            0x4C, 0x8B, 0x48, 0x08,                    // mov r9, [rax+8]
                            0x8B, 0x50, 0x04};                         // mov edx, [rax+4]
  AppendAbsoluteJump(cave, base + kAnimModelResumeRva);
  cave.insert(cave.end(), {0x31, 0xD2});  // xor edx, edx
  AppendAbsoluteJump(cave, base + kAnimModelNoModelRva);
  return InstallCave(address, kAnimModelExpected.size(), cave);
}

// 11) Cuando no hay sitio para un objeto nuevo, el juego pide borrar "nada"
// (rcx nulo) y se cerraba (Sunset.exe+0x181CCE0). Si es nulo no hay nada que
// borrar: respondemos "hecho". La causa más común la repara mod/actor_pool.
constexpr uint32_t kRemoveActorRva = 0x17F0700;
constexpr uint32_t kRemoveActorResumeRva = 0x17F0707;
constexpr std::array<uint8_t, 7> kRemoveActorExpected{
    0x48, 0x83, 0xEC, 0x28,  // sub rsp, 0x28
    0x48, 0x8B, 0xD1,        // mov rdx, rcx
};

std::vector<uint8_t> BuildRemoveActorFix(uintptr_t address) {
  const uintptr_t base = address - kRemoveActorRva;
  std::vector<uint8_t> cave{0x48, 0x85, 0xC9,  // test rcx, rcx
                            0x75, 0x03,        // jnz: existe, seguir normal
                            0xB0, 0x01,        // mov al, 1
                            0xC3};             // ret
  cave.insert(cave.end(), kRemoveActorExpected.begin(), kRemoveActorExpected.end());
  AppendAbsoluteJump(cave, base + kRemoveActorResumeRva);
  return InstallCave(address, kRemoveActorExpected.size(), cave);
}

// Fix 12: al empezar una escena (por ejemplo la Defensa Nocturna) el invitado
// a veces anima una pista que no tiene datos (rdx nulo) y el juego se cerraba
// al leer [rdx+0x20]. La función no devuelve nada, así que si llega nula
// simplemente no hacemos nada.
constexpr uint32_t kSceneTrackRva = 0x199F5B0;
constexpr uint32_t kSceneTrackResumeRva = 0x199F5B7;
constexpr std::array<uint8_t, 7> kSceneTrackExpected{
    0x48, 0x8B, 0xC4,        // mov rax, rsp
    0x44, 0x88, 0x40, 0x18,  // mov [rax+0x18], r8b
};

std::vector<uint8_t> BuildSceneTrackFix(uintptr_t address) {
  const uintptr_t base = address - kSceneTrackRva;
  std::vector<uint8_t> cave{0x48, 0x85, 0xD2,  // test rdx, rdx
                            0x75, 0x01,        // jnz: hay datos, seguir normal
                            0xC3};             // ret: sin datos, no hacer nada
  cave.insert(cave.end(), kSceneTrackExpected.begin(), kSceneTrackExpected.end());
  AppendAbsoluteJump(cave, base + kSceneTrackResumeRva);
  return InstallCave(address, kSceneTrackExpected.size(), cave);
}

// Fix 13: al cerrar los resultados de un desafío el invitado pregunta por un
// objeto que ya no existe (rcx nulo) y se cerraba al leer [rcx+0x140]. Si es
// nulo respondemos "sí" (al = 1): así quien llama se salta el bloque que lo usa.
constexpr uint32_t kNullFlagsRva = 0x33EE00;
constexpr uint32_t kNullFlagsResumeRva = 0x33EE08;
constexpr std::array<uint8_t, 8> kNullFlagsExpected{
    0x66, 0x83, 0xB9, 0x40, 0x01, 0x00, 0x00, 0x00,  // cmp word [rcx+0x140], 0
};

std::vector<uint8_t> BuildNullFlagsFix(uintptr_t address) {
  const uintptr_t base = address - kNullFlagsRva;
  std::vector<uint8_t> cave{0x48, 0x85, 0xC9,  // test rcx, rcx
                            0x75, 0x03,        // jnz: existe, seguir normal
                            0xB0, 0x01,        // mov al, 1
                            0xC3};             // ret
  cave.insert(cave.end(), kNullFlagsExpected.begin(), kNullFlagsExpected.end());
  AppendAbsoluteJump(cave, base + kNullFlagsResumeRva);  // jmp no cambia los flags del cmp.
  return InstallCave(address, kNullFlagsExpected.size(), cave);
}

// Fix 14: "Cargar partida" lee la descripción de cada partida guardada. Si a una
// le falta esa parte, el lector queda sin datos (puntero nulo) y el juego se
// cerraba al leer de él. Ahora devuelve 0: el juego ve que no es una
// descripción válida y se salta esa partida.
constexpr uint32_t kSaveHeaderReadRva = 0x1E41B60;
constexpr uint32_t kSaveHeaderReadResumeRva = 0x1E41B69;
constexpr std::array<uint8_t, 9> kSaveHeaderReadExpected{
    0x48, 0x83, 0xEC, 0x28,  // sub rsp, 0x28
    0x48, 0x8B, 0x01,        // mov rax, [rcx]
    0x8B, 0x10,              // mov edx, [rax]
};

std::vector<uint8_t> BuildSaveHeaderReadFix(uintptr_t address) {
  const uintptr_t base = address - kSaveHeaderReadRva;
  std::vector<uint8_t> cave{0x48, 0x8B, 0x01,  // mov rax, [rcx]
                            0x48, 0x85, 0xC0,  // test rax, rax
                            0x75, 0x01,        // jnz: hay datos, seguir normal
                            0xC3};             // ret: sin datos, devolver 0 (rax ya es 0)
  cave.insert(cave.end(), kSaveHeaderReadExpected.begin(), kSaveHeaderReadExpected.end());
  AppendAbsoluteJump(cave, base + kSaveHeaderReadResumeRva);
  return InstallCave(address, kSaveHeaderReadExpected.size(), cave);
}

// Fix 15: al listar las partidas (también justo después de guardar) el juego busca
// una sección dentro de cada archivo sin mirar antes si es una partida. Con el
// archivo que deja Steam en la carpeta leía fuera de él y se cerraba. Si no
// empieza con la marca de una partida, respondemos "no la tiene" (al = 0).
constexpr uint32_t kFindSectionRva = 0x1E41C80;
constexpr uint32_t kFindSectionResumeRva = 0x1E41C8A;
constexpr std::array<uint8_t, 10> kFindSectionExpected{
    0x48, 0x89, 0x5C, 0x24, 0x08,  // mov [rsp+8], rbx
    0x57,                          // push rdi
    0x48, 0x83, 0xEC, 0x20,        // sub rsp, 0x20
};

std::vector<uint8_t> BuildFindSectionFix(uintptr_t address) {
  const uintptr_t base = address - kFindSectionRva;
  std::vector<uint8_t> cave{0x81, 0x3A, 0x31, 0x54, 0x41, 0x44,  // cmp dword [rdx], "1TAD"
                            0x74, 0x0B,                          // je: es una partida, seguir normal
                            0x81, 0x3A, 0x44, 0x41, 0x54, 0x31,  // cmp dword [rdx], "DAT1" (bytes al revés)
                            0x74, 0x03,                          // je: también vale
                            0x31, 0xC0,                          // xor eax, eax
                            0xC3};                               // ret
  cave.insert(cave.end(), kFindSectionExpected.begin(), kFindSectionExpected.end());
  AppendAbsoluteJump(cave, base + kFindSectionResumeRva);
  return InstallCave(address, kFindSectionExpected.size(), cave);
}

// Fix 16: en Chaos Squad el juego saca al jugador tras 5 minutos sin tocar el mando
// (avisa y espera 10 segundos más). En los servidores originales eso liberaba un
// lugar, pero aquí el anfitrión ES el servidor: al salir él se cae la partida de todos.
// Además no siempre reconoce que alguien está jugando. Nos saltamos el control
// entero, igual que con la opción "-disable_afk_disconnect" del propio juego.
constexpr uint32_t kIdleKickRva = 0x55A4CE;
constexpr std::array<uint8_t, 6> kIdleKickExpected{0x0F, 0x84, 0xC6, 0x01, 0x00, 0x00};  // je fin (si está apagado)

std::vector<uint8_t> BuildIdleKickFix(uintptr_t) {
  return {0x90, 0xE9, 0xC6, 0x01, 0x00, 0x00};  // nop; jmp fin
}

// Fix 17: el juego crea unas barreras que tapan la vista de los enemigos ("LosBlocker").
// Si ya no hay lugar para otra, usaba la que no se creó (rcx nulo) y el anfitrión se
// cerraba (Sunset.exe+0x12B9847). La función no devuelve nada: sin barrera, no hacemos nada.
constexpr uint32_t kLosBlockerRva = 0x12B9840;
constexpr uint32_t kLosBlockerResumeRva = 0x12B9847;
constexpr std::array<uint8_t, 7> kLosBlockerExpected{
    0x48, 0x83, 0xEC, 0x18,  // sub rsp, 0x18
    0x41, 0x8B, 0x00,        // mov eax, [r8]
};

std::vector<uint8_t> BuildLosBlockerFix(uintptr_t address) {
  const uintptr_t base = address - kLosBlockerRva;
  std::vector<uint8_t> cave{0x48, 0x85, 0xC9,  // test rcx, rcx
                            0x75, 0x01,        // jnz: existe, seguir normal
                            0xC3};             // ret
  cave.insert(cave.end(), kLosBlockerExpected.begin(), kLosBlockerExpected.end());
  AppendAbsoluteJump(cave, base + kLosBlockerResumeRva);
  return InstallCave(address, kLosBlockerExpected.size(), cave);
}

// Fix 18: el juego solo tiene sitio para cierta cantidad de objetos con modelo. Si se llena,
// los siguientes nacen sin él. Los trampolines leían el modelo sin comprobarlo y el juego se
// cerraba (Sunset.exe+0x5B3480). La función no devuelve nada: sin modelo, no hacemos nada.
constexpr uint32_t kTrampolineStartRva = 0x5B3470;
constexpr uint32_t kTrampolineStartResumeRva = 0x5B3478;
constexpr std::array<uint8_t, 8> kTrampolineStartExpected{
    0x48, 0x83, 0xEC, 0x28,  // sub rsp, 0x28
    0x48, 0x8B, 0x41, 0x08,  // mov rax, [rcx+8]  (el actor)
};

std::vector<uint8_t> BuildTrampolineStartFix(uintptr_t address) {
  const uintptr_t base = address - kTrampolineStartRva;
  std::vector<uint8_t> cave{0x48, 0x8B, 0x41, 0x08,  // mov rax, [rcx+8]
                            0x48, 0x83, 0x38, 0x00,  // cmp qword [rax], 0  (su modelo)
                            0x75, 0x01,              // jne: existe, seguir normal
                            0xC3};                   // ret
  cave.insert(cave.end(), kTrampolineStartExpected.begin(), kTrampolineStartExpected.end());
  AppendAbsoluteJump(cave, base + kTrampolineStartResumeRva);
  return InstallCave(address, kTrampolineStartExpected.size(), cave);
}

// Fixes 19 a 21: algunos objetos cambian de color o de material al aparecer. Si al invitado le
// llega uno cuyo modelo no se pudo crear, el juego lo leía sin comprobarlo y se cerraba
// (Sunset.exe+0x1916AE0). Las tres funciones reciben el componente en rcx, con su actor en +8,
// y nadie usa su respuesta: sin un modelo listo no hay nada que pintar.
constexpr uint32_t kRandomMaterialRva = 0x1253610;
constexpr uint32_t kReplaceMaterialRva = 0x124E450;
constexpr uint32_t kApplyMaterialsRva = 0x124F6B0;
constexpr std::array<uint8_t, 5> kRandomMaterialExpected{0x48, 0x89, 0x5C, 0x24, 0x20};   // mov [rsp+0x20], rbx
constexpr std::array<uint8_t, 5> kReplaceMaterialExpected{0x48, 0x89, 0x5C, 0x24, 0x18};  // mov [rsp+0x18], rbx
constexpr std::array<uint8_t, 5> kApplyMaterialsExpected{0x44, 0x89, 0x4C, 0x24, 0x20};   // mov [rsp+0x20], r9d

template <const auto& kExpected>
std::vector<uint8_t> BuildNeedsModelFix(uintptr_t address) {
  std::vector<uint8_t> cave{0x48, 0x8B, 0x41, 0x08,                          // mov rax, [rcx+8]  (el actor)
                            0x48, 0x8B, 0x00,                                // mov rax, [rax]  (su modelo)
                            0x48, 0x85, 0xC0,                                // test rax, rax
                            0x74, 0x11,                                      // jz: no hay, salir
                            0x66, 0x83, 0x78, 0x70, 0x00,                    // cmp word [rax+0x70], 0
                            0x75, 0x0A,                                      // jne: es de otra clase, salir
                            0x48, 0x83, 0xB8, 0x80, 0x00, 0x00, 0x00, 0x00,  // cmp qword [rax+0x80], 0
                            0x75, 0x03,                                      // jne: ya cargó, seguir normal
                            0x31, 0xC0,                                      // xor eax, eax
                            0xC3};                                           // ret
  cave.insert(cave.end(), kExpected.begin(), kExpected.end());
  AppendAbsoluteJump(cave, address + kExpected.size());
  return InstallCave(address, kExpected.size(), cave);
}

const std::array kFixes{
    Fix{"enviar solo los trozos de misión que caben en el mensaje (+0x124CB4B)", kChunkIndexRva,
        kChunkIndexExpected, &BuildChunkIndexFix},
    Fix{"comprobar un objeto nulo que cerraba al invitado (+0x2111ABC)", kNullObjectRva, kNullObjectExpected,
        &BuildNullObjectFix},
    Fix{"comprobar la pantalla de arriba del menú, que cerraba al invitado (+0x1E84AB9)", kUiStackTopRva,
        kUiStackTopExpected, &BuildUiStackTopFix},
    Fix{"no avisar al menú si no hay pantalla arriba (+0x1E84B0F)", kUiStackNotifyRva, kUiStackNotifyExpected,
        &BuildUiStackNotifyFix},
    Fix{"no cerrar una medición de Direct3D que no existe (+0x1E83443)", kGpuQueryEndRva, kGpuQueryEndExpected,
        &BuildGpuQueryEndFix},
    Fix{"no quitar pantallas del menú si no hay ninguna (+0x1E84960)", kUiStackPopRva, kUiStackPopExpected,
        &BuildUiStackPopFix},
    Fix{"ignorar eventos del menú sin pantalla que los reciba (+0x2111A12)", kUiEventTargetRva,
        kUiEventTargetExpected, &BuildUiEventTargetFix},
    Fix{"ignorar eventos del menú sin objeto de origen (+0x1E8852B)", kUiEventSourceRva, kUiEventSourceExpected,
        &BuildUiEventSourceFix},
    Fix{"no reenviar eventos del menú a un objeto que no existe (+0x1E8FDB7)", kUiForwardRva, kUiForwardExpected,
        &BuildUiForwardFix},
    Fix{"no cerrar si el modelo de un personaje aún no cargó (+0x1806841)", kAnimModelRva, kAnimModelExpected,
        &BuildAnimModelFix},
    Fix{"no borrar un objeto que no se pudo crear (+0x181CCE0)", kRemoveActorRva, kRemoveActorExpected,
        &BuildRemoveActorFix},
    Fix{"no animar una pista de escena sin datos, que cerraba al invitado (+0x199F600)", kSceneTrackRva,
        kSceneTrackExpected, &BuildSceneTrackFix},
    Fix{"no leer un objeto que ya no existe al cerrar los resultados (+0x33EE00)", kNullFlagsRva,
        kNullFlagsExpected, &BuildNullFlagsFix},
    Fix{"no cerrar al listar una partida guardada incompleta (+0x1E41B67)", kSaveHeaderReadRva,
        kSaveHeaderReadExpected, &BuildSaveHeaderReadFix},
    Fix{"no cerrar si en la carpeta de partidas hay un archivo que no lo es (+0x1E41C80)", kFindSectionRva,
        kFindSectionExpected, &BuildFindSectionFix},
    Fix{"no sacar a nadie de Chaos Squad por inactividad (+0x55A4CE)", kIdleKickRva, kIdleKickExpected,
        &BuildIdleKickFix},
    Fix{"no usar una barrera de visión que no se pudo crear (+0x12B9847)", kLosBlockerRva, kLosBlockerExpected,
        &BuildLosBlockerFix},
    Fix{"no usar un trampolín que se quedó sin modelo (+0x5B3480)", kTrampolineStartRva, kTrampolineStartExpected,
        &BuildTrampolineStartFix},
    Fix{"no elegir el color de un objeto sin modelo, que cerraba al invitado (+0x1253610)", kRandomMaterialRva,
        kRandomMaterialExpected, &BuildNeedsModelFix<kRandomMaterialExpected>},
    Fix{"no cambiar el material de un objeto sin modelo (+0x124E450)", kReplaceMaterialRva, kReplaceMaterialExpected,
        &BuildNeedsModelFix<kReplaceMaterialExpected>},
    Fix{"no aplicar materiales a un objeto sin modelo (+0x124F6B0)", kApplyMaterialsRva, kApplyMaterialsExpected,
        &BuildNeedsModelFix<kApplyMaterialsExpected>},
};

constexpr int kCryptoCheckTicks = 20;  // Unos 10 s.
constexpr int kGiveUpTicks = 240;  // Unos 2 minutos: si no aparece, es que el código no es el esperado.

const char* CryptoModeName(uint32_t mode) {
  switch (mode) {
    case 0: return "none";
    case 1: return "partial";
    case 2: return "simple";
    case 3: return "tcp_only";
    case 4: return "udp_only";
    case 5: return "full";
    default: return "?";
  }
}

}  // namespace

GameFixes::GameFixes(const memory::Module& exe) : exe_(exe), done_(kFixes.size(), false) {}

void GameFixes::Tick() {
  ++ticks_;

  // El cifrado se elige al arrancar con "-cryptography". Sin el servicio en
  // línea no hay clave, así que con "full" los mensajes salen vacíos.
  // Esperamos unos segundos: al principio la variable aún tiene el valor de
  // fábrica (full) porque el juego todavía no leyó commandline.txt.
  if (!cryptoChecked_ && ticks_ >= kCryptoCheckTicks) {
    if (const auto mode = memory::SafeRead<uint32_t>(exe_.base + game::net::kNetCryptoModeRva); mode && *mode <= 5) {
      cryptoChecked_ = true;
      if (*mode == 0) {
        log::Info("[arreglos] Cifrado de red: none (correcto para LAN)");
      } else {
        log::Warn("[arreglos] Cifrado de red: {}. Añade \"-cryptography none\" a commandline.txt "
                  "en TODAS las PCs o no podrán conectarse", CryptoModeName(*mode));
      }
    }
  }

  for (size_t i = 0; i < kFixes.size(); ++i) {
    if (done_[i]) {
      continue;
    }
    const Fix& fix = kFixes[i];
    const uintptr_t address = exe_.base + fix.rva;
    if (!hook::BytesMatch(address, fix.expected)) {
      if (ticks_ == kGiveUpTicks) {
        log::Warn("[arreglos] No encontré el código esperado para: {}", fix.name);
        done_[i] = true;
      }
      continue;
    }
    const std::vector<uint8_t> replacement = fix.build(address);
    if (replacement.size() != fix.expected.size()) {
      log::Error("[arreglos] No pude preparar: {}", fix.name);
      done_[i] = true;
      continue;
    }
    switch (hook::PatchBytes(address, fix.expected, replacement)) {
      case hook::PatchResult::Applied:
        log::Info("[arreglos] Aplicado: {}", fix.name);
        done_[i] = true;
        break;
      case hook::PatchResult::Failed:
        log::Error("[arreglos] No se pudo aplicar: {}", fix.name);
        done_[i] = true;
        break;
      case hook::PatchResult::NotReady:
        if (ticks_ == kGiveUpTicks) {
          log::Warn("[arreglos] No encontré el código esperado para: {}", fix.name);
          done_[i] = true;
        }
        break;
    }
  }
}

}  // namespace so
