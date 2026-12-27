#include "core/crash.hpp"

#include "core/log.hpp"

#include <windows.h>
// dbghelp.h necesita windows.h antes.
#include <dbghelp.h>
#include <tlhelp32.h>

#include <atomic>
#include <cwchar>
#include <format>
#include <string>
#include <vector>

namespace so::crash {
namespace {

memory::Module g_exe;
std::wstring g_dumpFile;
std::atomic<int> g_reported{0};

constexpr int kMaxReports = 3;         // Evita llenar el log si el error se repite.
constexpr int kStackSlotsToScan = 64;  // Cuánta pila revisamos buscando direcciones de retorno.

bool IsFatal(DWORD code) {
  switch (code) {
    case EXCEPTION_ACCESS_VIOLATION:
    case EXCEPTION_ILLEGAL_INSTRUCTION:
    case EXCEPTION_PRIV_INSTRUCTION:
    case EXCEPTION_STACK_OVERFLOW:
    case EXCEPTION_INT_DIVIDE_BY_ZERO:
    case EXCEPTION_ARRAY_BOUNDS_EXCEEDED:
      return true;
    default:
      return false;
  }
}

// "Sunset.exe+0x123", "d3d11.dll+0x456" o, si no es de ningún módulo, la dirección.
std::string Where(uintptr_t address) {
  if (memory::Contains(g_exe, address)) {
    return memory::Describe(g_exe, address, "Sunset.exe");
  }
  HMODULE module = nullptr;
  wchar_t path[MAX_PATH];
  if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                         reinterpret_cast<LPCWSTR>(address), &module) &&
      GetModuleFileNameW(module, path, MAX_PATH) > 0) {
    std::string name;
    for (const wchar_t* c = wcsrchr(path, L'\\') ? wcsrchr(path, L'\\') + 1 : path; *c; ++c) {
      name += static_cast<char>(*c < 128 ? *c : '?');  // Los nombres de DLL de Windows son ASCII.
    }
    return std::format("{}+0x{:X}", name, address - reinterpret_cast<uintptr_t>(module));
  }
  return std::format("0x{:X}", address);
}

void LogRegisters(const CONTEXT& c) {
  log::Error("  RAX={:016X} RBX={:016X} RCX={:016X} RDX={:016X}", c.Rax, c.Rbx, c.Rcx, c.Rdx);
  log::Error("  RSI={:016X} RDI={:016X} RBP={:016X} RSP={:016X}", c.Rsi, c.Rdi, c.Rbp, c.Rsp);
  log::Error("  R8 ={:016X} R9 ={:016X} R10={:016X} R11={:016X}", c.R8, c.R9, c.R10, c.R11);
  log::Error("  R12={:016X} R13={:016X} R14={:016X} R15={:016X}", c.R12, c.R13, c.R14, c.R15);
}

// Pila "de pobre": los valores de la pila que apuntan al código del juego
// suelen ser direcciones de retorno, es decir, quién llamó a quién.
void LogStackHints(const CONTEXT& c) {
  for (int i = 0; i < kStackSlotsToScan; ++i) {
    const auto value = memory::SafeRead<uintptr_t>(c.Rsp + i * sizeof(uintptr_t));
    if (value && memory::Contains(g_exe, *value)) {
      log::Error("  pila[RSP+0x{:X}] -> {}", i * sizeof(uintptr_t), Where(*value));
    }
  }
}

void WriteDump(EXCEPTION_POINTERS* info, const std::wstring& path = g_dumpFile) {
  HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) {
    return;
  }
  MINIDUMP_EXCEPTION_INFORMATION exception{GetCurrentThreadId(), info, FALSE};
  const auto type = static_cast<MINIDUMP_TYPE>(MiniDumpWithIndirectlyReferencedMemory | MiniDumpWithDataSegs);
  if (MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), file, type, info ? &exception : nullptr, nullptr,
                        nullptr)) {
    log::Error("  Volcado guardado en {}", std::filesystem::path(path).filename().string());
  }
  CloseHandle(file);
}

LONG CALLBACK OnException(EXCEPTION_POINTERS* info) {
  const DWORD code = info->ExceptionRecord->ExceptionCode;
  if (!IsFatal(code)) {
    return EXCEPTION_CONTINUE_SEARCH;
  }
  const int report = ++g_reported;
  if (report > kMaxReports) {
    return EXCEPTION_CONTINUE_SEARCH;
  }

  const auto address = reinterpret_cast<uintptr_t>(info->ExceptionRecord->ExceptionAddress);
  log::Error("EXCEPCIÓN 0x{:08X} en {} (hilo {})", code, Where(address), GetCurrentThreadId());
  if (code == EXCEPTION_ACCESS_VIOLATION && info->ExceptionRecord->NumberParameters >= 2) {
    const auto kind = info->ExceptionRecord->ExceptionInformation[0];
    const char* verb = kind == 0 ? "leer" : kind == 1 ? "escribir" : "ejecutar";
    log::Error("  Intentó {} la dirección 0x{:X}", verb, info->ExceptionRecord->ExceptionInformation[1]);
  }
  LogRegisters(*info->ContextRecord);
  LogStackHints(*info->ContextRecord);
  if (report == 1) {
    WriteDump(info);
  }
  // No arreglamos nada: dejamos que el juego (o Windows) siga con su gestión normal.
  return EXCEPTION_CONTINUE_SEARCH;
}

std::vector<DWORD> OtherThreadsOfThisProcess() {
  std::vector<DWORD> ids;
  HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
  if (snapshot == INVALID_HANDLE_VALUE) {
    return ids;
  }
  THREADENTRY32 entry{};
  entry.dwSize = sizeof(entry);
  for (BOOL ok = Thread32First(snapshot, &entry); ok; ok = Thread32Next(snapshot, &entry)) {
    if (entry.th32OwnerProcessID == GetCurrentProcessId() && entry.th32ThreadID != GetCurrentThreadId()) {
      ids.push_back(entry.th32ThreadID);
    }
  }
  CloseHandle(snapshot);
  return ids;
}

}  // namespace

// Foto de un hilo tomada mientras está pausado.
struct ThreadSnapshot {
  DWORD id = 0;
  bool ok = false;
  CONTEXT context{};
  uintptr_t stack[kStackSlotsToScan] = {};
};

void ReportAllThreads(bool writeDump) {
  log::Error("=== Informe de congelamiento: dónde está cada hilo del juego ===");
  // Reservamos toda la memoria ANTES de pausar hilos: si pausamos uno que
  // tiene tomado el gestor de memoria y luego pedimos memoria, nos
  // quedaríamos esperando para siempre. Por eso, mientras un hilo está
  // pausado solo copiamos datos; el log se escribe después.
  const std::vector<DWORD> ids = OtherThreadsOfThisProcess();
  std::vector<ThreadSnapshot> snapshots(ids.size());
  for (size_t i = 0; i < ids.size(); ++i) {
    ThreadSnapshot& shot = snapshots[i];
    shot.id = ids[i];
    HANDLE thread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, ids[i]);
    if (!thread) {
      continue;
    }
    if (SuspendThread(thread) != static_cast<DWORD>(-1)) {
      shot.context.ContextFlags = CONTEXT_FULL;
      shot.ok = GetThreadContext(thread, &shot.context) != FALSE;
      if (shot.ok) {
        SIZE_T read = 0;
        ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(shot.context.Rsp), shot.stack,
                          sizeof(shot.stack), &read);
      }
      ResumeThread(thread);
    }
    CloseHandle(thread);
  }

  for (const ThreadSnapshot& shot : snapshots) {
    if (!shot.ok) {
      continue;
    }
    // Solo nos interesan los hilos con código del juego en su pila; los
    // demás son de Windows o de drivers.
    bool interesting = memory::Contains(g_exe, shot.context.Rip);
    for (const uintptr_t value : shot.stack) {
      interesting = interesting || memory::Contains(g_exe, value);
    }
    if (!interesting) {
      continue;
    }
    log::Error("Hilo {}: está en {}", shot.id, Where(shot.context.Rip));
    for (int i = 0; i < kStackSlotsToScan; ++i) {
      if (memory::Contains(g_exe, shot.stack[i])) {
        log::Error("  pila[RSP+0x{:X}] -> {}", i * sizeof(uintptr_t), Where(shot.stack[i]));
      }
    }
  }
  if (writeDump) {
    std::filesystem::path hangFile(g_dumpFile);
    hangFile.replace_filename(L"SunsetOnline_hang.dmp");
    WriteDump(nullptr, hangFile.wstring());
  }
  log::Error("=== Fin del informe ===");
}

void Install(const memory::Module& exe, const std::filesystem::path& dumpFile) {
  g_exe = exe;
  g_dumpFile = dumpFile.wstring();
  // "Vectored" = se ejecuta antes que los manejadores del juego, así lo vemos todo.
  AddVectoredExceptionHandler(1, OnException);
}

}  // namespace so::crash
