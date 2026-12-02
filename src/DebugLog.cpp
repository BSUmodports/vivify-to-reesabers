#include "VTR/DebugLog.hpp"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>

#include "VTR/Common.hpp"
#include "VTR/Config.hpp"
#include "VTR/UpdateCheck.hpp"
#include "vtr/Json.hpp"
#include "vtr/Paths.hpp"

namespace fs = std::filesystem;

namespace VTR::DebugLog {

namespace {
constexpr uint64_t kPartBytes = 2ull * 1024 * 1024;
constexpr int kMaxParts = 8;
constexpr size_t kMaxConversions = 20;
std::recursive_mutex gMutex;
bool gStarted = false;

std::string Stamp(char const* format) {
  auto now = std::chrono::system_clock::now();
  std::time_t t = std::chrono::system_clock::to_time_t(now);
  std::tm tm{};
  localtime_r(&t, &tm);
  char buf[64];
  std::strftime(buf, sizeof buf, format, &tm);
  auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000;
  std::string s = buf;
  if (std::string_view(format).find("%S") != std::string_view::npos && std::string_view(format).find(' ') != std::string_view::npos) {
    char m[8];
    std::snprintf(m, sizeof m, ".%03d", static_cast<int>(ms));
    s += m;
  }
  return s;
}

fs::path Part(int n) {
  return fs::path(Directory()) / (n <= 1 ? std::string("vtr-debug.txt") : "vtr-debug-p" + std::to_string(n) + ".txt");
}

// Rotates parts when the current one is full: p(k) -> p(k+1), oldest dropped.
void RotateIfFull() {
  std::error_code ec;
  if (fs::file_size(Part(1), ec) < kPartBytes || ec) return;
  fs::remove(Part(kMaxParts), ec);
  for (int k = kMaxParts - 1; k >= 1; k--)
    if (fs::exists(Part(k), ec)) fs::rename(Part(k), Part(k + 1), ec);
}

void Append(std::string const& text) {
  std::error_code ec;
  fs::create_directories(Directory(), ec);
  RotateIfFull();
  std::ofstream out(Part(1), std::ios::app | std::ios::binary);
  out << text;
}

void Header() {
  std::ostringstream o;
  o << "\n==== VTR " << Version() << " (" << (BuildChannel().empty() ? "local" : BuildChannel()) << " "
    << (BuildCommit().empty() ? "no commit" : BuildCommit().substr(0, 12)) << ") session started " << Stamp("%Y-%m-%d %H:%M:%S")
    << " ====\n";
  Append(o.str());
}

std::string Fmt(float v) {
  char b[32];
  std::snprintf(b, sizeof b, "%g", v);
  return b;
}

void DescribeMaterial(std::ostringstream& o, vtr::MaterialInfo const& m, char const* indent) {
  o << indent << "material '" << m.name << "' shader '" << m.shader << "' queue " << m.renderQueue
    << " vertexColour " << (m.usesVertexColor ? (*m.usesVertexColor ? "yes" : "no") : "unknown") << "\n";
  if (!m.keywords.empty()) {
    o << indent << "  keywords:";
    for (auto const& k : m.keywords) o << " " << k;
    o << "\n";
  }
  for (auto const& [n, c] : m.colors) o << indent << "  colour " << n << " = (" << Fmt(c.r) << ", " << Fmt(c.g) << ", " << Fmt(c.b) << ", " << Fmt(c.a) << ")\n";
  for (auto const& [n, v] : m.vectors) o << indent << "  vector " << n << " = (" << Fmt(v[0]) << ", " << Fmt(v[1]) << ", " << Fmt(v[2]) << ", " << Fmt(v[3]) << ")\n";
  for (auto const& [n, f] : m.floats) o << indent << "  float " << n << " = " << Fmt(f) << "\n";
  for (auto const& t : m.textures)
    o << indent << "  texture " << t.property << " = '" << t.name << "' " << (t.png.empty() ? "no pixels" : std::to_string(t.png.size()) + " byte PNG")
      << (t.downscaled ? " (downscaled)" : "") << " tiling (" << Fmt(t.scaleX) << ", " << Fmt(t.scaleY) << ") offset (" << Fmt(t.offsetX) << ", " << Fmt(t.offsetY) << ")"
      << (t.note.empty() ? "" : " note: " + t.note) << "\n";
}
}  // namespace

bool IsDevBuild() { return BuildChannel() == "dev"; }

bool Enabled() { return IsDevBuild() && Config::Get().debugLogging; }

std::string Directory() { return (fs::path(kDataDir) / "logs").string(); }

void Line(std::string_view category, std::string const& text) {
  if (!Enabled()) return;
  try {
    std::lock_guard lock(gMutex);
    if (!gStarted) {
      gStarted = true;
      Header();
    }
    std::ostringstream o;
    o << Stamp("%H:%M:%S ") << "[" << category << "] " << text << "\n";
    Append(o.str());
  } catch (...) {
    // Logging must never take the game down.
  }
}

void Conversion(vtr::index::MapEntry const& map, vtr::SaberSource const& source, vtr::ConversionResult const& result) {
  if (!Enabled()) return;
  try {
    std::lock_guard lock(gMutex);
    fs::path root = fs::path(Directory()) / "conversions";
    fs::path dir = root / (Stamp("%Y%m%d-%H%M%S") + "-" + vtr::paths::Slug(map.folderName, 48, "map"));
    std::error_code ec;
    fs::create_directories(dir, ec);
    std::string error;
    std::ostringstream o;
    o << "VTR " << Version() << " " << BuildChannel() << " " << BuildCommit() << "\n";
    o << "map '" << map.folderName << "' song '" << map.songName << "'\n";
    o << "bundle " << source.bundleFile << " (" << source.bundleOrigin << ") sha256 " << source.bundleSha256 << "\n";
    o << "status " << vtr::ToString(result.status) << ", " << result.packages.size() << " package(s)\n\n";
    for (auto const* side : {"left", "right"}) {
      auto const& hand = std::string(side) == "left" ? source.left : source.right;
      if (!hand) continue;
      o << side << " hand: prefab '" << hand->assetPath << "' found " << hand->prefabFound << ", " << hand->rendererCount
        << " renderer(s), " << hand->nodes.size() << " object(s)\n";
      for (auto const& n : hand->nodes)
        o << "  object '" << n.path << "' parent " << n.parent << " pos (" << Fmt(n.position[0]) << ", " << Fmt(n.position[1]) << ", "
          << Fmt(n.position[2]) << ") rot (" << Fmt(n.rotation[0]) << ", " << Fmt(n.rotation[1]) << ", " << Fmt(n.rotation[2]) << ", "
          << Fmt(n.rotation[3]) << ") scale (" << Fmt(n.scale[0]) << ", " << Fmt(n.scale[1]) << ", " << Fmt(n.scale[2]) << ")\n";
      for (auto const& p : hand->parts) {
        o << "  part '" << p.name << "' mesh '" << p.mesh.name << "' " << p.mesh.VertexCount() << " vertices, "
          << p.mesh.TriangleCount() << " triangles, " << p.mesh.submeshes.size() << " submesh(es), materials";
        for (int m : p.materialIndices) o << " " << m;
        o << (p.skinned ? " (skinned)" : "") << "\n";
      }
      for (auto const& s : hand->skippedRenderers) o << "  skipped " << s << "\n";
      for (size_t i = 0; i < hand->materials.size(); i++) {
        o << "  [" << i << "] ";
        DescribeMaterial(o, hand->materials[i], "  ");
      }
      for (auto const& c : hand->clips)
        o << "  clip '" << c.name << "' (" << c.source << ") length " << Fmt(c.length) << " s, " << c.times.size()
          << " samples, " << c.nodes.size() << " moving object(s), " << c.materials.size() << " material value(s)"
          << (c.looping ? ", loops" : "") << "\n";
      o << "\n";
    }
    for (auto const* side : {"left", "right"}) {
      auto const& trail = std::string(side) == "left" ? source.leftTrail : source.rightTrail;
      if (!trail) continue;
      o << side << " trail: material '" << trail->assignment.asset << "' found " << trail->materialFound << "\n";
      if (trail->material) DescribeMaterial(o, *trail->material, "  ");
      o << "\n";
    }
    o << "report:\n";
    for (auto const* rep : {&source.extraction, &result.report}) {
      for (auto const& d : rep->diagnostics) o << "  " << d.code << " [" << d.subject << "] " << d.message << "\n";
      for (auto const& p : rep->properties) {
        static char const* const kStatus[] = {"converted", "approximated", "skipped", "unsupported"};
        o << "  " << kStatus[static_cast<int>(p.status)] << " " << p.feature << " / " << p.property << ": " << p.detail << "\n";
      }
    }
    vtr::paths::WriteFileAtomic(dir / "summary.txt", o.str(), error);
    vtr::paths::WriteFileAtomic(dir / "saber_source.json", vtr::json::Write(source.ToJson()), error);
    vtr::paths::WriteFileAtomic(dir / "quest.json", vtr::json::Write(result.ToParityJson()), error);
    for (auto const& p : result.packages) {
      vtr::paths::WriteFileAtomic(dir / p.fileName, p.bytes, error);
      vtr::paths::WriteFileAtomic(dir / (p.fileName + ".preset.json"), vtr::json::Write(p.preset, true), error);
    }
    Line("convert", "conversion details written to " + dir.string());
    // Keep the newest conversions only.
    std::vector<fs::path> all;
    for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) all.push_back(it->path());
    std::sort(all.begin(), all.end());
    while (all.size() > kMaxConversions) {
      fs::remove_all(all.front(), ec);
      all.erase(all.begin());
    }
  } catch (...) {
  }
}

void Notes(vtr::index::MapEntry const& map, vtr::NotesSource const& source, vtr::ConversionResult const& result) {
  if (!Enabled()) return;
  try {
    std::lock_guard lock(gMutex);
    fs::path dir = fs::path(Directory()) / "conversions" /
                   (Stamp("%Y%m%d-%H%M%S") + "-notes-" + vtr::paths::Slug(map.folderName, 40, "map"));
    std::error_code ec;
    fs::create_directories(dir, ec);
    std::ostringstream o;
    o << "VTR " << Version() << " notes conversion of '" << map.folderName << "': " << vtr::ToString(result.status)
      << ", " << result.packages.size() << " package(s)\n\n";
    for (auto const& n : map.notes)
      o << "assignment " << vtr::index::ToString(n.kind) << " '" << n.asset << "' track '" << n.track << "' beat " << n.beat
        << " debris '" << n.debrisAsset << "' (" << n.difficultyFile << ")\n";
    o << "\n";
    for (auto const& p : source.parts) {
      o << vtr::index::ToString(p.assignment.kind) << ": prefab '" << p.prefab.assetPath << "' found " << p.prefab.prefabFound
        << ", " << p.prefab.parts.size() << " part(s)\n";
      for (auto const& part : p.prefab.parts)
        o << "  part '" << part.name << "' " << part.mesh.VertexCount() << " vertices, " << part.mesh.TriangleCount() << " triangles\n";
      for (auto const& s : p.prefab.skippedRenderers) o << "  skipped " << s << "\n";
      for (auto const& m : p.prefab.materials) DescribeMaterial(o, m, "  ");
    }
    o << "\nreport:\n";
    for (auto const& d : result.report.diagnostics) o << "  " << d.code << " [" << d.subject << "] " << d.message << "\n";
    for (auto const& p : result.report.properties) o << "  " << p.feature << " / " << p.property << ": " << p.detail << "\n";
    std::string error;
    vtr::paths::WriteFileAtomic(dir / "summary.txt", o.str(), error);
    for (auto const& p : result.packages) {
      vtr::paths::WriteFileAtomic(dir / p.fileName, p.bytes, error);
      vtr::paths::WriteFileAtomic(dir / (p.fileName + ".preset.json"), vtr::json::Write(p.preset, true), error);
    }
    Line("notes", "note conversion details written to " + dir.string());
  } catch (...) {
  }
}

}  // namespace VTR::DebugLog
