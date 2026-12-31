// Punto de entrada del mod. Por ahora solo observa el juego, no cambia nada:
// escribe en SunsetOnline.log qué versión del juego encontró, cómo cambian
// las variables que descubrimos en Ghidra y qué hace el juego con la red.

#include "core/config.hpp"
#include "core/crash.hpp"
#include "core/log.hpp"
#include "core/memory.hpp"
#include "core/winsock_spy.hpp"
#include "game/game_info.hpp"
#include "core/instance.hpp"
#include "mod/actor_pool.hpp"
#include "mod/zone_keeper.hpp"
#include "mod/bigger_tables.hpp"
#include "mod/black_screen.hpp"
#include "mod/challenge_loading.hpp"
#include "mod/challenge_players.hpp"
#include "mod/cinematic_sync.hpp"
#include "mod/cinematic_watch.hpp"
#include "mod/direct_join.hpp"
#include "mod/fall_rescue.hpp"
#include "mod/fast_travel.hpp"
#include "mod/frame_events.hpp"
#include "mod/chaos_squad.hpp"
#include "mod/chaos_tab.hpp"
#include "mod/code_gate.hpp"
#include "mod/game_fixes.hpp"
#include "mod/guest_exit.hpp"
#include "mod/city_sync.hpp"
#include "mod/people_watch.hpp"
#include "mod/player_map.hpp"
#include "mod/wardrobe_watch.hpp"
#include "mod/guest_world.hpp"
#include "mod/hero_look.hpp"
#include "mod/leave_watch.hpp"
#include "mod/message_queues.hpp"
#include "mod/own_saves.hpp"
#include "mod/save_keeper.hpp"
#include "mod/session_saver.hpp"
#include "mod/hang_watcher.hpp"
#include "mod/lan_experiment.hpp"
#include "mod/lan_host.hpp"
#include "mod/lan_role.hpp"
#include "mod/steam_lobby.hpp"
#include "mod/menu_files.hpp"
#include "mod/mission_limits.hpp"
#include "mod/own_pace.hpp"
#include "mod/player_freedom.hpp"
#include "mod/player_notices.hpp"
#include "mod/guest_missions.hpp"
#include "mod/world_reload.hpp"
#include "mod/return_place.hpp"
#include "mod/scene_bystander.hpp"
#include "mod/hud_notice.hpp"
#include "mod/group_wait.hpp"
#include "mod/respawn.hpp"
#include "mod/scene_voices.hpp"
#include "mod/mission_watcher.hpp"
#include "mod/net_watcher.hpp"
#include "mod/ui_watcher.hpp"

#include <windows.h>

#include <atomic>
#include <thread>

#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace {

std::filesystem::path ModuleDirectory(HMODULE module) {
  wchar_t path[MAX_PATH];
  const DWORD len = GetModuleFileNameW(module, path, MAX_PATH);
  return std::filesystem::path(std::wstring(path, len)).parent_path();
}

uint32_t ReadGlobal(const so::memory::Module& exe, const so::game::KnownGlobal& global) {
  const uintptr_t address = exe.base + global.rva;
  if (global.size == 4) {
    return so::memory::SafeRead<uint32_t>(address).value_or(0xFFFFFFFF);
  }
  return so::memory::SafeRead<uint8_t>(address).value_or(0xFF);
}

// Escribe en el log cada vez que una variable conocida cambia de valor. Así
// vemos qué hace el juego con las opciones de arranque y en qué momento.
class GlobalsWatcher {
 public:
  explicit GlobalsWatcher(const so::memory::Module& exe) : exe_(exe), globals_(so::game::KnownGlobals()) {
    last_.resize(globals_.size());
    for (size_t i = 0; i < globals_.size(); ++i) {
      last_[i] = ReadGlobal(exe_, globals_[i]);
      so::log::Info("{} = {}", globals_[i].name, last_[i]);
    }
  }

  void Tick() {
    for (size_t i = 0; i < globals_.size(); ++i) {
      const uint32_t now = ReadGlobal(exe_, globals_[i]);
      if (now != last_[i]) {
        so::log::Info("{} cambió: {} -> {}", globals_[i].name, last_[i], now);
        last_[i] = now;
      }
    }
  }

 private:
  so::memory::Module exe_;
  std::span<const so::game::KnownGlobal> globals_;
  std::vector<uint32_t> last_;
};

// Vigila el objeto ModeControl: busca dentro de él punteros a objetos cuya
// clase empieza por "Mode" y avisa cuando cambian. Así sabremos en qué modo
// está el juego (y si alguna vez entra en ModeLobby o ModeDebugFrontend).
class ModeWatcher {
 public:
  explicit ModeWatcher(const so::memory::Module& exe)
      : exe_(exe), object_(exe.base + so::game::kModeControlRva), last_(so::game::kModeControlScanSize / 8) {
    if (const auto name = so::memory::ClassName(exe_, object_)) {
      so::log::Info("ModeControl encontrado: clase {}", *name);
    } else {
      so::log::Warn("En Sunset.exe+0x{:X} no hay un objeto con RTTI", so::game::kModeControlRva);
    }
    Tick();
  }

  void Tick() {
    for (size_t slot = 0; slot < last_.size(); ++slot) {
      const size_t offset = slot * 8;
      const std::string now = ModeAt(object_ + offset);
      if (now != last_[slot]) {
        so::log::Info("ModeControl+0x{:X}: {} -> {}", offset, Describe(last_[slot]), Describe(now));
        last_[slot] = now;
      }
    }
  }

 private:
  // Si en esa dirección hay un puntero a un modo, devuelve el nombre de su clase.
  std::string ModeAt(uintptr_t field) const {
    const auto target = so::memory::SafeRead<uintptr_t>(field);
    if (!target || *target == 0) {
      return {};
    }
    const auto name = so::memory::ClassName(exe_, *target);
    if (!name || name->rfind("Mode", 0) != 0) {
      return {};
    }
    return *name;
  }

  static std::string Describe(const std::string& mode) { return mode.empty() ? "(nada)" : mode; }

  so::memory::Module exe_;
  uintptr_t object_;
  std::vector<std::string> last_;
};

// Cuando el juego llega por primera vez al menú principal (ModeLobby), le pide
// que cambie a ModeDebugFrontend. No tocamos código del juego: solo escribimos
// el mismo número que escribiría su propia función de cambio de modo.
class DebugFrontendForcer {
 public:
  explicit DebugFrontendForcer(const so::memory::Module& exe)
      : exe_(exe), control_(exe.base + so::game::kModeControlRva) {}

  void Tick() {
    if (done_ || !so::game::IsCurrentMode(exe_, so::game::GameMode::Lobby)) {
      return;  // Ya lo hicimos, o todavía no estamos en el menú principal.
    }

    const auto request = static_cast<int32_t>(so::game::GameMode::DebugFrontend);
    if (so::memory::SafeWriteValue(control_ + so::game::kRequestedModeOffset, request)) {
      so::log::Info("Menú principal detectado: pidiendo cambio a ModeDebugFrontend");
    } else {
      so::log::Error("No pude escribir en ModeControl+0x{:X}", so::game::kRequestedModeOffset);
    }
    done_ = true;  // Solo una vez por partida, pase lo que pase.
  }

 private:
  so::memory::Module exe_;
  uintptr_t control_;
  bool done_ = false;
};

// El juego ya no tiene ningún modo activo aunque antes sí: se está cerrando.
// Steam y el juego van liberando su memoria, y seguir trabajando con ella
// acababa en un cierre con error.
class ShutdownDetector {
 public:
  explicit ShutdownDetector(const so::memory::Module& exe)
      : currentMode_(exe.base + so::game::kModeControlRva + so::game::kCurrentModeOffset) {}

  bool Closing() {
    const bool active = so::memory::SafeRead<uintptr_t>(currentMode_).value_or(0) != 0;
    wasActive_ = wasActive_ || active;
    return wasActive_ && !active;
  }

 private:
  uintptr_t currentMode_;
  bool wasActive_ = false;
};

DWORD WINAPI ModMain(LPVOID self) {
  const auto dir = ModuleDirectory(static_cast<HMODULE>(self));
  const int instance = so::instance::Number();
  const auto cfg = so::Config::Load(dir / L"SunsetOnline.ini", instance);
  // La primera copia del juego escribe SunsetOnline.log; la segunda, SunsetOnline_2.log...
  const std::wstring suffix = instance == 1 ? L"" : L"_" + std::to_wstring(instance);
  so::log::Init(dir / (L"SunsetOnline" + suffix + L".log"), cfg.logLevel);
  so::log::Info("SunsetOnline {} iniciado (copia {} del juego)", SUNSETONLINE_VERSION, instance);

  const auto exe = so::memory::MainModule();
  if (!exe) {
    so::log::Error("No encontré Sunset.exe en memoria");
    return 1;
  }
  so::crash::Install(*exe, dir / (L"SunsetOnline" + suffix + L"_crash.dmp"));
  so::log::Info("Sunset.exe cargado en 0x{:X} ({} MB)", exe->base, exe->size / (1024 * 1024));

  const uint32_t timestamp = so::game::ExeTimestamp(*exe);
  if (!so::game::IsSupportedVersion(*exe)) {
    // Con otra versión, las direcciones conocidas apuntarían a cualquier sitio.
    so::log::Error("Versión del juego no soportada (0x{:08X}, se esperaba 0x{:08X}). El mod no hará nada.",
                   timestamp, so::game::kSupportedTimestamp);
    return 1;
  }
  so::log::Info("Versión del juego soportada (0x{:08X})", timestamp);

  // Esto corre contra el arranque del motor: va antes que nada.
  if (cfg.biggerTables) {
    so::bigger_tables::Init(exe->base);
  }

  // Que el juego no llegue a usar la partida original.
  if (cfg.ownSaves) {
    so::own_saves::Init(*exe, dir);
  } else {
    so::log::Info("[Partidas] El juego usa tu partida normal (carpeta_propia = 0)");
  }

  // Recupera la sesión que no terminó bien, antes de que el juego lea las partidas.
  so::save_keeper::Init(*exe, dir, instance);

  // Prueba del buscador: si encuentra este texto, sabemos que funciona.
  if (const auto hit = so::memory::FindString(*exe, "-auto_network_game")) {
    so::log::Info("Buscador OK: \"-auto_network_game\" en Sunset.exe+0x{:X}", *hit - exe->base);
  } else {
    so::log::Warn("Buscador: no encontré \"-auto_network_game\"");
  }

  // El exe viene cifrado y se descifra al arrancar: a veces su tabla de
  // importaciones todavía no está lista cuando carga el mod. Si no enganchamos
  // nada, lo reintentamos en cada vuelta del bucle durante un rato.
  constexpr int kSpyRetries = 120;  // Unos 60 s con el intervalo por defecto.
  int spyRetriesLeft = 0;
  if (cfg.spySockets) {
    const int hooked = so::winsock_spy::Install(*exe, "Sunset.exe");
    so::log::Info("Espía de red: {} funciones enganchadas", hooked);
    if (hooked == 0) {
      so::log::Info("Espía de red: lo reintentaré cuando el juego termine de cargar");
      spyRetriesLeft = kSpyRetries;
    }
  }

  std::optional<GlobalsWatcher> globals;
  std::optional<ModeWatcher> modes;
  std::optional<so::MissionWatcher> missions;
  std::optional<so::NetWatcher> network;
  if (cfg.watchGlobals) {
    globals.emplace(*exe);
    modes.emplace(*exe);
    missions.emplace(*exe);
  }
  std::optional<so::UiWatcher> ui;
  if (cfg.watchNetwork) {
    network.emplace(*exe);
    ui.emplace(*exe);
  }
  std::optional<DebugFrontendForcer> forcer;
  if (cfg.forceDebugFrontend) {
    so::log::Info("Experimental activado: force_debug_frontend");
    forcer.emplace(*exe);
  }

  so::CodeGate codeGate(*exe);
  so::frame_events::Init(exe->base);
  so::actor_pool::Init(exe->base);
  so::zone_keeper::Init(exe->base);
  so::black_screen::Init(exe->base);
  so::challenge_loading::Init(exe->base);
  so::challenge_players::Init(exe->base);
  so::cinematic_sync::Init(exe->base);
  so::cinematic_watch::Init(exe->base);
  so::city_sync::Init(exe->base);
  so::fast_travel::Init(*exe);
  so::guest_exit::Init(exe->base);
  so::guest_world::Init(*exe);
  so::hero_look::Init(exe->base);
  so::leave_watch::Init(exe->base);
  so::message_queues::Init(exe->base);
  so::people_watch::Init(exe->base);
  so::player_map::Init(exe->base);
  so::mission_limits::Init(exe->base);
  so::own_pace::Init(exe->base);
  so::scene_bystander::Init(exe->base);
  so::player_freedom::Init(exe->base);
  so::player_notices::Init(exe->base);
  so::guest_missions::Init(exe->base);
  so::world_reload::Init(exe->base);
  so::return_place::Init(exe->base);
  so::hud_notice::Init(exe->base);
  so::group_wait::Init(exe->base);
  so::direct_join::Init(*exe);
  so::respawn::Init(exe->base);
  so::scene_voices::Init(exe->base);
  so::fall_rescue::Init(exe->base);
  so::wardrobe_watch::Init(exe->base);
  so::session_saver::Init(*exe);

  // Arreglos de errores del juego en red: siempre activos, solo tocan código conocido.
  so::GameFixes fixes(*exe);

  // Siempre lo instalamos: con chaos_squad = 0 solo apunta qué tipo de
  // partida empieza el juego.
  so::menu_files::Init(exe->base);
  so::ChaosSquad chaos(*exe, cfg.chaosSquad, cfg.chaosArea);
  so::chaos_tab::Init(exe->base, dir);

  std::optional<so::LanExperiment> lan;
  std::optional<so::LanHost> lanHost;
  if (cfg.lanRole != 0) {
    const auto role = static_cast<so::LanRole>(cfg.lanRole);
    so::lan_role::Init(role, cfg.autoJoin);
    lan.emplace(*exe);
    if (role == so::LanRole::Host || role == so::LanRole::Join || so::JoinsFromGameplay(role)) {
      lanHost.emplace(*exe);
    }
  }
  // Jugar por internet con salas de Steam.
  const bool steamInvites = cfg.steamInvites && so::lan_role::CanSwitch();
  if (steamInvites) {
    so::steam_lobby::Init(*exe);
  }

  // El vigilante de congelamientos va en su propio hilo: si algo bloquea
  // este bucle principal, el vigilante sigue funcionando.
  static std::atomic<uint32_t> heartbeat{0};
  std::thread([exeCopy = *exe, intervalMs = static_cast<int>(cfg.watchIntervalMs)] {
    so::HangWatcher hangs(exeCopy, intervalMs, &heartbeat);
    for (;;) {
      Sleep(static_cast<DWORD>(intervalMs));
      hangs.Tick();
    }
  }).detach();

  ShutdownDetector shutdown(*exe);
  for (;;) {
    Sleep(static_cast<DWORD>(cfg.watchIntervalMs));
    ++heartbeat;
    so::own_saves::Tick();
    if (shutdown.Closing()) {
      continue;
    }
    if (spyRetriesLeft > 0) {
      --spyRetriesLeft;
      if (const int hooked = so::winsock_spy::Install(*exe, "Sunset.exe"); hooked > 0) {
        so::log::Info("Espía de red: {} funciones enganchadas (en el reintento)", hooked);
        spyRetriesLeft = 0;
      } else if (spyRetriesLeft == 0) {
        so::log::Warn("Espía de red: no encontré las funciones de red del juego; sigo sin espiar");
      }
    }
    // Los que cambian código del juego esperan a que esté completo; los que
    // solo leen pueden trabajar desde el principio.
    const bool codeReady = codeGate.Tick();
    if (codeReady) {
      so::save_keeper::Tick();  // El primero: protege las partidas antes de tocar nada.
      fixes.Tick();
      chaos.Tick();
      so::chaos_tab::Tick();
      so::menu_files::Tick();
      so::actor_pool::Tick();
      so::zone_keeper::Tick();
      so::black_screen::Tick();
      so::challenge_loading::Tick();
      so::challenge_players::Tick();
      so::cinematic_sync::Tick();
      so::cinematic_watch::Tick();
      so::city_sync::Tick();
      so::frame_events::Tick();
      so::fast_travel::Tick();
      so::guest_exit::Tick();
      so::guest_world::Tick();
      so::hero_look::Tick();
      so::leave_watch::Tick();
      so::message_queues::Tick();
      so::people_watch::Tick();
      so::player_map::Tick();
      so::mission_limits::Tick();
      so::own_pace::Tick();
      so::scene_bystander::Tick();
      so::player_freedom::Tick();
      so::guest_missions::Tick();
      so::world_reload::Tick();
      so::respawn::Tick();
      so::scene_voices::Tick();
      so::group_wait::Tick();
    }
    if (globals) {
      globals->Tick();
      modes->Tick();
      missions->Tick();
    }
    if (network) {
      network->Tick();
      ui->Tick();
    }
    if (forcer) {
      forcer->Tick();
    }
    if (lanHost && codeReady) {
      lanHost->Tick();
    }
    if (lan) {
      lan->Tick();
    }
    if (steamInvites && codeReady) {
      so::steam_lobby::Tick();
    }
  }
}

}  // namespace

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
  if (reason == DLL_PROCESS_ATTACH) {
    DisableThreadLibraryCalls(instance);
    if (HANDLE thread = CreateThread(nullptr, 0, ModMain, instance, 0, nullptr)) {
      CloseHandle(thread);
    }
  }
  return TRUE;
}
