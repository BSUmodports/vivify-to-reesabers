#pragma once
// Stages, validates and installs VTR-generated presets, tracking ownership so
// VTR never overwrites or deletes a file it did not create.

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "vtr/ReeSabers.hpp"

namespace vtr {

class OutputStore {
 public:
  // presetsDir: ReeSabers' preset folder. dataDir: VTR-owned folder for the
  // ownership manifest, staging and backups.
  OutputStore(std::filesystem::path presetsDir, std::filesystem::path dataDir);

  struct InstallResult {
    bool ok = false;
    std::string error;
    std::filesystem::path installed;
    std::optional<std::filesystem::path> backup;  // previous VTR-owned version
    bool replacedOwned = false;
  };

  // 1. write to staging and validate the staged bytes, 2. refuse when the
  // destination exists and is not VTR-owned (unchanged since VTR wrote it),
  // 3. back up a previous VTR-owned version, 4. atomic rename into place,
  // 5. read back and validate; on any failure restore the backup.
  InstallResult Install(reesabers::Package const& pkg, std::string const& mapFolderName);

  // Puts the backup taken by `result` back in place (or removes the new file
  // when there was none). Only touches VTR-owned files.
  bool Rollback(InstallResult const& result, std::string& error);

  bool IsOwned(std::filesystem::path const& file) const;
  std::vector<std::filesystem::path> OwnedFiles() const;
  // Deletes a VTR-owned file whose content still matches what VTR wrote.
  bool RemoveOwned(std::filesystem::path const& file, std::string& error);

  std::filesystem::path const& PresetsDir() const { return presetsDir_; }

 private:
  struct Owned {
    std::string file;  // file name inside presetsDir
    std::string sha256;
    std::string map;
  };
  std::vector<Owned> Load() const;
  bool Save(std::vector<Owned> const& owned, std::string& error) const;
  std::optional<Owned> FindOwned(std::string const& fileName) const;

  std::filesystem::path presetsDir_, dataDir_;
};

}  // namespace vtr
