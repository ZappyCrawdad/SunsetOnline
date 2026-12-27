// Cargador del mod.
//
// Windows busca XInput9_1_0.dll primero en la carpeta del juego, así que si
// ponemos esta DLL ahí, el juego la carga en lugar de la original. Hace dos cosas:
//   1. Reenvía las llamadas del mando a la XInput real de System32.
//   2. Carga SunsetOnline.dll, que es donde vive el mod.
//
// Este archivo es pequeño a propósito: casi nunca debería cambiar.

#include <windows.h>

#include <string>

namespace {

// No incluimos <xinput.h> porque declara estas mismas funciones y chocaría
// con las nuestras. Para reenviar no necesitamos conocer las estructuras.
using GetStateFn = DWORD(WINAPI*)(DWORD, void*);
using SetStateFn = DWORD(WINAPI*)(DWORD, void*);
using GetCapabilitiesFn = DWORD(WINAPI*)(DWORD, DWORD, void*);
using GetDSoundGuidsFn = DWORD(WINAPI*)(DWORD, GUID*, GUID*);

GetStateFn g_getState = nullptr;
SetStateFn g_setState = nullptr;
GetCapabilitiesFn g_getCapabilities = nullptr;
GetDSoundGuidsFn g_getDSoundGuids = nullptr;

INIT_ONCE g_realXInputOnce = INIT_ONCE_STATIC_INIT;

// GetProcAddress devuelve un puntero genérico; esta función lo convierte al
// tipo exacto de la función que esperamos.
template <class Fn>
Fn Resolve(HMODULE module, const char* name) {
  return reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(module, name)));
}

BOOL CALLBACK LoadRealXInput(PINIT_ONCE, PVOID, PVOID*) {
  wchar_t systemDir[MAX_PATH];
  const UINT len = GetSystemDirectoryW(systemDir, MAX_PATH);
  if (len == 0 || len >= MAX_PATH) {
    return FALSE;
  }

  const std::wstring path = std::wstring(systemDir) + L"\\XInput9_1_0.dll";
  HMODULE real = LoadLibraryW(path.c_str());
  if (!real) {
    return FALSE;
  }

  g_getState = Resolve<GetStateFn>(real, "XInputGetState");
  g_setState = Resolve<SetStateFn>(real, "XInputSetState");
  g_getCapabilities = Resolve<GetCapabilitiesFn>(real, "XInputGetCapabilities");
  g_getDSoundGuids = Resolve<GetDSoundGuidsFn>(real, "XInputGetDSoundAudioDeviceGuids");
  return TRUE;
}

// Se llama desde cada función exportada y no desde DllMain, porque cargar
// otra DLL dentro de DllMain puede bloquear el juego (el "loader lock").
void EnsureRealXInput() {
  InitOnceExecuteOnce(&g_realXInputOnce, LoadRealXInput, nullptr, nullptr);
}

DWORD WINAPI LoadModThread(LPVOID) {
  wchar_t exePath[MAX_PATH];
  const DWORD len = GetModuleFileNameW(nullptr, exePath, MAX_PATH);
  if (len == 0 || len >= MAX_PATH) {
    return 1;
  }

  std::wstring modPath(exePath, len);
  modPath.resize(modPath.find_last_of(L"\\/") + 1);
  modPath += L"SunsetOnline.dll";

  if (!LoadLibraryW(modPath.c_str())) {
    OutputDebugStringW(L"[SunsetOnline] No se pudo cargar SunsetOnline.dll\n");
    return 1;
  }
  return 0;
}

}  // namespace

extern "C" DWORD WINAPI Proxy_XInputGetState(DWORD userIndex, void* state) {
  EnsureRealXInput();
  return g_getState ? g_getState(userIndex, state) : ERROR_DEVICE_NOT_CONNECTED;
}

extern "C" DWORD WINAPI Proxy_XInputSetState(DWORD userIndex, void* vibration) {
  EnsureRealXInput();
  return g_setState ? g_setState(userIndex, vibration) : ERROR_DEVICE_NOT_CONNECTED;
}

extern "C" DWORD WINAPI Proxy_XInputGetCapabilities(DWORD userIndex, DWORD flags, void* capabilities) {
  EnsureRealXInput();
  return g_getCapabilities ? g_getCapabilities(userIndex, flags, capabilities) : ERROR_DEVICE_NOT_CONNECTED;
}

extern "C" DWORD WINAPI Proxy_XInputGetDSoundAudioDeviceGuids(DWORD userIndex, GUID* render, GUID* capture) {
  EnsureRealXInput();
  return g_getDSoundGuids ? g_getDSoundGuids(userIndex, render, capture) : ERROR_DEVICE_NOT_CONNECTED;
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
  if (reason == DLL_PROCESS_ATTACH) {
    DisableThreadLibraryCalls(instance);
    // El mod se carga en un hilo aparte por el mismo motivo del loader lock.
    if (HANDLE thread = CreateThread(nullptr, 0, LoadModThread, nullptr, 0, nullptr)) {
      CloseHandle(thread);
    }
  }
  return TRUE;
}
