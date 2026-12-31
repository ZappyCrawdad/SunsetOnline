// Prueba del guardado por sesión con partidas de verdad, sin abrir el juego.
// Solo lee la carpeta que se le da: trabaja con copias, en una carpeta temporal.
//
//   g++ -std=c++20 -Isrc tests/saves_test.cpp src/game/save_file.cpp src/game/save_folder.cpp
//       src/mod/session_saves.cpp -o saves_test
//   ./saves_test <carpeta con partidas> <carpeta temporal nueva>

#include "core/log.hpp"
#include "game/save_file.hpp"
#include "game/save_folder.hpp"
#include "mod/session_saves.hpp"

#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <functional>
#include <set>
#include <string>

namespace fs = std::filesystem;
namespace save_file = so::game::save_file;
namespace save_folder = so::game::save_folder;
namespace session_saves = so::session_saves;

// En la prueba, los avisos del mod no van a ningún archivo.
void so::log::Write(Level, std::string_view) {}

namespace {

int g_failures = 0;

void Check(bool ok, const char* what) {
  std::printf("%s %s\n", ok ? "  bien " : "  MAL  ", what);
  g_failures += ok ? 0 : 1;
}

std::set<std::string> Names(const fs::path& folder) {
  std::set<std::string> names;
  for (const auto& save : save_folder::List(folder)) {
    names.insert(save.filename().string());
  }
  return names;
}

struct World {
  fs::path root, own, session, archive;
  explicit World(const fs::path& folder) : root(folder), own(folder / "Saves" / "1234"), session(folder / "sesion"), archive(folder / "partidas") {
    fs::create_directories(own);
  }
};

void Put(const fs::path& from, const fs::path& to, int secondsAgo) {
  fs::copy_file(from, to, fs::copy_options::overwrite_existing);
  fs::last_write_time(to, fs::file_time_type::clock::now() - std::chrono::seconds(secondsAgo));
}

// Cada caso en su propio proceso: así se simula cerrar el juego a la mitad.
void Run(const std::function<void()>& part) {
  std::fflush(stdout);
  if (const pid_t child = fork(); child == 0) {
    g_failures = 0;
    part();
    std::fflush(stdout);
    _exit(g_failures);
  } else {
    int status = 0;
    waitpid(child, &status, 0);
    g_failures += WIFEXITED(status) ? WEXITSTATUS(status) : 1;
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 3) {
    std::puts("Uso: saves_test <carpeta con partidas> <carpeta temporal nueva>");
    return 2;
  }
  auto saves = save_folder::List(argv[1]);
  std::ranges::sort(saves);
  std::erase_if(saves, [](const fs::path& save) { return !save_folder::IsWhole(save); });
  if (saves.size() < 2) {
    std::puts("Hacen falta al menos dos partidas completas");
    return 2;
  }
  const fs::path temp = argv[2];

  std::printf("Unir partidas (%zu de verdad)\n", saves.size());
  size_t same = 0, merged = 0, stable = 0;
  const std::string story = *save_folder::Read(saves.front());
  for (const auto& path : saves) {
    const std::string save = *save_folder::Read(path);
    same += save_file::WithStoryOf(save, save) == save;
    const auto result = save_file::WithStoryOf(save, story);
    merged += result && save_file::IsWhole(*result);
    // Volver a ponerle su propia historia la deja idéntica: no se perdió nada más.
    stable += result && save_file::WithStoryOf(*result, save) == save;
  }
  Check(same == saves.size(), "una partida con su propia historia queda idéntica");
  Check(merged == saves.size(), "todas se unen y quedan completas");
  Check(stable == saves.size(), "solo cambia la historia");
  Check(!save_file::WithStoryOf(story.substr(0, story.size() / 2), story), "una cortada no se une");

  const fs::path& first = saves.front();
  const fs::path& last = saves.back();
  const std::string firstName = "Sunset_2026-01-01_01-00-00.save";
  const std::string middleName = "Sunset_2026-01-01_02-00-00.save";
  const std::string lastName = "Sunset_2026-01-01_03-00-00.save";
  const std::string expected = *save_file::WithStoryOf(*save_folder::Read(last), story);

  std::puts("Sesión normal");
  Run([&] {
    const World w(temp / "normal");
    Put(first, w.own / firstName, 100);
    session_saves::Init(w.session, w.archive);
    session_saves::Begin(w.own);
    Put(last, session_saves::WhereToWrite(w.own / middleName), 50);
    session_saves::OnGameDeletes(w.own / firstName);
    Check(Names(w.own) == std::set{firstName}, "durante la sesión la carpeta propia no cambia");
    Check(session_saves::WhereToRead(w.own / middleName).parent_path() == w.session, "lee lo que guardó en la sesión");
    Put(last, session_saves::WhereToWrite(w.own / lastName), 5);
    session_saves::OnGameDeletes(w.own / middleName);
    session_saves::OnGameDeletes(w.own / lastName);
    Check(Names(w.session) == std::set{lastName}, "borra la anterior, pero nunca la última");
    session_saves::End();
    Check(Names(w.own) == std::set{lastName}, "al terminar queda una sola, con el nombre de la última");
    Check(save_folder::Read(w.own / lastName) == expected, "con el personaje nuevo y la historia de antes");
    Check(Names(w.session).empty() && Names(w.archive) == std::set({firstName, lastName}), "lo demás queda archivado");
    Check(!fs::exists(w.session / "desde.txt"), "la nota se borra");
  });

  std::puts("El juego se cierra a la mitad");
  {
    const World w(temp / "cierre");
    Run([&] {
      Put(first, w.own / firstName, 100);
      session_saves::Init(w.session, w.archive);
      session_saves::Begin(w.own);
      Put(last, session_saves::WhereToWrite(w.own / lastName), 5);
    });
    Run([&] {
      session_saves::Init(w.session, w.archive);
      session_saves::Recover();
      Check(Names(w.own) == std::set{lastName} && save_folder::Read(w.own / lastName) == expected, "se recupera al abrirlo");
      session_saves::Recover();
      Check(Names(w.own) == std::set{lastName}, "y solo una vez");
    });
  }

  std::puts("Casos raros");
  Run([&] {
    const World w(temp / "mas_nueva");
    Put(first, w.own / firstName, 100);
    session_saves::Init(w.session, w.archive);
    session_saves::Begin(w.own);
    Put(last, session_saves::WhereToWrite(w.own / middleName), 50);
    Put(first, w.own / lastName, 5);
    session_saves::End();
    Check(Names(w.own) == std::set({firstName, lastName}), "si hay una propia más nueva, no se pisa");
  });
  Run([&] {
    const World w(temp / "sin_guardar");
    Put(first, w.own / firstName, 100);
    session_saves::Init(w.session, w.archive);
    session_saves::Begin(w.own);
    session_saves::End();
    Check(Names(w.own) == std::set{firstName} && Names(w.archive).empty(), "una sesión sin guardar no cambia nada");
  });
  Run([&] {
    const World w(temp / "cortada");
    Put(first, w.own / firstName, 100);
    session_saves::Init(w.session, w.archive);
    session_saves::Begin(w.own);
    Put(last, session_saves::WhereToWrite(w.own / middleName), 50);
    Put(last, session_saves::WhereToWrite(w.own / lastName), 5);
    fs::resize_file(w.session / lastName, 1000);
    session_saves::OnGameDeletes(w.own / middleName);
    session_saves::End();
    Check(save_folder::Read(w.own / middleName) == expected, "si la última salió cortada, usa la anterior");
  });
  Run([&] {
    const World w(temp / "cargada");
    Put(first, w.own / firstName, 200);
    Put(last, w.own / middleName, 100);
    session_saves::Init(w.session, w.archive);
    session_saves::Begin(w.own);
    Put(last, session_saves::WhereToWrite(w.own / lastName), 5);
    session_saves::OnGameDeletes(w.own / firstName);
    session_saves::End();
    Check(save_folder::Read(w.own / lastName) == expected && Names(w.own) == std::set({middleName, lastName}),
          "la historia sale de la partida que cargaste, no de la más nueva");
  });

  std::puts("Respaldos");
  Run([&] {
    const World w(temp / "respaldos");
    const fs::path backups = w.root / "respaldos";
    Put(first, w.own / firstName, 100);
    Check(save_folder::BackUp(w.own, backups, "2026-01-01_00-00-00").has_value(), "el primero se hace");
    Check(!save_folder::BackUp(w.own, backups, "2026-01-02_00-00-00"), "sin cambios no se repite");
    for (int day = 3; day < 16; ++day) {
      char name[64], date[64];
      std::snprintf(name, sizeof(name), "Sunset_2026-01-%02d_01-00-00.save", day);
      std::snprintf(date, sizeof(date), "2026-01-%02d_00-00-00", day);
      Put(last, w.own / name, 50);
      save_folder::BackUp(w.own, backups, date);
    }
    const auto count = std::distance(fs::directory_iterator(backups), fs::directory_iterator{});
    Check(count == 10 && fs::exists(backups / "2026-01-15_00-00-00") && !fs::exists(backups / "2026-01-03_00-00-00"), "quedan los últimos 10");
  });

  std::printf(g_failures == 0 ? "Todo bien\n" : "%d fallos\n", g_failures);
  return g_failures == 0 ? 0 : 1;
}
