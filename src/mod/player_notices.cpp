#include "mod/player_notices.hpp"

#include "core/log.hpp"
#include "game/game_info.hpp"
#include "game/players.hpp"
#include "game/session.hpp"
#include "mod/frame_events.hpp"
#include "mod/hud_notice.hpp"

#include <chrono>
#include <cstddef>
#include <map>
#include <set>
#include <string>

namespace so::player_notices {
namespace {

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

constexpr auto kCheckInterval = 500ms;
constexpr auto kGoneAfter = 2s;  // Por si falta un momento en la lista, por ejemplo al recargar la ciudad.

constexpr size_t kNameOffset = 0x48;
constexpr size_t kNameSize = 0x41;

uintptr_t g_base = 0;
// Solo en el hilo del juego.
std::map<std::string, Clock::time_point> g_known;  // Los demás jugadores, y cuándo los vimos por última vez.
bool g_guest = false;
Clock::time_point g_nextCheck{};

std::string NameOf(uint32_t handle) {
  const void* player = reinterpret_cast<void* (*)(uint32_t*)>(g_base + game::players::kResolveHandleRva)(&handle);
  char name[kNameSize + 1]{};
  return player && memory::SafeCopy(reinterpret_cast<uintptr_t>(player) + kNameOffset, name, kNameSize) ? name : "";
}

struct Others {
  std::set<std::string> names;
  std::string host;
};

Others FindOthers() {
  Others others;
  const uint32_t myself = game::players::LocalHandle(g_base);
  game::players::ForEach(g_base, [&](uint32_t player, const float*) {
    const std::string name = player != myself ? NameOf(player) : "";
    if (name.empty()) {
      return;  // Soy yo, o todavía no llega su ficha.
    }
    others.names.insert(name);
    if (game::players::IndexOf(g_base, player) == 0) {
      others.host = name;
    }
  });
  return others;
}

// El cartel entiende etiquetas de HTML: un nombre con "<" saldría cortado.
std::string PlainText(const std::string& name) {
  std::string text;
  for (const char c : name) {
    switch (c) {
      case '<': text += "&lt;"; break;
      case '>': text += "&gt;"; break;
      case '&': text += "&amp;"; break;
      default: text += c;
    }
  }
  return text;
}

void Tell(const std::string& name, const char* spanishText, const char* englishText) {
  hud_notice::Show([title = PlainText(name), spanishText, englishText](bool spanish) {
    return hud_notice::Notice{title, spanish ? spanishText : englishText};
  });
}

void Remember(const std::set<std::string>& names, Clock::time_point now) {
  g_known.clear();
  for (const std::string& name : names) {
    g_known[name] = now;
  }
}

void Compare(const std::set<std::string>& names, Clock::time_point now) {
  for (const std::string& name : names) {
    if (!g_known.contains(name)) {
      Tell(name, "Se unió a la partida", "Joined the game");
    }
    g_known[name] = now;
  }
  std::erase_if(g_known, [&](const auto& known) {
    const bool gone = now - known.second > kGoneAfter;
    if (gone) {
      Tell(known.first, "Salió de la partida", "Left the game");
    }
    return gone;
  });
}

void OnFrame() {
  const auto now = Clock::now();
  if (now < g_nextCheck) {
    return;
  }
  g_nextCheck = now + kCheckInterval;
  const memory::Module exe{g_base};
  if (game::IsCurrentMode(exe, game::GameMode::Lobby)) {  // En el menú principal no hay partida.
    g_known.clear();
    g_guest = false;
    return;
  }
  if (!game::IsCurrentMode(exe, game::GameMode::Gameplay)) {
    return;
  }
  const Others others = FindOthers();
  const bool guest = game::session::IsGuest(g_base);
  if (guest == g_guest) {
    Compare(others.names, now);
  } else if (!guest) {
    g_guest = false;  // Volví a mi propia partida.
    Remember(others.names, now);
  } else if (!others.host.empty()) {
    g_guest = true;  // Acabo de entrar: los que ya estaban no "se unen".
    Remember(others.names, now);
    Tell(others.host, "Te uniste a su partida", "You joined their game");
  }
}

}  // namespace

void Init(uintptr_t exeBase) {
  g_base = exeBase;
  frame_events::Subscribe(&OnFrame);
}

}  // namespace so::player_notices
