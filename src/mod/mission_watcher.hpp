#pragma once

// Apunta en el log cómo van las misiones: cuántas hay completadas, cuáles están
// en curso y cada cambio. Si dos PCs juegan juntas, sus logs deben coincidir.

#include "core/memory.hpp"
#include "game/missions.hpp"

namespace so {

class MissionWatcher {
 public:
  explicit MissionWatcher(const memory::Module& exe) : exe_(exe) {}
  void Tick();

 private:
  void ReportAll(const game::missions::Snapshot& now) const;
  void ReportChanges(const game::missions::Snapshot& now) const;

  memory::Module exe_;
  game::missions::Snapshot last_;
};

}  // namespace so
