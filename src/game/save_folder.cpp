#include "game/save_folder.hpp"

#include "game/save_file.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <set>
#include <utility>

namespace so::game::save_folder {
namespace {

namespace fs = std::filesystem;

constexpr size_t kMaxArchived = 500;  // Unos 80 MB.
constexpr size_t kMaxBackups = 10;

// Un archivo que ya no está cuenta como el más viejo.
fs::file_time_type TimeOf(const fs::path& path) {
  std::error_code error;
  const auto time = fs::last_write_time(path, error);
  return error ? fs::file_time_type::min() : time;
}

void RemoveOldest(const fs::path& archive) {
  auto saves = List(archive);
  if (saves.size() <= kMaxArchived) {
    return;
  }
  std::ranges::sort(saves, {}, &TimeOf);
  saves.resize(saves.size() - kMaxArchived);
  std::error_code error;
  for (const fs::path& save : saves) {
    fs::remove(save, error);
  }
}

// Qué partidas hay: como el juego nunca cambia una ya escrita, basta el nombre y el tamaño.
std::set<std::pair<fs::path, uintmax_t>> Contents(const fs::path& folder) {
  std::set<std::pair<fs::path, uintmax_t>> contents;
  std::error_code error;
  for (const fs::path& save : List(folder)) {
    contents.emplace(save.filename(), fs::file_size(save, error));
  }
  return contents;
}

// Las copias que hizo BackUp, de la más vieja a la más nueva (el nombre es la fecha).
std::vector<fs::path> Backups(const fs::path& folder) {
  std::vector<fs::path> found;
  std::error_code error;
  for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
    if (it->path().filename().string().starts_with("20")) {
      found.push_back(it->path());
    }
  }
  std::ranges::sort(found);
  return found;
}

}  // namespace

bool IsSave(const fs::path& path) {
  const std::wstring name = path.filename().wstring();
  return name.starts_with(L"Sunset_") && name.ends_with(L".save") && name.find(L"userprefs") == std::wstring::npos;
}

std::vector<fs::path> List(const fs::path& folder) {
  std::vector<fs::path> saves;
  std::error_code error;
  for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
    if (IsSave(it->path())) {
      saves.push_back(it->path());
    }
  }
  return saves;
}

std::optional<fs::path> NewestWhole(const fs::path& folder) {
  auto saves = List(folder);
  std::ranges::sort(saves, std::ranges::greater{}, &TimeOf);
  const auto it = std::ranges::find_if(saves, &IsWhole);
  return it == saves.end() ? std::nullopt : std::optional(*it);
}

std::optional<std::string> Read(const fs::path& save) {
  std::ifstream file(save, std::ios::binary);
  if (!file) {
    return std::nullopt;
  }
  return std::string{std::istreambuf_iterator<char>(file), {}};
}

bool IsWhole(const fs::path& save) {
  const auto data = Read(save);
  return data && save_file::IsWhole(*data);
}

bool IsDamaged(const fs::path& save) {
  const auto data = Read(save);
  return data && !save_file::IsWhole(*data);
}

bool WriteNew(const fs::path& save, std::string_view data) {
  std::error_code error;
  if (fs::exists(save, error)) {
    return false;
  }
  fs::path unfinished = save;
  unfinished += L".escribiendo";  // Con este nombre el juego no la toma por una partida.
  {
    std::ofstream file(unfinished, std::ios::binary | std::ios::trunc);
    file.write(data.data(), static_cast<std::streamsize>(data.size()));
    file.close();
    if (!file) {
      fs::remove(unfinished, error);
      return false;
    }
  }
  fs::rename(unfinished, save, error);
  if (error) {
    std::error_code ignored;
    fs::remove(unfinished, ignored);
    return false;
  }
  return true;
}

bool CopyToArchive(const fs::path& save, const fs::path& archive) {
  std::error_code error;
  fs::create_directories(archive, error);
  fs::path target = archive / save.filename();
  for (int copy = 2; fs::exists(target, error); ++copy) {
    target = archive / (save.stem().wstring() + L"_" + std::to_wstring(copy) + L".save");
  }
  error.clear();
  if (!fs::copy_file(save, target, error) || error) {
    return false;
  }
  RemoveOldest(archive);
  return true;
}

// Copia y luego borra, porque las partidas y el juego pueden estar en discos distintos.
bool MoveToArchive(const fs::path& save, const fs::path& archive) {
  std::error_code error;
  return CopyToArchive(save, archive) && fs::remove(save, error);
}

std::optional<fs::path> BackUp(const fs::path& folder, const fs::path& backups, const std::string& date) {
  const auto contents = Contents(folder);
  auto previous = Backups(backups);
  if (contents.empty() || (!previous.empty() && Contents(previous.back()) == contents)) {
    return std::nullopt;
  }
  const fs::path target = backups / date;
  std::error_code error;
  fs::create_directories(target, error);
  for (const auto& [name, size] : contents) {
    fs::copy_file(folder / name, target / name, fs::copy_options::overwrite_existing, error);
    if (error) {
      return std::nullopt;
    }
  }
  previous.push_back(target);
  for (size_t i = 0; i + kMaxBackups < previous.size(); ++i) {
    fs::remove_all(previous[i], error);
  }
  return target;
}

}  // namespace so::game::save_folder
