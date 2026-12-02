#pragma once
// Owns VTR's menu state and runs indexing, conversion and installation off the
// UI thread. Lives for the whole game session, so closing and reopening the
// menu keeps completed work.

#include <atomic>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "VTR/Environment.hpp"
#include "VTR/UpdateCheck.hpp"
#include "vtr/Converter.hpp"
#include "vtr/MapIndex.hpp"
#include "vtr/OutputStore.hpp"

namespace VTR {

enum class Phase { Idle, Indexing, Hashing, Extracting, Converting, Installing };

struct Progress {
  Phase phase = Phase::Idle;
  float fraction = 0.0f;  // of the current phase's real work
  std::string label = "Idle";
};

struct InstallState {
  bool attempted = false;
  bool ok = false;
  std::vector<std::string> installedFiles;
  std::string message;
};

class Controller {
 public:
  static Controller& Get();

  // At startup: if the previous conversion crashed (unfinished trace), record
  // where, switch that step off and clean VTR's work folder.
  void RecoverFromPreviousCrash();
  // A main-thread step threw: report it and return to Idle.
  void Fail(std::string const& what);

  // Main thread only.
  void RefreshEnvironment();
  // Indexes in the background. Unchanged map folders come from VTR's on-disk
  // index cache, so only new or changed maps are read; `full` re-reads all.
  void StartIndex(bool full = false);
  // Called when the menu opens: indexes (incrementally) without a button press.
  void AutoIndex();
  void Select(int index);
  void StartConvert();
  void StartTryOn();
  void CheckUpdates();

  bool Busy() const { return progress.phase != Phase::Idle; }
  bool CanIndex() const;
  bool CanConvert() const;
  bool CanTryOn() const;
  std::string ConvertBlocker() const;  // "" when Convert is allowed
  std::string TryOnBlocker() const;

  // Errors/warnings for the left panel: environment, index and conversion.
  std::vector<vtr::Diagnostic> Problems() const;

  void Subscribe(void* key, std::function<void()> onChange);
  void Unsubscribe(void* key);

  // State (read on the main thread).
  std::optional<Environment> env;
  std::optional<vtr::index::IndexResult> index;
  int selected = -1;
  std::optional<vtr::ConversionResult> result;
  std::string resultMap;  // folderName the result belongs to
  InstallState install;
  Progress progress;
  UpdateInfo update;
  NightlyResult nightly;  // nightly auto-update outcome this session
  // Dev builds: the dev (or nightly) build last seen, and actions on it.
  BuildUpdate dev;
  bool devBusy = false, devChecked = false;
  std::string DevTag() const;
  void DevUpdate(UpdateAction action);
  std::string status = "Looking for Vivify maps with custom sabers...";
  std::string previousCrash;  // "" when the last conversion finished
  int indexGeneration = 0;    // increases each time an index finishes

 private:
  void Notify();
  void SetProgress(Phase phase, float fraction, std::string label);
  std::map<void*, std::function<void()>> listeners_;
  std::atomic<bool> cancel_{false};
};

}  // namespace VTR
