// vtr-parity: Unix test harness for VTR's conversion code.
//
// TESTING UTILITY ONLY. This is not a VTR product, release, milestone or
// alternate converter; production conversion runs inside the Quest mod. It
// runs the same platform-independent converter (core/) on fixture inputs and
// compares normalised results with expected output or with results the Quest
// mod wrote (vtr-parity/1 documents), reporting success rates and differences.
// A pass here does not prove a preset loads in ReeSabers or works in-game.
//
// Usage:
//   vtr-parity run <fixtures-dir> [--update]   run every fixture case
//   vtr-parity compare <a.json> <b.json>        compare two vtr-parity/1 documents
//
// A fixture case is a directory containing:
//   map/                 a song folder (Info.dat, difficulty files, bundle files)
//   saber_source.json    vtr-saber-source/1: what the Quest extractor read
//   expected.json        vtr-parity/1 expected result (written with --update)
//   quest.json           optional vtr-parity/1 result exported by the Quest mod

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <string>

#include "vtr/BundleSaber.hpp"
#include "vtr/Converter.hpp"
#include "vtr/Json.hpp"
#include "vtr/MapIndex.hpp"
#include "vtr/Paths.hpp"

namespace fs = std::filesystem;
using vtr::json::Value;

namespace {

std::optional<Value> Load(fs::path const& file, std::string& error) {
  auto text = vtr::paths::ReadFileBounded(file, 512ull * 1024 * 1024, error);
  if (!text) return std::nullopt;
  auto parsed = vtr::json::Parse(*text);
  if (!parsed.value) {
    error = file.string() + ": " + parsed.error;
    return std::nullopt;
  }
  return std::move(*parsed.value);
}

// Lists differences between two JSON values (paths), up to `limit` lines.
void Diff(Value const& a, Value const& b, std::string const& path, std::vector<std::string>& out, size_t limit = 50) {
  if (out.size() >= limit) return;
  if (a.type() != b.type()) {
    out.push_back(path + ": type differs");
    return;
  }
  if (a.IsObject()) {
    for (auto const& [k, v] : a.AsObject()) {
      auto const* o = b.Find(k);
      if (o == nullptr) out.push_back(path + "/" + k + ": missing on right");
      else Diff(v, *o, path + "/" + k, out, limit);
    }
    for (auto const& [k, v] : b.AsObject())
      if (a.Find(k) == nullptr) out.push_back(path + "/" + k + ": missing on left");
    return;
  }
  if (a.IsArray()) {
    auto const& x = a.AsArray();
    auto const& y = b.AsArray();
    if (x.size() != y.size()) out.push_back(path + ": length " + std::to_string(x.size()) + " vs " + std::to_string(y.size()));
    for (size_t i = 0; i < std::min(x.size(), y.size()); i++) Diff(x[i], y[i], path + "[" + std::to_string(i) + "]", out, limit);
    return;
  }
  if (a != b) out.push_back(path + ": " + vtr::json::Write(a, false) + " vs " + vtr::json::Write(b, false));
}

int Compare(fs::path const& left, fs::path const& right) {
  std::string error;
  auto a = Load(left, error);
  auto b = a ? Load(right, error) : std::nullopt;
  if (!a || !b) {
    std::cerr << "error: " << error << "\n";
    return 2;
  }
  std::vector<std::string> diffs;
  Diff(*a, *b, "", diffs);
  if (diffs.empty()) {
    std::cout << "parity: identical\n";
    return 0;
  }
  std::cout << "parity: " << diffs.size() << " difference(s)\n";
  for (auto const& d : diffs) std::cout << "  " << d << "\n";
  return 1;
}

int Run(fs::path const& fixtures, bool update) {
  size_t cases = 0, converted = 0, matched = 0, failed = 0, questCompared = 0, questMatched = 0;
  std::vector<fs::path> dirs;
  std::error_code ec;
  for (auto const& e : fs::directory_iterator(fixtures, ec))
    if (e.is_directory() && fs::exists(e.path() / "saber_source.json")) dirs.push_back(e.path());
  std::sort(dirs.begin(), dirs.end());
  if (dirs.empty()) {
    std::cerr << "no fixture cases in " << fixtures << "\n";
    return 2;
  }
  for (auto const& dir : dirs) {
    cases++;
    std::string name = dir.filename().string();
    vtr::index::Options opts;
    auto map = vtr::index::IndexMapFolder(dir / "map", opts);
    std::string error;
    auto srcJson = Load(dir / "saber_source.json", error);
    std::optional<vtr::SaberSource> source;
    if (srcJson) source = vtr::SaberSource::FromJson(*srcJson, error);
    if (!source) {
      std::cout << "[FAIL] " << name << ": " << error << "\n";
      failed++;
      continue;
    }
    vtr::ConvertOptions co;
    co.vtrVersion = "parity";
    auto result = vtr::Convert(map, *source, co);
    Value parity = result.ToParityJson();
    Value indexJson = map.ToJson();
    parity.Set("index", Value(vtr::json::Object{
                            {"eligible", indexJson.Find("eligible")->Clone()},
                            {"sabers", Value(static_cast<uint64_t>(map.sabers.size()))},
                            {"bundle", indexJson.Find("bundles")->Find("selectedOrigin")->Clone()}}));
    if (result.status != vtr::ConversionStatus::Failed) converted++;

    fs::path expectedPath = dir / "expected.json";
    if (update) {
      vtr::paths::WriteFileAtomic(expectedPath, vtr::json::Write(parity), error);
      std::cout << "[UPDATED] " << name << " (" << vtr::ToString(result.status) << ")\n";
      matched++;
    } else {
      auto expected = Load(expectedPath, error);
      std::vector<std::string> diffs;
      if (!expected) diffs.push_back("no expected.json (" + error + ")");
      else Diff(*expected, parity, "", diffs);
      if (diffs.empty()) {
        matched++;
        std::cout << "[ OK ] " << name << " (" << vtr::ToString(result.status) << ")\n";
      } else {
        failed++;
        std::cout << "[DIFF] " << name << "\n";
        for (auto const& d : diffs) std::cout << "    " << d << "\n";
      }
    }
    if (fs::exists(dir / "quest.json")) {
      questCompared++;
      auto quest = Load(dir / "quest.json", error);
      std::vector<std::string> diffs;
      if (quest) {
        // The Quest export has no "index" block; compare conversion output only.
        Value q = quest->Clone(), c = parity.Clone();
        auto& co2 = c.MutObject();
        std::erase_if(co2, [](auto const& m) { return m.first == "index"; });
        Diff(q, c, "", diffs);
      } else {
        diffs.push_back(error);
      }
      if (diffs.empty()) questMatched++;
      std::cout << "       quest parity: " << (diffs.empty() ? "identical" : std::to_string(diffs.size()) + " difference(s)") << "\n";
      for (auto const& d : diffs) std::cout << "         " << d << "\n";
    }
  }
  std::printf("\ncases %zu, converted %zu (%.0f%%), matched expected %zu, failed %zu", cases, converted,
              cases ? 100.0 * converted / cases : 0.0, matched, failed);
  if (questCompared) std::printf(", quest parity %zu/%zu", questMatched, questCompared);
  std::printf("\nNote: CLI results are not proof of in-game compatibility; Quest runtime tests are authoritative.\n");
  return failed == 0 ? 0 : 1;
}

}  // namespace

// Reads a real map folder's bundle the way the Quest mod does (CPU reader),
// converts it and writes the .reesaber packages and a summary to `out`.
int Extract(std::string const& folder, std::string const& out) {
  vtr::index::Options options;
  auto map = vtr::index::IndexMapFolder(folder, options);
  auto best = map.bundles.Best();
  if (!best) {
    std::cerr << "no bundle in " << folder << "\n";
    return 1;
  }
  vtr::BundleExtractOptions eo;
  eo.step = [](std::string const& s) { std::cerr << "step: " << s << "\n"; };
  auto source = vtr::ExtractFromBundle(map, best->path, vtr::index::ToString(best->origin), "", eo);
  vtr::ConvertOptions co;
  co.vtrVersion = "cli";
  auto r = vtr::Convert(map, source, co);
  std::filesystem::create_directories(out);
  std::string error;
  vtr::paths::WriteFileAtomic(std::filesystem::path(out) / "saber_source.json", vtr::json::Write(source.ToJson()), error);
  for (auto const& p : r.packages)
    vtr::paths::WriteFileAtomic(std::filesystem::path(out) / p.fileName, p.bytes, error);
  for (auto const* rep : {&source.extraction, &r.report}) {
    for (auto const& d : rep->diagnostics) std::cout << "diag " << d.code << " [" << d.subject << "] " << d.message << "\n";
    for (auto const& p : rep->properties)
      std::cout << "prop " << p.feature << " " << p.property << " " << static_cast<int>(p.status) << " " << p.detail << "\n";
  }
  for (auto const* h : {source.left ? &*source.left : nullptr, source.right ? &*source.right : nullptr}) {
    if (!h) continue;
    std::cout << "hand " << h->assetPath << " found=" << h->prefabFound << " parts=" << h->parts.size()
              << " materials=" << h->materials.size() << " clips=" << h->clips.size() << " skipped=" << h->skippedRenderers.size() << "\n";
    for (auto const& p : h->parts)
      std::cout << "  part " << p.name << " verts=" << p.mesh.VertexCount() << " tris=" << p.mesh.TriangleCount() << "\n";
    for (auto const& m : h->materials) {
      std::cout << "  material " << m.name << " shader=" << m.shader << " queue=" << m.renderQueue << " textures:";
      for (auto const& t : m.textures) std::cout << " " << t.property << "=" << t.name << (t.png.empty() ? "(no pixels" + (t.note.empty() ? std::string() : ": " + t.note) + ")" : "(png " + std::to_string(t.png.size()) + ")");
      std::cout << "\n";
    }
    for (auto const& c : h->clips)
      std::cout << "  clip " << c.name << " len=" << c.length << " nodes=" << c.nodes.size() << " materials=" << c.materials.size() << "\n";
    for (auto const& s : h->skippedRenderers) std::cout << "  skipped " << s << "\n";
  }
  for (auto const* t : {source.leftTrail ? &*source.leftTrail : nullptr, source.rightTrail ? &*source.rightTrail : nullptr}) {
    if (!t) continue;
    std::cout << "trail " << t->assignment.asset << " found=" << t->materialFound;
    if (t->material)
      for (auto const& x : t->material->textures)
        std::cout << " " << x.property << "=" << x.name << (x.png.empty() ? "(no pixels " + x.note + ")" : "(png)");
    std::cout << "\n";
  }
  std::cout << "status " << vtr::ToString(r.status) << " packages " << r.packages.size() << "\n";
  int rc = r.packages.empty() ? 1 : 0;
  if (map.HasCustomNotes()) {
    auto notes = vtr::ExtractNotesFromBundle(map, best->path, vtr::index::ToString(best->origin), "", eo);
    auto n = vtr::ConvertNotes(map, notes, co);
    for (auto const& p : n.packages) vtr::paths::WriteFileAtomic(std::filesystem::path(out) / p.fileName, p.bytes, error);
    for (auto const& part : notes.parts)
      std::cout << "note " << vtr::index::ToString(part.assignment.kind) << " " << part.assignment.asset
                << " found=" << part.prefab.prefabFound << " parts=" << part.prefab.parts.size() << "\n";
    for (auto const* rep : {&n.report}) {
      for (auto const& d : rep->diagnostics) std::cout << "notes-diag " << d.code << " [" << d.subject << "] " << d.message << "\n";
      for (auto const& p : rep->properties)
        if (p.feature == "notes") std::cout << "notes-prop " << p.property << " " << static_cast<int>(p.status) << " " << p.detail << "\n";
    }
    std::cout << "notes-status " << vtr::ToString(n.status) << " packages " << n.packages.size() << "\n";
    if (rc != 0 && !n.packages.empty()) rc = 0;
  }
  return rc;
}

int main(int argc, char** argv) {
  if (argc == 4 && std::string(argv[1]) == "extract") return Extract(argv[2], argv[3]);
  if (argc >= 3 && std::string(argv[1]) == "run") return Run(argv[2], argc >= 4 && std::string(argv[3]) == "--update");
  if (argc == 4 && std::string(argv[1]) == "compare") return Compare(argv[2], argv[3]);
  std::cerr << "usage: vtr-parity run <fixtures-dir> [--update] | vtr-parity compare <a.json> <b.json> | vtr-parity extract <map-folder> <out-dir>\n";
  return 2;
}
