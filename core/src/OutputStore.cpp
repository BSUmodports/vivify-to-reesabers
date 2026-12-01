#include "vtr/OutputStore.hpp"

#include "vtr/Hash.hpp"
#include "vtr/Json.hpp"
#include "vtr/Paths.hpp"

namespace fs = std::filesystem;

namespace vtr {

namespace {
constexpr uint64_t kMaxPackageBytes = 256ull * 1024 * 1024;
}

OutputStore::OutputStore(fs::path presetsDir, fs::path dataDir)
    : presetsDir_(std::move(presetsDir)), dataDir_(std::move(dataDir)) {}

std::vector<OutputStore::Owned> OutputStore::Load() const {
  std::vector<Owned> out;
  std::string error;
  auto text = paths::ReadFileBounded(dataDir_ / "owned-outputs.json", 4 * 1024 * 1024, error);
  if (!text) return out;
  auto parsed = json::Parse(*text);
  if (!parsed.value) return out;
  if (auto const* files = parsed.value->Find("files")) {
    for (auto const& f : files->AsArray()) {
      Owned o{f.GetString("file").value_or(""), f.GetString("sha256").value_or(""), f.GetString("map").value_or("")};
      if (!o.file.empty() && paths::NormalizeRelative(o.file) == o.file && o.file.find('/') == std::string::npos)
        out.push_back(std::move(o));
    }
  }
  return out;
}

bool OutputStore::Save(std::vector<Owned> const& owned, std::string& error) const {
  json::Value doc = json::Value::MakeObject();
  doc.Set("format", "vtr-owned-outputs/1");
  doc.Set("presetsDir", presetsDir_.string());
  json::Value files = json::Value::MakeArray();
  for (auto const& o : owned) {
    json::Value f = json::Value::MakeObject();
    f.Set("file", o.file);
    f.Set("sha256", o.sha256);
    f.Set("map", o.map);
    files.Push(std::move(f));
  }
  doc.Set("files", std::move(files));
  return paths::WriteFileAtomic(dataDir_ / "owned-outputs.json", json::Write(doc), error);
}

std::optional<OutputStore::Owned> OutputStore::FindOwned(std::string const& fileName) const {
  for (auto const& o : Load())
    if (o.file == fileName) return o;
  return std::nullopt;
}

bool OutputStore::IsOwned(fs::path const& file) const {
  auto owned = FindOwned(file.filename().string());
  if (!owned) return false;
  std::string error;
  auto bytes = paths::ReadFileBounded(presetsDir_ / file.filename(), kMaxPackageBytes, error);
  return bytes && hash::Sha256Hex(*bytes) == owned->sha256;
}

std::vector<fs::path> OutputStore::OwnedFiles() const {
  std::vector<fs::path> out;
  for (auto const& o : Load()) out.push_back(presetsDir_ / o.file);
  return out;
}

OutputStore::InstallResult OutputStore::Install(reesabers::Package const& pkg, std::string const& mapFolderName) {
  InstallResult r;
  auto name = paths::NormalizeRelative(pkg.fileName);
  if (!name || name->find('/') != std::string::npos) {
    r.error = "invalid preset file name";
    return r;
  }
  // 1. Stage and validate exactly the bytes that will be installed.
  fs::path staged = dataDir_ / "staging" / *name;
  if (!paths::WriteFileAtomic(staged, pkg.bytes, r.error)) return r;
  std::string error;
  auto stagedBytes = paths::ReadFileBounded(staged, kMaxPackageBytes, error);
  if (!stagedBytes || *stagedBytes != pkg.bytes) {
    r.error = "staged preset could not be read back: " + error;
    return r;
  }
  auto validation = reesabers::Validate(*stagedBytes);
  if (!validation.ok) {
    r.error = "staged preset is invalid: " + validation.error;
    return r;
  }

  // 2. Never overwrite a file VTR does not own.
  fs::path dest = presetsDir_ / *name;
  std::error_code ec;
  bool exists = fs::exists(fs::symlink_status(dest, ec));
  if (exists) {
    if (!fs::is_regular_file(fs::symlink_status(dest, ec)) || !IsOwned(dest)) {
      r.error = "'" + *name + "' already exists in the ReeSabers preset folder and was not made by VTR (or was "
                "edited since); VTR will not overwrite it";
      return r;
    }
    // 3. Back up the previous VTR-owned version.
    fs::path backup = dataDir_ / "backup" / *name;
    fs::create_directories(backup.parent_path(), ec);
    fs::copy_file(dest, backup, fs::copy_options::overwrite_existing, ec);
    if (ec) {
      r.error = "could not back up the previous VTR preset: " + ec.message();
      return r;
    }
    r.backup = backup;
    r.replacedOwned = true;
  }

  // 4. Atomic install.
  r.installed = dest;
  if (!paths::WriteFileAtomic(dest, pkg.bytes, r.error)) {
    std::string rbError;
    if (r.backup) Rollback(r, rbError);
    return r;
  }

  // 5. Verify what landed on disk.
  auto installedBytes = paths::ReadFileBounded(dest, kMaxPackageBytes, error);
  if (!installedBytes || hash::Sha256Hex(*installedBytes) != hash::Sha256Hex(pkg.bytes)) {
    r.error = "installed preset did not verify: " + error;
    std::string rbError;
    Rollback(r, rbError);
    return r;
  }

  auto owned = Load();
  std::erase_if(owned, [&](Owned const& o) { return o.file == *name; });
  owned.push_back({*name, hash::Sha256Hex(pkg.bytes), mapFolderName});
  if (!Save(owned, r.error)) {
    // Without an ownership record VTR could never update or remove the file
    // safely again, so undo the install.
    std::string rbError;
    Rollback(r, rbError);
    return r;
  }
  fs::remove(staged, ec);
  r.ok = true;
  return r;
}

bool OutputStore::Rollback(InstallResult const& result, std::string& error) {
  std::error_code ec;
  if (result.installed.empty()) return true;
  if (result.backup) {
    std::string bytesError;
    auto bytes = paths::ReadFileBounded(*result.backup, kMaxPackageBytes, bytesError);
    if (!bytes) {
      error = "backup unreadable: " + bytesError;
      return false;
    }
    if (!paths::WriteFileAtomic(result.installed, *bytes, error)) return false;
    auto owned = Load();
    for (auto& o : owned)
      if (o.file == result.installed.filename().string()) o.sha256 = hash::Sha256Hex(*bytes);
    return Save(owned, error);
  }
  // No previous version: remove the new file only if it is what VTR wrote.
  if (fs::exists(result.installed, ec)) {
    auto owned = Load();
    bool recorded = false;
    for (auto const& o : owned) recorded |= o.file == result.installed.filename().string();
    if (recorded && !IsOwned(result.installed)) {
      error = "file changed since VTR wrote it; left in place";
      return false;
    }
    fs::remove(result.installed, ec);
    std::erase_if(owned, [&](Owned const& o) { return o.file == result.installed.filename().string(); });
    if (recorded) return Save(owned, error);
  }
  return true;
}

bool OutputStore::RemoveOwned(fs::path const& file, std::string& error) {
  if (!IsOwned(file)) {
    error = "not a VTR-owned file (or it was edited)";
    return false;
  }
  std::error_code ec;
  fs::remove(presetsDir_ / file.filename(), ec);
  if (ec) {
    error = ec.message();
    return false;
  }
  auto owned = Load();
  std::erase_if(owned, [&](Owned const& o) { return o.file == file.filename().string(); });
  return Save(owned, error);
}

}  // namespace vtr
