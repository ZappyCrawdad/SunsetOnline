#include "mod/session_saves.hpp"

#include "core/log.hpp"
#include "game/save_file.hpp"
#include "game/save_folder.hpp"

#include <fstream>
#include <iterator>
#include <optional>
#include <string>

namespace so::session_saves {
namespace {

namespace fs = std::filesystem;
namespace save_file = game::save_file;
namespace save_folder = game::save_folder;

fs::path g_session;
fs::path g_archive;
fs::path g_own;  // Tu partida al empezar: de ahí sale tu historia. Vacía si no tenías.
bool g_active = false;

// Recuerda de qué partida salió la sesión, por si el juego se cierra antes de unirlas.
fs::path NoteFile() { return g_session / L"desde.txt"; }

void WriteNote() {
  const std::u8string own = g_own.u8string();
  std::ofstream(NoteFile(), std::ios::binary | std::ios::trunc)
      .write(reinterpret_cast<const char*>(own.data()), static_cast<std::streamsize>(own.size()));
}

fs::path ReadNote() {
  std::ifstream file(NoteFile(), std::ios::binary);
  const std::string text{std::istreambuf_iterator<char>(file), {}};
  return fs::path(std::u8string(text.begin(), text.end()));
}

std::string NameOf(const fs::path& path) { return path.filename().string(); }

void ArchiveSession() {
  for (const fs::path& save : save_folder::List(g_session)) {
    save_folder::MoveToArchive(save, g_archive);
  }
  std::error_code error;
  fs::remove(NoteFile(), error);
}

// ¿Hay una partida tuya más nueva que la de la sesión? Pasa si jugaste sin el mod después de un cierre.
bool OwnIsNewer(const fs::path& own, const fs::path& session) {
  const auto newest = save_folder::NewestWhole(own.parent_path());
  std::error_code error;
  return newest && fs::last_write_time(*newest, error) > fs::last_write_time(session, error);
}

// Escribe tu partida con lo que ganaste. false si algo falló: entonces todo se queda como está.
bool Merge() {
  const auto last = save_folder::NewestWhole(g_session);
  if (!last) {
    log::Info("[Sesión] No se guardó nada durante la sesión; tu partida sigue igual");
    return true;
  }
  if (g_own.empty()) {
    log::Warn("[Sesión] No tenías ninguna partida; la de la sesión queda en SunsetOnline_partidas");
    return true;
  }
  if (OwnIsNewer(g_own, *last)) {
    log::Warn("[Sesión] Tienes una partida más nueva que la de la sesión; dejo la tuya");
    return true;
  }
  const auto character = save_folder::Read(*last);
  const auto story = save_folder::Read(g_own);
  const auto merged = character && story ? save_file::WithStoryOf(*character, *story) : std::nullopt;
  if (!merged) {
    log::Error("[Sesión] No pude unir {} con {}; tu partida sigue como estaba", NameOf(*last), NameOf(g_own));
    return false;
  }
  // El mismo nombre que la última de la sesión: es la que el juego recuerda como más reciente.
  const fs::path target = g_own.parent_path() / last->filename();
  if (!save_folder::WriteNew(target, *merged)) {
    log::Error("[Sesión] No pude escribir {}; tu partida sigue como estaba", NameOf(target));
    return false;
  }
  log::Info("[Sesión] Tu partida es ahora {}: lo que ganaste, con tu historia de {}", NameOf(target), NameOf(g_own));
  save_folder::MoveToArchive(g_own, g_archive);
  return true;
}

// Junta y limpia. Si no se pudo unir, los archivos y la nota se quedan para intentarlo otra vez.
void Finish() {
  if (Merge()) {
    ArchiveSession();
  }
  g_own.clear();
}

}  // namespace

void Init(const fs::path& session, const fs::path& archive) {
  g_session = session;
  g_archive = archive;
}

void Recover() {
  std::error_code error;
  if (g_active || !fs::exists(NoteFile(), error)) {
    return;
  }
  log::Info("[Sesión] La última sesión no terminó bien; recupero lo que ganaste");
  g_own = ReadNote();
  Finish();
}

void Begin(const fs::path& ownFolder) {
  if (g_active) {
    return;
  }
  Recover();
  ArchiveSession();  // Si tampoco ahora se pudo unir, al menos no se mezcla con esta.
  g_own = save_folder::NewestWhole(ownFolder).value_or(fs::path{});
  std::error_code error;
  fs::create_directories(g_session, error);
  WriteNote();
  g_active = true;
  log::Info("[Sesión] Empieza: el juego guarda aparte y tu partida ({}) no se toca", g_own.empty() ? "ninguna" : NameOf(g_own));
}

void End() {
  if (g_active) {
    g_active = false;
    Finish();
  }
}

bool Active() { return g_active; }

fs::path WhereToWrite(const fs::path& save) { return g_active ? g_session / save.filename() : save; }

fs::path WhereToRead(const fs::path& save) {
  std::error_code error;
  const fs::path inSession = g_session / save.filename();
  return g_active && fs::exists(inSession, error) ? inSession : save;
}

void OnGameDeletes(const fs::path& save) {
  std::error_code error;
  const fs::path inSession = g_session / save.filename();
  if (fs::exists(inSession, error)) {
    // Si guarda dos veces en el mismo segundo, "la anterior" es la que acaba de escribir.
    if (save_folder::NewestWhole(g_session) != inSession) {
      fs::remove(inSession, error);
    }
    return;
  }
  // El juego borra "la anterior" al guardar por primera vez: esa es la partida que cargaste.
  if (save != g_own && save_folder::IsWhole(save)) {
    g_own = save;
    WriteNote();
  }
  log::Info("[Sesión] El juego quería borrar {}; es tu partida y no se toca", NameOf(save));
}

}  // namespace so::session_saves
