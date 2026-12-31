#pragma once

// Las partidas que el juego guarda mientras estás en la partida de otro o en Pelotón Caos.
//
// El juego guarda el mundo en el que estás, y ese mundo no es el de tu historia. Por eso
// durante la sesión sus archivos van a una carpeta aparte y los tuyos no se tocan. Al salir
// se unen: tu personaje como quedó (dinero, armas, ropa, nivel) con tu historia de antes.
// Si el juego se cierra a la mitad, la unión se hace la próxima vez que se abre.
//
// Funciona como el guardado de Sunset Overdrive Reborn (KowabungaOfficial, licencia MIT).
// Solo trabaja con archivos y no usa candados: de eso se encarga save_keeper.

#include <filesystem>

namespace so::session_saves {

// session: la carpeta aparte. archive: donde quedan las partidas que ya no se usan.
void Init(const std::filesystem::path& session, const std::filesystem::path& archive);

// Une lo que quedó de una sesión que no terminó. Antes de que el juego lea las partidas.
void Recover();

void Begin(const std::filesystem::path& ownFolder);
void End();
bool Active();

// Dónde está de verdad cada archivo durante la sesión.
std::filesystem::path WhereToWrite(const std::filesystem::path& save);
std::filesystem::path WhereToRead(const std::filesystem::path& save);

// El juego quiere borrar una partida: solo se borra la de la sesión, nunca la tuya.
void OnGameDeletes(const std::filesystem::path& save);

}  // namespace so::session_saves
