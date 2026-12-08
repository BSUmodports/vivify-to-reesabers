// Unit tests for the platform-independent VTR core. Run on Linux/macOS hosts
// (CI and the vtr-parity harness); the same code is compiled into the Quest mod.

#include <algorithm>
#include <cmath>
#include <set>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <vector>

#include "vtr/Animation.hpp"
#include "vtr/Converter.hpp"
#include "vtr/Materials.hpp"
#include "vtr/Glb.hpp"
#include "vtr/Hash.hpp"
#include "vtr/Json.hpp"
#include "vtr/MapIndex.hpp"
#include "vtr/Metrics.hpp"
#include "vtr/OutputStore.hpp"
#include "vtr/Paths.hpp"
#include "vtr/Png.hpp"
#include "vtr/TextureDecode.hpp"
#include "vtr/UnityAssets.hpp"
#include "vtr/UnityBundle.hpp"
#include "vtr/ReeSabers.hpp"
#include "vtr/Render.hpp"
#include "vtr/Update.hpp"
#include <zlib.h>
#include "vtr/Version.hpp"
#include "vtr/Zip.hpp"

namespace fs = std::filesystem;
using namespace vtr;

namespace {
int gFailures = 0, gChecks = 0;
std::vector<std::pair<char const*, std::function<void()>>>& Registry() {
  static std::vector<std::pair<char const*, std::function<void()>>> r;
  return r;
}
struct Reg {
  Reg(char const* n, std::function<void()> f) { Registry().emplace_back(n, std::move(f)); }
};
#define TEST(name)                     \
  static void name();                  \
  static Reg reg_##name(#name, name);  \
  static void name()
#define CHECK(cond)                                                              \
  do {                                                                           \
    gChecks++;                                                                   \
    if (!(cond)) {                                                               \
      gFailures++;                                                               \
      std::printf("  FAILED %s:%d: %s\n", __FILE__, __LINE__, #cond);            \
    }                                                                            \
  } while (0)

struct TempDir {
  fs::path path;
  TempDir() {
    path = fs::temp_directory_path() / ("vtr-test-" + std::to_string(std::rand()) + std::to_string(std::rand()));
    fs::create_directories(path);
  }
  ~TempDir() {
    std::error_code ec;
    fs::remove_all(path, ec);
  }
};

void WriteText(fs::path const& p, std::string const& s) {
  fs::create_directories(p.parent_path());
  std::ofstream(p, std::ios::binary) << s;
}

MeshData Quad() {
  MeshData m;
  m.name = "quad";
  m.positions = {0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0};
  m.normals = {0, 0, -1, 0, 0, -1, 0, 0, -1, 0, 0, -1};
  m.uv0 = {0, 0, 1, 0, 1, 1, 0, 1};
  m.submeshes = {{0, 1, 2, 0, 2, 3}};
  return m;
}

MeshData Cube() {
  MeshData m;
  m.name = "cube";
  m.positions = {0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0, 0, 0, 1, 1, 0, 1, 1, 1, 1, 0, 1, 1};
  m.submeshes = {{0, 2, 1, 0, 3, 2, 4, 5, 6, 4, 6, 7, 0, 1, 5, 0, 5, 4, 2, 3, 7, 2, 7, 6, 1, 2, 6, 1, 6, 5, 0, 4, 7, 0, 7, 3}};
  return m;
}

HandSource Hand(std::string const& asset) {
  HandSource h;
  h.assetPath = asset;
  h.prefabFound = true;
  h.rendererCount = 1;
  h.materials.push_back({"Blade", "Custom/Glow", Color{1, 0, 0, 1}, "", false});
  MeshPart p;
  p.name = "Blade";
  p.mesh = Cube();
  p.materialIndices = {0};
  h.parts.push_back(p);
  return h;
}

TrailSource Trail() {
  TrailSource t;
  t.assignment.asset = "assets/trail.mat";
  t.assignment.topPos = index::Vec3{0, 0, 1};
  t.assignment.bottomPos = index::Vec3{0, 0, 0.2f};
  t.assignment.duration = 0.3f;
  t.assignment.samplingFrequency = 50;
  t.assignment.granularity = 70;
  t.materialFound = true;
  t.material = MaterialInfo{"Trail", "Custom/TrailAdditive", std::nullopt, "", false};
  return t;
}

std::string const kInfoV2 = R"({
  "_songName": "Test Song", "_songAuthorName": "Artist", "_levelAuthorName": "Mapper",
  "_customData": {"_assetBundle": {"_android2021": 1234, "_windows2021": 99}},
  "_difficultyBeatmapSets": [{"_beatmapCharacteristicName": "Standard", "_difficultyBeatmaps": [
    {"_difficulty": "ExpertPlus", "_beatmapFilename": "ExpertPlus.dat", "_customData": {"_requirements": ["Vivify"]}}
  ]}]
})";

std::string const kDiffV3 = R"({
  "version": "3.3.0",
  "customData": {"customEvents": [
    {"b": 4, "t": "AssignObjectPrefab", "d": {"saber": {"type": "Both", "asset": "assets/saber.prefab",
      "trailAsset": "assets/trail.mat", "trailTopPos": [0,0,1], "trailBottomPos": [0,0,0.2],
      "trailDuration": 0.3, "trailSamplingFrequency": 50, "trailGranularity": 70}}},
    {"b": 2, "t": "AssignObjectPrefab", "d": {"loadMode": "Additive", "saber": {"type": "Left", "asset": "assets/left.prefab"}}},
    {"b": 8, "t": "AssignObjectPrefab", "d": {"saber": {"type": "Right", "asset": null}}},
    {"b": 9, "t": "SetMaterialProperty", "d": {}}
  ]}
})";

}  // namespace

// --------------------------------------------------------------------------- json
// Conversion without the default whole-saber turn (simpler module layout).
ConvertOptions Unturned() {
  ConvertOptions o;
  o.modelRotation = {0, 0, 0};
  return o;
}

TEST(JsonRoundTrip) {
  auto r = json::Parse("\xEF\xBB\xBF{\"a\":[1,2.5,true,null,\"x\\u00e9\\n\"],\"b\":{}}");
  CHECK(r.value.has_value());
  CHECK(r.value->Find("a")->AsArray().size() == 5);
  CHECK(r.value->Find("a")->AsArray()[4].AsString() == "x\xC3\xA9\n");
  auto again = json::Parse(json::Write(*r.value));
  CHECK(again.value && *again.value == *r.value);
  CHECK(!json::Parse("{\"a\":1,}").value);
  CHECK(!json::Parse("[1] x").value);
  json::ParseLimits deep;
  deep.maxDepth = 4;
  CHECK(!json::Parse("[[[[[[1]]]]]]", deep).value);
  CHECK(json::Write(json::Value(-0.0), false) == "0");
}

TEST(JsonCopyOnWrite) {
  json::Value a = json::Value::MakeObject();
  a.Set("k", 1);
  json::Value b = a;
  b.Set("k", 2);
  CHECK(a.GetNumber("k") == 1.0);
  CHECK(b.GetNumber("k") == 2.0);
}

// --------------------------------------------------------------------------- paths
TEST(PathNormalisation) {
  CHECK(paths::NormalizeRelative("a/b.glb") == std::string("a/b.glb"));
  CHECK(paths::NormalizeRelative("a\\b") == std::string("a/b"));
  CHECK(!paths::NormalizeRelative("../x"));
  CHECK(!paths::NormalizeRelative("a/../../x"));
  CHECK(!paths::NormalizeRelative("/etc/passwd"));
  CHECK(!paths::NormalizeRelative("C:/x"));
  CHECK(!paths::NormalizeRelative("a//b"));
  CHECK(!paths::NormalizeRelative("a/./b"));
  CHECK(!paths::NormalizeRelative(std::string("a\0b", 3)));
  CHECK(paths::Slug("Hello, World! (Remix)") == "Hello_World_Remix");
  CHECK(paths::Slug("***") == "saber");
  TempDir t;
  CHECK(paths::SafeJoin(t.path, "x/y").has_value());
  CHECK(!paths::SafeJoin(t.path, "../y").has_value());
}

TEST(PathSymlinkEscape) {
  TempDir t;
  fs::create_directories(t.path / "root");
  fs::create_directories(t.path / "outside");
  std::error_code ec;
  fs::create_directory_symlink(t.path / "outside", t.path / "root" / "link", ec);
  if (!ec) CHECK(!paths::SafeJoin(t.path / "root", "link/file").has_value());
  WriteText(t.path / "outside" / "f.txt", "x");
  fs::create_symlink(t.path / "outside" / "f.txt", t.path / "root" / "f.txt", ec);
  std::string err;
  if (!ec) CHECK(!paths::ReadFileBounded(t.path / "root" / "f.txt", 100, err));
  WriteText(t.path / "big.txt", std::string(200, 'x'));
  CHECK(!paths::ReadFileBounded(t.path / "big.txt", 100, err));
}

// --------------------------------------------------------------------------- versions
TEST(Versions) {
  CHECK(version::Parse("v1.2.3")->ToString() == "1.2.3");
  CHECK(version::Compare(*version::Parse("0.4.0"), *version::Parse("0.3.18")) == 1);
  CHECK(version::Compare(*version::Parse("1.0.0-rc.1"), *version::Parse("1.0.0")) == -1);
  CHECK(!version::Parse("1"));
  CHECK(!version::Parse("1.x.3"));
  CHECK(version::CheckGameVersion("1.40.8_7379") == version::GateResult::Supported);
  CHECK(version::CheckGameVersion("1.45.3_30054") == version::GateResult::UnsupportedGame);
  CHECK(version::CheckGameVersion("1.37.1") == version::GateResult::UnsupportedGame);
  CHECK(version::CheckGameVersion("garbage") == version::GateResult::UnknownGame);
  CHECK(version::CheckReeSabers(std::nullopt) == version::DependencyState::Missing);
  CHECK(version::CheckReeSabers(std::string("0.3.18")) == version::DependencyState::TooOld);
  CHECK(version::CheckReeSabers(std::string("0.4.0")) == version::DependencyState::Ok);
  CHECK(version::CheckReeSabers(std::string("0.4.2")) == version::DependencyState::Ok);
}

TEST(Hashes) {
  CHECK(hash::Sha256Hex("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  CHECK(hash::Sha256Hex("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  CHECK(hash::Sha256Hex(std::string(64, 'a')) == "ffe054fe7ae0cb6dc65c3af9b61d5209f439851db43d0ba5997337df154668eb");
  CHECK(hash::Crc32("123456789") == 0xCBF43926u);
  // Streaming in odd chunk sizes matches one-shot hashing.
  std::string data(1000, 'x');
  for (size_t i = 0; i < data.size(); i++) data[i] = static_cast<char>(i * 31);
  hash::Sha256 s;
  for (size_t at = 0; at < data.size(); at += 37) s.Update(std::string_view(data).substr(at, 37));
  CHECK(s.FinalHex() == hash::Sha256Hex(data));
  TempDir t;
  WriteText(t.path / "f.bin", data);
  std::string err;
  CHECK(hash::Sha256File(t.path / "f.bin", 1 << 20, err) == hash::Sha256Hex(data));
  CHECK(!hash::Sha256File(t.path / "f.bin", 10, err));
}

// --------------------------------------------------------------------------- index
TEST(IndexV2InfoV3Difficulty) {
  TempDir t;
  fs::path map = t.path / "1a2b (Test Song - Mapper)";
  WriteText(map / "Info.dat", kInfoV2);
  WriteText(map / "ExpertPlus.dat", kDiffV3);
  WriteText(map / "bundleAndroid2021.vivify", "UnityFS");
  index::Options o;
  auto e = index::IndexMapFolder(map, o);
  CHECK(e.isVivifyMap);
  CHECK(e.eligible);
  CHECK(e.songName == "Test Song");
  CHECK(e.mapper == "Mapper");
  CHECK(e.bundles.androidCrc == 1234);
  CHECK(e.bundles.android.has_value());
  // Both (x2) + Left additive; the null clear and unrelated events are ignored.
  CHECK(e.sabers.size() == 3);
  CHECK(e.sabers[0].beat == 2 && e.sabers[0].additive && e.sabers[0].hand == index::Hand::Left);
  auto right = e.PrimaryFor(index::Hand::Right);
  CHECK(right && right->asset == "assets/saber.prefab" && right->trail.has_value());
  CHECK(right->trail->granularity == 70);
  CHECK(right->trail->topPos && right->trail->topPos->z == 1.0f);
}

TEST(IndexV2CustomEventsAndV4Info) {
  TempDir t;
  fs::path map = t.path / "m";
  WriteText(map / "Info.dat", R"({"version":"4.0.0","song":{"title":"V4 Song","author":"A"},
    "customData":{"assetBundle":{"android2021":7}},
    "difficultyBeatmaps":[{"beatmapDataFilename":"Hard.dat","beatmapAuthors":{"mappers":["M4"]}}]})");
  WriteText(map / "Hard.dat", R"({"_customData":{"_customEvents":[
    {"_time":1,"_type":"AssignObjectPrefab","_data":{"_saber":{"_type":"SaberB","_asset":"assets/b.prefab"}}}]}})");
  index::Options o;
  auto e = index::IndexMapFolder(map, o);
  CHECK(e.songName == "V4 Song" && e.mapper == "M4");
  CHECK(e.sabers.size() == 1 && e.sabers[0].hand == index::Hand::Right && e.sabers[0].asset == "assets/b.prefab");
  CHECK(!e.eligible);  // no bundle on disk
  CHECK(e.ineligibleReason == "No asset bundle found");
  // A PC-only map is now convertible: VTR retargets a private copy.
  WriteText(map / "bundleWindows2021.vivify", "UnityFS");
  e = index::IndexMapFolder(map, o);
  CHECK(e.eligible && e.bundles.Best()->origin == index::BundleOrigin::Pc);
}

TEST(IndexConvertedBundleAndFiltering) {
  TempDir t;
  fs::path root = t.path / "CustomLevels";
  fs::path conv = t.path / "ConvertedBundles";
  fs::path map = root / "abc (Song - X)";
  WriteText(map / "Info.dat", kInfoV2);
  WriteText(map / "ExpertPlus.dat", kDiffV3);
  std::string prefix = index::ConvertedPrefix("abc (Song - X)");
  CHECK(prefix == "abc__Song_-_X_");
  WriteText(conv / prefix / (prefix + "_0123456789abcdef.vivify"), "UnityFS");
  WriteText(conv / prefix / (prefix + "_0123456789abcdef.vivify.eye-left.vivify"), "UnityFS");
  // Derived builds Vivify-Quest writes beside the conversion (newer, so they
  // would win on time): never the map's bundle.
  WriteText(conv / prefix / (prefix + "_0123456789abcdef_blit.vivify"), "UnityFS");
  WriteText(conv / prefix / (prefix + "_0123456789abcdef_donor.vivify"), "UnityFS");
  WriteText(conv / prefix / "other_0123456789abcdef.vivify", "UnityFS");
  // A plain non-Vivify map and an unsafe difficulty path.
  WriteText(root / "plain" / "Info.dat", R"({"_songName":"Plain","_difficultyBeatmapSets":[]})");
  fs::path bad = root / "bad";
  WriteText(bad / "Info.dat", R"({"_customData":{"_assetBundle":{"_android2021":1}},"_difficultyBeatmapSets":[
    {"_difficultyBeatmaps":[{"_beatmapFilename":"../../escape.dat"}]}]})");
  index::Options o;
  o.roots = {root};
  o.convertedRoot = conv;
  size_t progressCalls = 0;
  o.progress = [&](size_t, size_t) { progressCalls++; };
  auto r = index::IndexAll(o);
  CHECK(r.scannedFolders == 3);
  CHECK(progressCalls == 3);
  CHECK(r.maps.size() == 2);  // "plain" is not a Vivify map
  CHECK(r.EligibleCount() == 1);
  CHECK(r.maps[0].eligible && r.maps[0].bundles.converted.has_value());
  CHECK(r.maps[0].bundles.converted->filename().string() == prefix + "_0123456789abcdef.vivify");
  // Candidates: the conversion first, then (once there is one) the PC bundle.
  auto cands = r.maps[0].bundles.Candidates();
  CHECK(cands.size() == 1 && cands[0].origin == index::BundleOrigin::VivifyConverted);
  WriteText(map / "bundleWindows2021.vivify", "UnityFS");
  auto withPc = index::IndexMapFolder(map, o).bundles.Candidates();
  CHECK(withPc.size() == 2 && withPc[0].origin == index::BundleOrigin::VivifyConverted &&
        withPc[1].origin == index::BundleOrigin::Pc);
  bool sawPathWarning = false;
  for (auto const& d : r.maps[1].report.diagnostics) sawPathWarning |= d.code == "index.path";
  CHECK(sawPathWarning);
}

TEST(IndexFindsBundlesByContent) {
  TempDir t;
  fs::path root = t.path / "levels";
  fs::path conv = t.path / "ConvertedBundles";
  auto mapWith = [&](std::string const& name) {
    fs::path m = root / name;
    WriteText(m / "Info.dat", kInfoV2);
    WriteText(m / "ExpertPlus.dat", kDiffV3);
    return m;
  };
  index::Options o;
  o.convertedRoot = conv;
  // Converter output under its own name beats a PC bundle; non-bundles with a
  // .vivify name and known non-bundle extensions are ignored.
  fs::path a = mapWith("a");
  WriteText(a / "bundleWindows2019.vivify", "UnityFS");
  WriteText(a / "bundleWindows2021.vivify", "UnityFS");
  WriteText(a / "MyMap_Android.vivify", "UnityFS");
  WriteText(a / "notes.vivify", "hello");
  WriteText(a / "cover.png", "UnityFS");
  auto ea = index::IndexMapFolder(a, o);
  CHECK(ea.bundles.Best()->origin == index::BundleOrigin::Android);
  CHECK(ea.bundles.android->filename() == "MyMap_Android.vivify");
  CHECK(ea.bundles.windows.size() == 2 && ea.bundles.windows[0].filename() == "bundleWindows2021.vivify");
  CHECK(ea.bundles.unnamed.empty());
  // An unknown-name bundle is used before the PC bundle.
  fs::path b = mapWith("b");
  WriteText(b / "bundleWindows2021.vivify", "UnityFS");
  WriteText(b / "saberstuff", "UnityFS");
  auto eb = index::IndexMapFolder(b, o);
  CHECK(eb.bundles.Best()->origin == index::BundleOrigin::Unnamed && eb.bundles.Best()->path.filename() == "saberstuff");
  // Vivify's older flat cache layout, and a replay build only as a last resort.
  fs::path c = mapWith("c (Song - X)");
  std::string pc = index::ConvertedPrefix("c (Song - X)");
  WriteText(conv / (pc + "_00000000000000aa.vivify"), "UnityFS");
  auto ec = index::IndexMapFolder(c, o);
  CHECK(ec.bundles.Best()->origin == index::BundleOrigin::VivifyConverted);
  CHECK(ec.bundles.converted->filename() == pc + "_00000000000000aa.vivify");
  fs::path d = mapWith("d");
  WriteText(conv / "d" / "d_00000000000000bb_replay.vivify", "UnityFS");
  auto ed = index::IndexMapFolder(d, o);
  CHECK(ed.bundles.converted && ed.bundles.converted->filename() == "d_00000000000000bb_replay.vivify");
  WriteText(conv / "d" / "d_00000000000000bb.vivify", "UnityFS");
  CHECK(index::IndexMapFolder(d, o).bundles.converted->filename() == "d_00000000000000bb.vivify");
  CHECK(index::IndexMapFolder(d, o).ToJson().Find("bundles")->GetString("selectedOrigin") == std::string("vivify-converted"));
}

TEST(IndexMalformedJson) {
  TempDir t;
  WriteText(t.path / "m" / "Info.dat", "{not json");
  index::Options o;
  auto e = index::IndexMapFolder(t.path / "m", o);
  CHECK(!e.eligible);
  CHECK(e.report.Count(Severity::Warning) == 1);
}

// --------------------------------------------------------------------------- geometry
TEST(GlbWriteInspect) {
  MeshData q = Quad();
  std::string bytes = glb::Write({{&q, 0, Color{}, "M"}}, "quad");
  std::string err;
  auto s = glb::Inspect(bytes, err);
  CHECK(s.has_value());
  CHECK(s && s->triangles == 2 && s->vertices == 4 && s->primitives == 1);
  CHECK(bytes.size() % 4 == 0);
  std::string truncated = bytes.substr(0, bytes.size() - 8);
  CHECK(!glb::Inspect(truncated, err));
  CHECK(glb::Write({{&q, 0, Color{}, "M"}}, "quad") == bytes);  // deterministic
}

TEST(MeshValidation) {
  MeshData q = Quad();
  CHECK(q.Validate().empty());
  q.submeshes[0].push_back(9);
  CHECK(!q.Validate().empty());
  MeshData nan = Quad();
  nan.positions[0] = NAN;
  CHECK(!nan.Validate().empty());
  MeshData empty;
  CHECK(!empty.Validate().empty());
}

TEST(PolygonCounts) {
  CHECK(metrics::PolygonCount(Quad()) == 1);
  CHECK(metrics::PolygonCount(Cube()) == 6);
  MeshData tri;
  tri.positions = {0, 0, 0, 1, 0, 0, 0, 1, 0};
  tri.submeshes = {{0, 1, 2}};
  CHECK(metrics::PolygonCount(tri) == 1);
}

TEST(FpsEstimateIsLabelled) {
  CHECK(!metrics::EstimateFps({0, 0, 0}));
  auto e = metrics::EstimateFps({20000, 4, 2});
  CHECK(e && e->costMs > 0 && e->estimatedFps <= 90.0);
  CHECK(e->basis.find("Estimate") == 0);
  auto heavy = metrics::EstimateFps({2'000'000, 50, 2});
  CHECK(heavy && heavy->estimatedFps < 90.0);
}

// --------------------------------------------------------------------------- zip
TEST(ZipRoundTripAndRejects) {
  std::string z = zip::WriteStored({{"preset.json", "{}"}, {"geometry/a.glb", "abc"}});
  std::string err;
  auto files = zip::ReadStored(z, err);
  CHECK(files && files->size() == 2 && files->at("geometry/a.glb") == "abc");
  std::string evil = zip::WriteStored({{"../evil", "x"}});
  CHECK(!zip::ReadStored(evil, err));
  CHECK(err.find("unsafe") != std::string::npos);
  std::string corrupt = z;
  corrupt[corrupt.find("abc")] = 'X';
  CHECK(!zip::ReadStored(corrupt, err));
  CHECK(!zip::ReadStored("PK", err));
}

// --------------------------------------------------------------------------- trails (0.0.2)
TEST(TrailConversionReportsEveryProperty) {
  Report r;
  auto t = reesabers::ConvertTrail(Trail(), r, "trail");
  auto const* cfg = t.module.Find("Config");
  CHECK(t.module.GetString("ModuleId") == std::string("reezonate.simple-trail"));
  CHECK(std::fabs(cfg->Find("MeshSettings")->GetNumber("TrailLength").value() - 0.3) < 1e-6);
  CHECK(cfg->Find("MeshSettings")->GetNumber("VerticalResolution") == 70.0);
  auto const* mat = cfg->Find("MaterialSettings");
  CHECK(std::fabs(mat->GetNumber("offset").value() - 1.0) < 1e-6);
  CHECK(std::fabs(mat->GetNumber("width").value() - 0.8) < 1e-6);
  CHECK(mat->Find("generalSettings")->GetNumber("blendingMode") == 0.0);
  bool sampling = false;
  for (auto const& p : r.properties)
    if (p.property == "trailSamplingFrequency") sampling = p.status == PropertyStatus::Skipped;
  CHECK(sampling);
  CHECK(r.Count(PropertyStatus::Approximated) >= 3);

  TrailSource missing = Trail();
  missing.materialFound = false;
  missing.assignment.topPos.reset();
  Report r2;
  reesabers::ConvertTrail(missing, r2, "trail");
  CHECK(r2.Count(Severity::Warning) == 1);
}

// --------------------------------------------------------------------------- converter
TEST(ConvertSharedSaberOnePackage) {
  index::MapEntry map;
  map.folderName = "f";
  map.songName = "Song";
  SaberSource s;
  s.left = Hand("assets/saber.prefab");
  s.right = Hand("assets/saber.prefab");
  s.leftTrail = Trail();
  s.rightTrail = Trail();
  ConvertOptions o;
  o.vtrVersion = "0.0.2";
  auto r = Convert(map, s, o);
  CHECK(r.status == ConversionStatus::Success);
  CHECK(r.packages.size() == 1);
  CHECK(r.packages[0].fileName == "VTR_Song.reesaber");
  CHECK(r.validations[0].models == 1 && r.validations[0].trails == 1);
  CHECK(r.metrics.triangles == 12u && r.metrics.polygons == 6u);
  CHECK(r.metrics.convertedShaderCount == 2u);
  CHECK(r.metrics.sourceShaderCount == 2u);
  CHECK(r.metrics.fps.has_value());
  CHECK(r.preview.size() == 1 && r.preview[0].mesh.TriangleCount() == 12);
  CHECK(reesabers::Validate(r.packages[0].bytes).ok);
  // Determinism: same input -> same bytes.
  auto r2 = Convert(map, s, o);
  CHECK(r2.packages[0].bytes == r.packages[0].bytes);
  CHECK(r.provenance.Find("outputs")->AsArray().size() == 1);
}

TEST(ConvertDifferentHandsAndModelOnly) {
  index::MapEntry map;
  map.folderName = "f";
  SaberSource s;
  s.left = Hand("assets/l.prefab");
  s.right = Hand("assets/r.prefab");
  ConvertOptions o;
  o.convertTrails = false;
  auto r = Convert(map, s, o);
  CHECK(r.packages.size() == 2);
  CHECK(r.report.Count(Severity::Warning) == 1);
  CHECK(r.validations[0].trails == 0);
}

TEST(ConvertPartialAndFailed) {
  index::MapEntry map;
  map.folderName = "f";
  SaberSource s;
  s.right = Hand("assets/r.prefab");
  s.right->skippedRenderers.push_back("Particles: ParticleSystemRenderer is not supported");
  s.rightTrail = Trail();
  auto r = Convert(map, s, {});
  CHECK(r.status == ConversionStatus::PartialSuccess);
  CHECK(r.packages.size() == 1);

  SaberSource missing;
  missing.right = HandSource{};
  missing.right->assetPath = "assets/missing.prefab";
  auto f = Convert(map, missing, {});
  CHECK(f.status == ConversionStatus::Failed);
  CHECK(f.packages.empty());
  CHECK(f.report.HasErrors());

  SaberSource bad;
  bad.right = Hand("assets/r.prefab");
  bad.right->parts[0].mesh.submeshes[0][0] = 999;
  auto b = Convert(map, bad, {});
  CHECK(b.status == ConversionStatus::Failed);

  auto none = Convert(map, SaberSource{}, {});
  CHECK(none.status == ConversionStatus::Failed);
}

TEST(SaberSourceJsonRoundTrip) {
  SaberSource s;
  s.mapFolderName = "f";
  s.bundleFile = "bundleAndroid2021.vivify";
  s.right = Hand("assets/r.prefab");
  s.rightTrail = Trail();
  std::string err;
  auto back = SaberSource::FromJson(s.ToJson(), err);
  CHECK(back.has_value());
  CHECK(back->right->parts[0].mesh.positions == s.right->parts[0].mesh.positions);
  CHECK(back->rightTrail->assignment.granularity == 70);
  index::MapEntry map;
  map.folderName = "f";
  CHECK(json::Write(Convert(map, s, {}).ToParityJson()) == json::Write(Convert(map, *back, {}).ToParityJson()));
}

TEST(ValidatorRejectsBrokenPackages) {
  auto pkg = reesabers::NewPackage("P", "P", "d");
  reesabers::AddModule(pkg, reesabers::CustomModelModule("m", "missing.glb"));
  pkg.Finish();
  CHECK(!reesabers::Validate(pkg.bytes).ok);
  auto empty = reesabers::NewPackage("P", "P", "d");
  empty.Finish();
  CHECK(!reesabers::Validate(empty.bytes).ok);
  auto stray = reesabers::NewPackage("P", "P", "d");
  Report r;
  reesabers::AddModule(stray, reesabers::ConvertTrail(Trail(), r, "t").module);
  stray.geometry.push_back({"geometry/extra.glb", "x"});
  stray.Finish();
  CHECK(!reesabers::Validate(stray.bytes).ok);
  auto evil = reesabers::NewPackage("P", "P", "d");
  reesabers::AddModule(evil, reesabers::CustomModelModule("m", "../x.glb"));
  evil.Finish();
  CHECK(!reesabers::Validate(evil.bytes).ok);
}

// --------------------------------------------------------------------------- output store
TEST(OutputStoreOwnershipAndRollback) {
  TempDir t;
  OutputStore store(t.path / "Presets", t.path / "VTR");
  index::MapEntry map;
  map.folderName = "f";
  map.songName = "Song";
  SaberSource s;
  s.right = Hand("assets/r.prefab");
  auto r = Convert(map, s, {});
  auto const& pkg = r.packages.at(0);

  auto first = store.Install(pkg, "f");
  CHECK(first.ok);
  CHECK(store.IsOwned(first.installed));
  CHECK(!first.backup);

  // Reinstalling over our own unchanged file is allowed and backs it up.
  auto second = store.Install(pkg, "f");
  CHECK(second.ok && second.backup.has_value() && second.replacedOwned);

  // A user-edited file is no longer ours: refuse to overwrite.
  WriteText(second.installed, "user edit");
  auto third = store.Install(pkg, "f");
  CHECK(!third.ok);
  CHECK(third.error.find("will not overwrite") != std::string::npos);

  // A foreign file with the same name is never overwritten.
  auto other = reesabers::NewPackage("Other", "Mine", "d");
  Report rr;
  reesabers::AddModule(other, reesabers::ConvertTrail(Trail(), rr, "t").module);
  other.Finish();
  WriteText(t.path / "Presets" / "Mine.reesaber", "someone else's preset");
  CHECK(!store.Install(other, "f").ok);
  std::string err;
  CHECK(!store.RemoveOwned(t.path / "Presets" / "Mine.reesaber", err));

  // Rollback of a fresh install removes it; cleanup only touches owned files.
  fs::remove(t.path / "Presets" / "Mine.reesaber");
  auto fresh = store.Install(other, "f");
  CHECK(fresh.ok);
  CHECK(store.Rollback(fresh, err));
  CHECK(!fs::exists(fresh.installed));
}

// --------------------------------------------------------------------------- textures
// A real 1x1 PNG.
std::string const kPng = std::string("\x89PNG\r\n\x1a\n", 8) +
                         *hash::Base64Decode("AAAADUlIRFIAAAABAAAAAQgGAAAAHxXEiQAAAA1JREFUeJxj+M/A8B8ABQAB/6Zcm10AAAAASUVORK5CYII=");

TEST(Base64RoundTrip) {
  for (std::string s : std::vector<std::string>{"", "a", "ab", "abc", "abcd", std::string("\0\xff\x10", 3)})
    CHECK(hash::Base64Decode(hash::Base64Encode(s)) == s);
  CHECK(hash::Base64Encode("Man") == "TWFu");
  CHECK(!hash::Base64Decode("abc"));
  CHECK(!hash::Base64Decode("a=bc"));
}

TEST(TexturesAreEmbeddedAndValidated) {
  index::MapEntry map;
  map.folderName = "f";
  map.songName = "Tex";
  SaberSource s;
  s.right = Hand("assets/r.prefab");
  s.right->materials[0].mainTextureName = "blade_albedo";
  s.right->materials[0].mainTexturePng = kPng;
  s.rightTrail = Trail();
  s.rightTrail->material->mainTextureName = "trail_gradient";
  s.rightTrail->material->mainTexturePng = kPng;  // same image: stored once
  auto r = Convert(map, s, Unturned());
  CHECK(r.status == ConversionStatus::Success);
  auto const& pkg = r.packages.at(0);
  CHECK(pkg.textures.size() == 1);
  CHECK(r.validations[0].textures == 1);
  std::string err;
  auto files = zip::ReadStored(pkg.bytes, err);
  CHECK(files && files->count(pkg.textures[0].name) == 1);
  auto const& mods = pkg.preset.Find("Roots")->AsArray()[0].Find("Modules")->AsArray();
  std::string id = pkg.textures[0].name.substr(9);
  CHECK(mods[0].Find("Config")->Find("TexturesSettings")->GetString("mainTextureId") == id);
  CHECK(mods[1].Find("Config")->Find("MaterialSettings")->Find("generalSettings")->GetString("customTextureId") == id);
  bool trailTex = false;
  for (auto const& p : r.report.properties)
    if (p.property == "trail texture") trailTex = p.status == PropertyStatus::Approximated;
  CHECK(trailTex);
  // Unread texture: reported, not faked.
  SaberSource unread = s;
  unread.rightTrail->material->mainTexturePng.clear();
  unread.right->materials[0].mainTexturePng.clear();
  auto u = Convert(map, unread, {});
  CHECK(u.packages.at(0).textures.empty());
  CHECK(u.report.Count(PropertyStatus::Unsupported) == 2);
  // Validator: missing and non-PNG textures are rejected.
  auto bad = reesabers::NewPackage("P", "P", "d");
  reesabers::AddModule(bad, reesabers::CustomModelModule("m", "x.glb", "missing.png"));
  MeshData q = Quad();
  bad.geometry.push_back({"geometry/x.glb", glb::Write({{&q, 0, Color{}, "M"}}, "q")});
  bad.Finish();
  CHECK(reesabers::Validate(bad.bytes).error.find("missing") != std::string::npos);
  bad.textures.push_back({"textures/missing.png", "not a png"});
  bad.Finish();
  CHECK(reesabers::Validate(bad.bytes).error.find("not a PNG") != std::string::npos);
  // JSON round trip keeps the PNG bytes.
  auto back = SaberSource::FromJson(s.ToJson(), err);
  CHECK(back && back->rightTrail->material->mainTexturePng == kPng);
}

// --------------------------------------------------------------------------- unity bundles
namespace {
void Le32(std::string& s, uint32_t v) {
  for (int i = 0; i < 4; i++) s.push_back(static_cast<char>((v >> (8 * i)) & 0xFF));
}
void Be32(std::string& s, uint32_t v) {
  for (int i = 3; i >= 0; i--) s.push_back(static_cast<char>((v >> (8 * i)) & 0xFF));
}
void Be64(std::string& s, uint64_t v) {
  for (int i = 7; i >= 0; i--) s.push_back(static_cast<char>((v >> (8 * i)) & 0xFF));
}

// A version-22 serialized file holding one Mesh object whose type tree is
// { m_Name: string, m_Tris: vector<int>, m_IsReadable: bool (aligned), m_KeepVertices: bool }.
// Returns the file and the offset of the m_IsReadable byte.
std::pair<std::string, size_t> SyntheticMeshFile(uint8_t readable, uint32_t classId = 43) {
  std::string strings;
  auto str = [&](char const* t) {
    uint32_t off = static_cast<uint32_t>(strings.size());
    strings += t;
    strings.push_back('\0');
    return off;
  };
  struct N {
    uint8_t level, flags;
    uint32_t name;
    int32_t size;
    uint32_t meta;
    uint32_t type = 0;
  };
  uint32_t sMesh = str("Mesh"), sName = str("m_Name"), sArray = str("Array"), sSize = str("size"), sData = str("data"),
           sTris = str("m_Tris"), sReadable = str("m_IsReadable"), sKeep = str("m_KeepVertices");
  uint32_t tString = str("string"), tInt = str("int"), tChar = str("char"), tVector = str("vector"),
           tBool = str("bool");
  std::vector<N> nodes = {{0, 0, sMesh, -1, 0, sMesh},          {1, 0, sName, -1, 0x8000, tString},
                          {2, 1, sArray, -1, 0x4000, sArray},   {3, 0, sSize, 4, 0, tInt},
                          {3, 0, sData, 1, 0, tChar},           {1, 0, sTris, -1, 0, tVector},
                          {2, 1, sArray, -1, 0, sArray},        {3, 0, sSize, 4, 0, tInt},
                          {3, 0, sData, 4, 0, tInt},            {1, 0, sReadable, 1, 0x4000, tBool},
                          {1, 0, sKeep, 1, 0, tBool}};
  std::string meta;
  meta += "2021.3.16f1";
  meta.push_back('\0');
  Le32(meta, 13);   // target platform
  meta.push_back(1);  // type tree present
  Le32(meta, 1);    // one type
  Le32(meta, classId);  // 43 Mesh, 28 Texture2D (same tree shape is enough here)
  meta.push_back(0);  // stripped
  meta += std::string("\xff\xff", 2);  // script type index -1
  meta += std::string(16, '\0');         // type hash
  Le32(meta, static_cast<uint32_t>(nodes.size()));
  Le32(meta, static_cast<uint32_t>(strings.size()));
  for (auto const& n : nodes) {
    meta.push_back(1);
    meta.push_back(0);  // version u16
    meta.push_back(static_cast<char>(n.level));
    meta.push_back(static_cast<char>(n.flags));
    Le32(meta, n.type);
    Le32(meta, n.name);
    Le32(meta, static_cast<uint32_t>(n.size));
    Le32(meta, 0);
    Le32(meta, n.meta);
    meta += std::string(8, '\0');
  }
  meta += strings;
  Le32(meta, 0);  // dependencies
  // Object body.
  std::string body;
  Le32(body, 3);
  body += "abc";
  body.push_back(0);  // align
  Le32(body, 2);
  Le32(body, 7);
  Le32(body, 9);
  size_t readableAt = body.size();
  body.push_back(static_cast<char>(readable));
  body += std::string(3, '\0');  // align
  body.push_back(0);             // m_KeepVertices
  // Object table (offsets patched below).
  size_t headerSize = 48;
  std::string objects;
  Le32(objects, 1);
  size_t objAt = headerSize + meta.size() + objects.size();
  std::string pad((4 - objAt % 4) % 4, '\0');
  objects += pad;
  objects += std::string("\x01\0\0\0\0\0\0\0", 8);  // path id 1
  objects += std::string(8, '\0');                         // byte start 0 (u64)
  Le32(objects, static_cast<uint32_t>(body.size()));
  Le32(objects, 0);  // type index
  Le32(objects, 0);  // script types
  Le32(objects, 0);  // externals
  std::string metadata = meta + objects;
  uint64_t dataOffset = (headerSize + metadata.size() + 15) / 16 * 16;
  uint64_t fileSize = dataOffset + body.size();
  std::string f;
  Be32(f, 0);
  Be32(f, 0);
  Be32(f, 22);
  Be32(f, 0);
  f.push_back(0);  // little endian
  f += std::string(3, '\0');
  Be32(f, static_cast<uint32_t>(metadata.size()));
  Be64(f, fileSize);
  Be64(f, dataOffset);
  Be64(f, 0);
  f += metadata;
  f.resize(dataOffset, '\0');
  f += body;
  return {f, dataOffset + readableAt};
}
}  // namespace

TEST(CpuReaderReadsObjectsThroughTypeTrees) {
  TempDir t;
  auto [file, flagAt] = SyntheticMeshFile(0);
  (void)flagAt;
  unity::Archive a;
  a.formatVersion = 7;
  a.unityVersion = "5.x.x";
  a.unityRevision = "2021.3.16f1";
  std::string resS(200 * 1024, 'r');
  for (size_t i = 0; i < resS.size(); i++) resS[i] = static_cast<char>(i * 7);
  a.nodes = {{0, file.size(), 4, "CAB-test"}, {file.size(), resS.size(), 0, "CAB-test.resS"}};
  a.data.assign(file.begin(), file.end());
  a.data.insert(a.data.end(), resS.begin(), resS.end());
  auto bytes = unity::WriteArchive(a);
  WriteText(t.path / "in.vivify", std::string(bytes.begin(), bytes.end()));
  unity::AssetFile f;
  std::string err;
  CHECK(f.Open(t.path / "in.vivify", err));
  CHECK(f.Platform() == 13 && f.HasTypeTrees());
  CHECK(f.ClassOf({0, 1}) == 43);
  auto v = f.Read({0, 1}, err);
  CHECK(v.has_value());
  if (v) {
    CHECK((*v)["m_Name"].Str() == "abc");
    CHECK((*v)["m_Tris"].size() == 2 && (*v)["m_Tris"].PrimAt(0) == 7 && (*v)["m_Tris"].PrimAt(1) == 9);
    CHECK((*v)["m_IsReadable"].kind == unity::Value::Kind::Bool && !(*v)["m_IsReadable"].Bool());
    CHECK((*v)["missing"].IsNull());
  }
  std::vector<std::string> only{"m_IsReadable"};
  auto part = f.Read({0, 1}, err, &only);
  CHECK(part && part->fields.size() == 1 && (*part)["m_Name"].IsNull());
  // Streamed resources across block boundaries.
  std::string out;
  CHECK(f.ReadResource("archive:/CAB-test/CAB-test.resS", 131000, 2000, out, err));
  CHECK(out == resS.substr(131000, 2000));
  CHECK(!f.ReadResource("archive:/CAB-test/CAB-test.resS", resS.size() - 10, 20, out, err));
  // A PPtr into Unity's built-in resources does not resolve.
  unity::Value pptr;
  pptr.kind = unity::Value::Kind::Object;
  unity::Value fileId, pathId;
  fileId.kind = unity::Value::Kind::Int;
  fileId.i = 1;
  pathId.kind = unity::Value::Kind::Int;
  pathId.i = 10202;
  pptr.fields = {{"m_FileID", fileId}, {"m_PathID", pathId}};
  CHECK(!f.Resolve({0, 1}, pptr));
  // Not a bundle.
  WriteText(t.path / "bad.vivify", "UnityFS\0nonsense");
  unity::AssetFile g;
  CHECK(!g.Open(t.path / "bad.vivify", err));
}

TEST(TextureFormatsDecode) {
  std::vector<uint8_t> rgba;
  std::string err;
  uint8_t argb[8] = {255, 10, 20, 30, 128, 1, 2, 3};  // ARGB32, 2x1
  CHECK(texdecode::DecodeUnityTexture(5, argb, sizeof argb, 2, 1, rgba, err));
  CHECK(rgba.size() == 8 && rgba[0] == 10 && rgba[1] == 20 && rgba[2] == 30 && rgba[3] == 255 && rgba[7] == 128);
  uint8_t rgb565[2] = {0x00, 0xF8};  // pure red
  CHECK(texdecode::DecodeUnityTexture(7, rgb565, 2, 1, 1, rgba, err) && rgba[0] == 255 && rgba[1] == 0 && rgba[2] == 0);
  std::vector<uint8_t> etc(8, 0);  // one ETC2 RGB block
  CHECK(texdecode::DecodeUnityTexture(45, etc.data(), etc.size(), 4, 4, rgba, err) && rgba.size() == 64);
  std::vector<uint8_t> astc(16, 0);  // one ASTC 4x4 block (void-extent-free zero block decodes)
  texdecode::DecodeUnityTexture(48, astc.data(), astc.size(), 4, 4, rgba, err);
  CHECK(!texdecode::DecodeUnityTexture(45, etc.data(), 4, 4, 4, rgba, err));  // too short
  CHECK(!texdecode::DecodeUnityTexture(999, etc.data(), etc.size(), 4, 4, rgba, err) && !err.empty());
}

TEST(MeshesMarkedReadableInBundleCopy) {
  TempDir t;
  auto [file, flagAt] = SyntheticMeshFile(0);
  unity::Archive a;
  a.formatVersion = 7;
  a.unityVersion = "5.x.x";
  a.unityRevision = "2021.3.16f1";
  std::string resS(300 * 1024, 'r');  // a second, non-serialized node spanning several blocks
  a.nodes = {{0, file.size(), 4, "CAB-test"}, {file.size(), resS.size(), 0, "CAB-test.resS"}};
  a.data.assign(file.begin(), file.end());
  a.data.insert(a.data.end(), resS.begin(), resS.end());
  auto bytes = unity::WriteArchive(a);
  WriteText(t.path / "in.vivify", std::string(bytes.begin(), bytes.end()));

  auto s = unity::MakeReadableCopy(t.path / "in.vivify", t.path / "out.vivify");
  CHECK(s.ok);
  CHECK(s.serializedFiles == 1);
  CHECK(s.meshes == 1 && s.meshesPatched == 1 && s.meshesWithoutTypeTree == 0);
  unity::Archive out;
  std::string err;
  CHECK(unity::ReadArchive(t.path / "out.vivify", out, err));
  CHECK(out.data.size() == a.data.size());
  CHECK(out.data[flagAt] == 1);
  // Exactly one byte changed; the source file is untouched.
  size_t diffs = 0;
  for (size_t i = 0; i < a.data.size(); i++) diffs += out.data[i] != a.data[i];
  CHECK(diffs == 1);
  CHECK(out.nodes.size() == 2 && out.nodes[1].path == "CAB-test.resS");
  unity::Archive original;
  CHECK(unity::ReadArchive(t.path / "in.vivify", original, err) && original.data[flagAt] == 0);
  // Already readable: nothing patched.
  auto [ready, at2] = SyntheticMeshFile(1);
  unity::Archive b = a;
  b.data.assign(ready.begin(), ready.end());
  b.nodes = {{0, ready.size(), 4, "CAB-x"}};
  auto r2 = unity::MarkMeshesReadable(b);
  CHECK(r2.meshes == 1 && r2.meshesAlreadyReadable == 1 && r2.meshesPatched == 0);
  // Texture2D flags are set too.
  auto [tex, texAt] = SyntheticMeshFile(0, 28);
  unity::Archive c = a;
  c.data.assign(tex.begin(), tex.end());
  c.nodes = {{0, tex.size(), 4, "CAB-t"}};
  auto r3 = unity::MarkMeshesReadable(c);
  CHECK(r3.textures == 1 && r3.texturesPatched == 1 && r3.meshes == 0 && c.data[texAt] == 1);
  // Streamed writer produces the same bytes as the in-memory one.
  CHECK(unity::WriteArchiveFile(c, t.path / "streamed.vivify", err));
  auto mem = unity::WriteArchive(c);
  CHECK(paths::ReadFileBounded(t.path / "streamed.vivify", 1 << 26, err) == std::string(mem.begin(), mem.end()));
  // The streamed copy is byte-identical to patching in memory and writing.
  {
    unity::Archive mem;
    CHECK(unity::ReadArchive(t.path / "in.vivify", mem, err));
    unity::MarkMeshesReadable(mem);
    auto expect = unity::WriteArchive(mem);
    float lastProgress = 0;
    unity::CopyOptions po;
    po.progress = [&](float f) { lastProgress = f; };
    CHECK(unity::MakeReadableCopy(t.path / "in.vivify", t.path / "streamed2.vivify", po).ok);
    CHECK(paths::ReadFileBounded(t.path / "streamed2.vivify", 1 << 26, err) == std::string(expect.begin(), expect.end()));
    CHECK(lastProgress == 1.0f);
    // Not enough memory: refused with a clear error, nothing written.
    unity::CopyOptions tiny;
    tiny.availableMemory = 1024;
    auto refused = unity::MakeReadableCopy(t.path / "in.vivify", t.path / "refused.vivify", tiny);
    CHECK(!refused.ok && refused.error.find("free memory") != std::string::npos);
    CHECK(!fs::exists(t.path / "refused.vivify") && !fs::exists(t.path / "refused.vivify.part"));
    CHECK(refused.memoryNeeded > 0 && refused.memoryNeeded < 2u * 1024 * 1024);  // serialized file + one block
  }
  // PC bundles are retargeted to Android (BuildTarget 13); others untouched.
  {
    auto [pcFile, pcFlag] = SyntheticMeshFile(0);
    // Target platform int sits right after the version string in the metadata.
    size_t at = 48 + std::string("2021.3.16f1").size() + 1;
    pcFile[at] = 19;  // StandaloneWindows64
    unity::Archive pc = a;
    pc.data.assign(pcFile.begin(), pcFile.end());
    pc.nodes = {{0, pcFile.size(), 4, "CAB-pc"}};
    auto pcBytes = unity::WriteArchive(pc);
    WriteText(t.path / "pc.vivify", std::string(pcBytes.begin(), pcBytes.end()));
    auto rs = unity::MakeReadableCopy(t.path / "pc.vivify", t.path / "pc.out");
    CHECK(rs.ok && rs.sourcePlatform == 19 && rs.retargeted == 1 && rs.meshesPatched == 1);
    unity::Archive back;
    CHECK(unity::ReadArchive(t.path / "pc.out", back, err) && back.data[at] == 13 && back.data[pcFlag] == 1);
    auto again = unity::MakeReadableCopy(t.path / "pc.out", t.path / "pc2.out");
    CHECK(again.sourcePlatform == 13 && again.retargeted == 0);
    auto onlyRetarget = unity::MakeReadableCopy(t.path / "pc.vivify", t.path / "pc3.out", {false, true});
    unity::Archive r3b;
    CHECK(onlyRetarget.ok && unity::ReadArchive(t.path / "pc3.out", r3b, err) && r3b.data[at] == 13 && r3b.data[pcFlag] == 0);
    CHECK(unity::BuildTargetName(19) == "StandaloneWindows64");
  }
  // Not a bundle / truncated.
  WriteText(t.path / "junk.vivify", "UnityFS\0garbage");
  CHECK(!unity::MakeReadableCopy(t.path / "junk.vivify", t.path / "junk.out").ok);
  CHECK(!fs::exists(t.path / "junk.out"));
  WriteText(t.path / "short.vivify", std::string(bytes.begin(), bytes.begin() + bytes.size() / 2));
  CHECK(!unity::MakeReadableCopy(t.path / "short.vivify", t.path / "short.out").ok);
}

TEST(PngEncoderAndDownscale) {
  std::string px(3 * 2 * 4, '\0');
  for (size_t i = 0; i < px.size(); i++) px[i] = static_cast<char>(i * 9);
  std::string png = png::EncodeRgba(3, 2, reinterpret_cast<uint8_t const*>(px.data()));
  CHECK(png.compare(0, 8, std::string("\x89PNG\r\n\x1a\n", 8)) == 0);
  CHECK(png.find("IHDR") == 12 && png.find("IEND") != std::string::npos);
  CHECK(png == png::EncodeRgba(3, 2, reinterpret_cast<uint8_t const*>(px.data())));  // deterministic
  std::string big(4 * 4 * 4, '\0');
  for (size_t i = 0; i < 16; i++) big[i * 4] = static_cast<char>(i < 8 ? 0 : 200);  // top half 0, bottom 200
  uint32_t w = 0, h = 0;
  std::string small;
  CHECK(png::Downscale(4, 4, reinterpret_cast<uint8_t const*>(big.data()), 2, w, h, small));
  CHECK(w == 2 && h == 2 && small.size() == 16);
  CHECK(static_cast<uint8_t>(small[0]) == 0 && static_cast<uint8_t>(small[8]) == 200);
  CHECK(!png::Downscale(4, 4, reinterpret_cast<uint8_t const*>(big.data()), 4, w, h, small));
}

// --------------------------------------------------------------------------- 0.1.0 colours
TEST(MapColorSchemes) {
  TempDir t;
  fs::path map = t.path / "m";
  WriteText(map / "Info.dat", R"({"_songName":"C","_customData":{"_assetBundle":{"_android2021":1}},
    "_colorSchemes":[{"colorScheme":{"saberAColor":{"r":1,"g":0,"b":0,"a":1},"saberBColor":{"r":0,"g":0,"b":1,"a":1}}}],
    "_difficultyBeatmapSets":[{"_difficultyBeatmaps":[
      {"_difficulty":"Expert","_beatmapFilename":"E.dat","_beatmapColorSchemeIdx":0},
      {"_difficulty":"ExpertPlus","_beatmapFilename":"EP.dat","_customData":{"_colorLeft":{"r":0,"g":1,"b":0}}}]}]})");
  WriteText(map / "E.dat", "{}");
  WriteText(map / "EP.dat", "{}");
  index::Options o;
  auto e = index::IndexMapFolder(map, o);
  CHECK(e.colorSchemes.size() == 2);
  CHECK(e.colorSchemes[0].left && ToHex(*e.colorSchemes[0].left) == "#ff0000ff");
  CHECK(e.colorSchemes[0].source.find("Info.dat") == 0);
  CHECK(e.colorSchemes[1].left && ToHex(*e.colorSchemes[1].left) == "#00ff00ff" && !e.colorSchemes[1].right);
  // v4 hex schemes
  fs::path v4 = t.path / "v4";
  WriteText(v4 / "Info.dat", R"({"version":"4.0.0","song":{"title":"V"},"customData":{"assetBundle":{"android2021":1}},
    "colorSchemes":[{"saberAColor":"FF8000FF","saberBColor":"#0080ff"}],
    "difficultyBeatmaps":[{"difficulty":"Hard","beatmapDataFilename":"H.dat","beatmapColorSchemeIdx":0}]})");
  WriteText(v4 / "H.dat", "{}");
  auto e4 = index::IndexMapFolder(v4, o);
  CHECK(e4.colorSchemes.size() == 1 && ToHex(*e4.colorSchemes[0].right) == "#0080ffff");
  CHECK(ParseHexColor("zz") == std::nullopt);
}

// --------------------------------------------------------------------------- 0.1.0 materials
TEST(MaterialMapping) {
  MaterialInfo lit;
  lit.name = "Metal";
  lit.shader = "Standard";
  lit.colors["_Color"] = Color{1, 1, 1, 1};
  lit.floats = {{"_Metallic", 0.8f}, {"_Glossiness", 0.75f}, {"_Cull", 2}};
  lit.textures.push_back({"_MainTex", "albedo", "png", false, 2, 2, 0.5f, 0});
  lit.textures.push_back({"_BumpMap", "normal", "png", false});
  lit.textures.push_back({"_EmissionMap", "glow", "png", false});
  lit.textures.push_back({"_DetailMask", "detail", "png", false});
  Report r;
  auto m = materials::Map(lit, r, "Metal");
  CHECK(m.category == materials::Category::Lit && m.followsSaberColor);
  CHECK(std::fabs(m.metallic - 0.8f) < 1e-6 && std::fabs(m.roughness - 0.25f) < 1e-6);
  CHECK(m.cullMode == 2 && m.opaque && m.depthWrite);
  CHECK(m.main && m.main->name == "albedo" && m.normal && m.glow && !m.metallicMap);
  CHECK(m.tiling[0] == 2 && m.tiling[2] == 0.5f);
  bool detailSkipped = false;
  for (auto const& p : r.properties) detailSkipped |= p.property == "Metal: texture _DetailMask" && p.status == PropertyStatus::Skipped;
  CHECK(detailSkipped);

  MaterialInfo glass;
  glass.name = "Glass";
  glass.shader = "Custom/Glass";
  glass.renderQueue = 3000;
  glass.colors["_TintColor"] = Color{0.2f, 0.4f, 1, 0.5f};
  glass.floats = {{"_SrcBlend", 5}, {"_DstBlend", 10}, {"_ZWrite", 0}, {"_ScrollX", 0.25f}};
  Report r2;
  auto g = materials::Map(glass, r2, "Glass");
  CHECK(g.category == materials::Category::Transparent && !g.followsSaberColor);
  CHECK(ToHex(g.fixedColor) == "#3366ff80" && !g.opaque && !g.depthWrite && g.renderQueue == 3000);
  CHECK(std::fabs(g.opacity - 0.5f) < 1e-6 && g.uvScroll[0] == 0.25f);
  CHECK(materials::TrailBlending(glass) == 1);
  MaterialInfo add;
  add.floats = {{"_SrcBlend", 1}, {"_DstBlend", 1}};
  CHECK(materials::TrailBlending(add) == 0);

  json::Value module = reesabers::CustomModelModule("Glass", "x.glb");
  reesabers::ApplyMaterial(module, g, {"t.png", "", "", ""});
  auto const* cfg = module.Find("Config");
  CHECK(cfg->Find("ForceColorOverride")->AsBool());
  CHECK(cfg->Find("MaterialSettings")->Find("opaque")->AsBool() == false);
  CHECK(cfg->Find("TexturesSettings")->GetString("mainTextureId") == std::string("t.png"));
  CHECK(cfg->Find("TexturesSettings")->GetString("normalMapTextureId") == std::string("None"));
  json::Value saber = reesabers::CustomModelModule("Metal", "y.glb");
  reesabers::ApplyMaterial(saber, m, {});
  CHECK(!saber.Find("Config")->Find("ForceColorOverride")->AsBool());
  // Game colour: as ReeSabers' own exports (unforced, source 0).
  CHECK(saber.Find("Config")->Find("ColorOverride")->GetNumber("colorSource") == 0.0);
}

// --------------------------------------------------------------------------- 0.1.0 animation
namespace {
std::array<float, 4> AxisQuat(float ax, float ay, float az, float deg) {
  float h = deg * 3.14159265f / 360.0f;
  return {ax * std::sin(h), ay * std::sin(h), az * std::sin(h), std::cos(h)};
}

AnimationClipInfo SpinClip(int node, float degPerSec, float length = 2.0f) {
  AnimationClipInfo c;
  c.name = "spin";
  c.length = length;
  c.looping = true;
  NodeTrack t;
  t.node = node;
  for (int i = 0; i <= 60; i++) {
    float time = length * i / 60.0f;
    c.times.push_back(time);
    t.position.push_back({0, 0, 0.5f});
    t.rotation.push_back(AxisQuat(0, 0, 1, degPerSec * time));
    t.scale.push_back({1, 1, 1});
  }
  c.nodes.push_back(t);
  return c;
}

HandSource AnimatedHand() {
  HandSource h = Hand("assets/anim.prefab");
  h.nodes = {{"", -1}, {"Ring", 0}, {"Blade", 0}};
  h.parts[0].node = 1;  // the cube spins
  MeshPart blade;
  blade.name = "Blade";
  blade.mesh = Quad();
  blade.materialIndices = {0};
  blade.node = 2;
  h.parts.push_back(blade);
  return h;
}
}  // namespace

TEST(AnimationSpinFit) {
  HandSource h = AnimatedHand();
  h.clips.push_back(SpinClip(1, 90.0f));
  Report r;
  auto plan = animation::Analyze(h, r, "s");
  CHECK(plan.spins.size() == 1 && plan.converted == 1 && plan.unsupported == 0);
  CHECK(std::fabs(plan.spins[0].degreesPerSec.z - 90.0f) < 0.5f && std::fabs(plan.spins[0].degreesPerSec.x) < 0.01f);
  CHECK(plan.spins[0].pivot.z == 0.5f);
  CHECK(plan.SpinFor(h, 1) == &plan.spins[0] && plan.SpinFor(h, 2) == nullptr);

  // Wobble (speed changes) and movement: unsupported, not faked.
  HandSource w = AnimatedHand();
  AnimationClipInfo wob = SpinClip(1, 90.0f);
  for (size_t i = 0; i < wob.times.size(); i++)
    wob.nodes[0].rotation[i] = AxisQuat(0, 0, 1, 30.0f * std::sin(wob.times[i] * 3.0f));
  wob.nodes[0].position[5] = {0.1f, 0, 0.5f};
  w.clips.push_back(wob);
  Report r2;
  auto p2 = animation::Analyze(w, r2, "s");
  CHECK(p2.spins.empty() && p2.unsupported == 1);
}

TEST(AnimationLoopsAndScroll) {
  HandSource h = AnimatedHand();
  AnimationClipInfo c;
  c.name = "pulse";
  c.length = 1.0f;
  c.looping = true;
  NodeTrack t;
  t.node = 2;
  MaterialTrack col{2, "_Color", {}}, st{2, "_MainTex_ST", {}}, other{2, "_Cutoff", {}};
  for (int i = 0; i <= 20; i++) {
    float time = i / 20.0f;
    c.times.push_back(time);
    float sc = 1.0f + 0.5f * std::sin(time * 6.2831853f);
    t.position.push_back({0, 0, 0});
    t.rotation.push_back({0, 0, 0, 1});
    t.scale.push_back({sc, sc, sc});
    col.values.push_back({1, time, 0, 1});
    st.values.push_back({1, 1, 0.5f * time, 0});
    other.values.push_back({time, 0, 0, 0});
  }
  c.nodes.push_back(t);
  c.materials = {col, st, other};
  h.clips.push_back(c);
  Report r;
  auto plan = animation::Analyze(h, r, "s");
  CHECK(plan.loops.size() == 2 && plan.scrolls.size() == 1 && plan.unsupported == 1);
  CHECK(std::fabs(plan.scrolls[0].u - 0.5f) < 1e-4f && std::fabs(plan.scrolls[0].v) < 1e-6f);
  CHECK(plan.loops[0].kind == animation::Loop::Kind::Scale && plan.loops[0].curve.size() >= 2);
  CHECK(plan.loops[1].kind == animation::Loop::Kind::Color);

  index::MapEntry map;
  map.folderName = "f";
  SaberSource s;
  s.right = h;
  auto res = Convert(map, s, Unturned());
  CHECK(res.status == ConversionStatus::PartialSuccess);  // _Cutoff could not be converted
  auto const& mods = res.packages.at(0).preset.Find("Roots")->AsArray()[0].Find("Modules")->AsArray();
  bool driver = false, scroll = false;
  for (auto const& m : mods) {
    auto const* ms = m.Find("Config")->Find("MaterialSettings");
    if (ms && ms->Find("maskSettings")->Find("drivers")->AsArray()[0].GetNumber("valueType") == 9.0) driver = true;
    auto const* ts = m.Find("Config")->Find("TexturesSettings");
    if (ts && ts->Find("uvScroll")->GetNumber("x") == 0.5) scroll = true;
  }
  CHECK(driver && scroll);
  CHECK(res.metrics.animationTracks == 4u && res.metrics.animationsConverted == 3u);
}

TEST(SaberTurnedAsAWhole) {
  index::MapEntry map;
  map.folderName = "f";
  map.songName = "Turn";
  SaberSource s;
  s.right = AnimatedHand();
  auto r = Convert(map, s, {});
  CHECK(r.status == ConversionStatus::Success && r.validations.at(0).ok);
  auto const& mods = r.packages[0].preset.Find("Roots")->AsArray()[0].Find("Modules")->AsArray();
  CHECK(mods.size() == 1 && mods[0].GetString("ModuleId") == std::string("reezonate.empty"));
  CHECK(mods[0].Find("Config")->Find("LocalTransform")->Find("Rotation")->GetNumber("x") == 180.0);
  CHECK(!mods[0].Find("Children")->AsArray().empty());
}

TEST(SpinGroupsInPackage) {
  index::MapEntry map;
  map.folderName = "f";
  map.songName = "Spin";
  SaberSource s;
  s.right = AnimatedHand();
  s.right->clips.push_back(SpinClip(1, -45.0f));
  auto r = Convert(map, s, Unturned());
  CHECK(r.status == ConversionStatus::Success);
  CHECK(r.validations.at(0).ok && r.validations[0].groups == 1 && r.validations[0].models == 2);
  auto const& mods = r.packages[0].preset.Find("Roots")->AsArray()[0].Find("Modules")->AsArray();
  json::Value const* group = nullptr;
  for (auto const& m : mods)
    if (m.GetString("ModuleId") == std::string("reezonate.empty")) group = &m;
  CHECK(group != nullptr);
  CHECK(std::fabs(group->Find("Config")->Find("RotationSpeed")->GetNumber("z").value() + 45.0) < 0.5);
  CHECK(group->Find("Config")->Find("LocalTransform")->Find("Position")->GetNumber("z") == 0.5);
  CHECK(group->Find("Children")->AsArray().size() == 1);
  // Geometry inside the group is relative to the pivot: cube z 0..1 -> -0.5..0.5.
  std::string modelId = group->Find("Children")->AsArray()[0].Find("Config")->Find("MeshSettings")->GetString("modelId").value();
  std::string err;
  auto files = zip::ReadStored(r.packages[0].bytes, err);
  auto glbBytes = files->at("geometry/" + modelId);
  auto jsonLen = static_cast<uint32_t>(static_cast<unsigned char>(glbBytes[12])) | (static_cast<unsigned char>(glbBytes[13]) << 8);
  auto doc = json::Parse(glbBytes.substr(20, jsonLen));
  auto const& acc = doc.value->Find("accessors")->AsArray()[0];
  CHECK(std::fabs(acc.Find("min")->AsArray()[2].AsNumber() + 0.5) < 1e-6 && std::fabs(acc.Find("max")->AsArray()[2].AsNumber() - 0.5) < 1e-6);
  // Validator: a broken group is rejected.
  auto bad = reesabers::NewPackage("P", "P", "d");
  json::Value grp = reesabers::GroupModule("g", {}, {0, 10, 0}, {reesabers::CustomModelModule("m", "missing.glb")});
  reesabers::AddModule(bad, grp);
  bad.Finish();
  CHECK(reesabers::Validate(bad.bytes).error.find("missing") != std::string::npos);
  // Colours recorded for export.
  CHECK(r.colors.Find("materials")->AsArray().size() == 1);
  CHECK(r.preview.at(0).submeshColors.size() == r.preview[0].mesh.submeshes.size());
}

TEST(SaberSource010RoundTrip) {
  SaberSource s;
  s.mapFolderName = "f";
  s.right = AnimatedHand();
  s.right->clips.push_back(SpinClip(1, 30.0f));
  s.right->materials[0].floats["_Metallic"] = 0.5f;
  s.right->materials[0].vectors["_ScrollSpeed"] = {0.1f, 0.2f, 0, 0};
  s.right->materials[0].textures.push_back({"_BumpMap", "n", "pngbytes", true, 2, 3, 4, 5});
  s.right->materials[0].keywords = {"_EMISSION"};
  std::string err;
  auto back = SaberSource::FromJson(s.ToJson(), err);
  CHECK(back.has_value());
  CHECK(back->right->nodes.size() == 3 && back->right->parts[1].node == 2);
  CHECK(back->right->clips.size() == 1 && back->right->clips[0].nodes[0].rotation.size() == 61);
  CHECK(back->right->materials[0].Float("_Metallic") == 0.5f);
  CHECK(back->right->materials[0].Texture("_BumpMap")->png == "pngbytes");
  CHECK(back->right->materials[0].Texture("_BumpMap")->offsetY == 5);
  index::MapEntry map;
  map.folderName = "f";
  CHECK(json::Write(Convert(map, s, {}).ToParityJson()) == json::Write(Convert(map, *back, {}).ToParityJson()));
}

TEST(TrailTextureChecks) {
  // No alpha: alpha comes from brightness.
  std::string noAlpha;
  for (int i = 0; i < 16; i++) noAlpha += std::string{char(200), char(100), char(50), char(0)};
  CHECK(png::PrepareTrailTexture(noAlpha) == png::TrailTextureFix::AlphaFromBrightness);
  CHECK(static_cast<uint8_t>(noAlpha[3]) == 200);
  // Black, or transparent and dark: would hide the trail.
  std::string black(64, '\0');
  CHECK(png::PrepareTrailTexture(black) == png::TrailTextureFix::Invisible);
  // Fully opaque (made for additive blending): black becomes transparent.
  std::string opaque;
  for (int i = 0; i < 16; i++) opaque += std::string{char(i < 8 ? 0 : 255), char(i < 8 ? 0 : 255), char(i < 8 ? 0 : 255), char(255)};
  CHECK(png::PrepareTrailTexture(opaque) == png::TrailTextureFix::AlphaFromBrightness);
  CHECK(opaque[3] == 0 && static_cast<uint8_t>(opaque[63]) == 255);
  // Real alpha is kept.
  std::string fine;
  for (int i = 0; i < 16; i++) fine += std::string{char(255), char(255), char(255), char(i * 16)};
  CHECK(png::PrepareTrailTexture(fine) == png::TrailTextureFix::Unchanged);
  // Re-laid for ReeSabers: 2 wide x 1 high [A B] becomes 1 wide x 2 high [B; A].
  std::string two = std::string{1, 1, 1, 1} + std::string{2, 2, 2, 2};
  uint32_t w = 2, h = 1;
  png::RelayTrailForReeSabers(two, w, h);
  CHECK(w == 1 && h == 2 && two[0] == 2 && two[4] == 1);
  CHECK((png::AlphaAsGrey(std::string{9, 8, 7, 6}) == std::string{6, 6, 6, 6}));

  // A texture left out with a note is reported as skipped, and the trail still converts.
  TrailSource t = Trail();
  t.material->mainTextureName = "dark";
  t.material->textures.push_back({"_TrailTex", "dark", "", false, 1, 1, 0, 0,
                                  "it is transparent or black, which would hide the trail in ReeSabers"});
  Report r;
  auto pkg = reesabers::NewPackage("P", "P", "d");
  auto conv = reesabers::ConvertTrail(t, r, "t", &pkg);
  bool skipped = false;
  for (auto const& p : r.properties)
    skipped |= p.property == "trail texture" && p.status == PropertyStatus::Skipped && p.detail.find("hide") != std::string::npos;
  CHECK(skipped && pkg.textures.empty());
  // Trail textures turned off.
  TrailSource lit = Trail();
  lit.material->mainTextureName = "g";
  lit.material->mainTexturePng = kPng;
  Report r2;
  auto pkg2 = reesabers::NewPackage("P", "P", "d");
  reesabers::ConvertTrail(lit, r2, "t", &pkg2, false);
  CHECK(pkg2.textures.empty());
  // Real exports carry four driver slots on a trail.
  CHECK(conv.module.Find("Config")->Find("MaterialSettings")->Find("maskSettings")->Find("drivers")->AsArray().size() == 4);
}

TEST(IncrementalIndexAndCache) {
  TempDir t;
  fs::path root = t.path / "levels";
  auto addMap = [&](std::string const& name, bool saber) {
    fs::path m = root / name;
    std::string info = kInfoV2;
    info.insert(info.find('{') + 1, R"("_coverImageFilename":"cover.jpg",)");
    WriteText(m / "Info.dat", info);
    WriteText(m / "ExpertPlus.dat", saber ? kDiffV3 : std::string("{}"));
    WriteText(m / "bundleAndroid2021.vivify", "UnityFS");
  };
  addMap("a", true);
  addMap("b", false);
  WriteText(root / "plain" / "Info.dat", R"({"_songName":"Plain"})");
  index::Options o;
  o.roots = {root};
  auto first = index::IndexAll(o);
  CHECK(first.indexed == 3 && first.reused == 0 && first.maps.size() == 2);
  CHECK(first.maps[0].coverFile == "cover.jpg");
  CHECK(first.maps[0].HasCustomSaber() != first.maps[1].HasCustomSaber());
  // Nothing changed: nothing is read again, results are identical.
  auto cacheText = json::Write(first.cache);
  auto cache = json::Parse(cacheText).value;
  o.cache = &*cache;
  auto second = index::IndexAll(o);
  CHECK(second.indexed == 0 && second.reused == 3 && second.maps.size() == 2);
  for (size_t i = 0; i < 2; i++)
    CHECK(json::Write(second.maps[i].ToCacheJson()) == json::Write(first.maps[i].ToCacheJson()));
  // A new map: only that folder is read.
  addMap("c", true);
  auto third = index::IndexAll(o);
  CHECK(third.indexed == 1 && third.reused == 3 && third.maps.size() == 3);
}

TEST(PreviewRenderer) {
  index::MapEntry map;
  map.folderName = "f";
  SaberSource s;
  s.right = Hand("assets/r.prefab");
  auto r = Convert(map, s, {});
  render::View v;
  v.size = 64;
  auto img = render::Draw(r.preview, v);
  CHECK(img.size() == 64u * 64u * 4u);
  size_t opaque = 0;
  for (size_t i = 3; i < img.size(); i += 4) opaque += img[i] == 255;
  CHECK(opaque > 50 && opaque < 64u * 64u);  // something drawn, background left clear
  v.yawDegrees = 90;
  CHECK(render::Draw(r.preview, v).size() == img.size());
  CHECK(render::Draw({}, v).size() == img.size());  // nothing to draw: empty image, no crash
}

namespace {
// A zip entry compressed with raw deflate, as `zip` and mod managers write them.
std::string DeflateZip(std::vector<std::pair<std::string, std::string>> const& entries) {
  auto u16 = [](std::string& s, uint32_t v) { s.push_back(char(v & 255)); s.push_back(char((v >> 8) & 255)); };
  auto u32 = [&](std::string& s, uint32_t v) { u16(s, v & 0xFFFF); u16(s, v >> 16); };
  std::string out, cd;
  for (auto const& [name, data] : entries) {
    std::string comp(compressBound(static_cast<uLong>(data.size())) + 64, '\0');
    z_stream zs{};
    deflateInit2(&zs, 9, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY);
    zs.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(data.data()));
    zs.avail_in = static_cast<uInt>(data.size());
    zs.next_out = reinterpret_cast<Bytef*>(comp.data());
    zs.avail_out = static_cast<uInt>(comp.size());
    deflate(&zs, Z_FINISH);
    comp.resize(zs.total_out);
    deflateEnd(&zs);
    uint32_t crc = hash::Crc32(data), off = static_cast<uint32_t>(out.size());
    u32(out, 0x04034b50); u16(out, 20); u16(out, 0); u16(out, 8); u16(out, 0); u16(out, 0);
    u32(out, crc); u32(out, comp.size()); u32(out, data.size()); u16(out, name.size()); u16(out, 0);
    out += name + comp;
    u32(cd, 0x02014b50); u16(cd, 20); u16(cd, 20); u16(cd, 0); u16(cd, 8); u16(cd, 0); u16(cd, 0);
    u32(cd, crc); u32(cd, comp.size()); u32(cd, data.size()); u16(cd, name.size());
    u16(cd, 0); u16(cd, 0); u16(cd, 0); u16(cd, 0); u32(cd, 0); u32(cd, off);
    cd += name;
  }
  uint32_t at = static_cast<uint32_t>(out.size());
  out += cd;
  u32(out, 0x06054b50); u16(out, 0); u16(out, 0); u16(out, entries.size()); u16(out, entries.size());
  u32(out, cd.size()); u32(out, at); u16(out, 0);
  return out;
}
}  // namespace

TEST(NightlyUpdateLogic) {
  std::string err;
  auto doc = json::Parse(R"({"format":"vtr-nightly/1","version":"0.1.0","commit":"abcdef1234","builtAt":200,
    "qmod":"VTR.qmod","sha256":")" + std::string(64, 'a') + R"(","gameVersion":"1.40.8"})");
  auto n = update::ParseNightlyInfo(*doc.value, err);
  CHECK(n.has_value());
  CHECK(update::ShouldInstall(*n, {"1111111", 100}));
  CHECK(!update::ShouldInstall(*n, {"abcdef1234", 100}));  // same commit
  CHECK(!update::ShouldInstall(*n, {"1111111", 300}));     // running build is newer
  CHECK(!update::ShouldInstall(*n, {"", 0}));              // local build
  CHECK(!update::ParseNightlyInfo(*json::Parse(R"({"format":"vtr-nightly/1"})").value, err));

  CHECK(update::SatisfiesRange("6.4.3", "^6.4.2") && !update::SatisfiesRange("7.0.0", "^6.4.2"));
  CHECK(update::SatisfiesRange("0.18.5", "^0.18.4") && !update::SatisfiesRange("0.19.0", "^0.18.4"));
  CHECK(update::SatisfiesRange("1.0.0", ">=0.9.0") && update::SatisfiesRange("x", "*"));
  CHECK(!update::SatisfiesRange("0.18.3", "^0.18.4"));

  std::string modJson = R"({"id":"vtr","version":"0.1.0","packageVersion":"1.40.8_7379",
    "dependencies":[{"id":"bsml","version":"^0.4.55"}],"lateModFiles":["libvtr.so"]})";
  std::string elf = std::string("\x7f" "ELF", 4) + std::string(200, 'x');
  auto good = update::InspectQmod(DeflateZip({{"mod.json", modJson}, {"libvtr.so", elf}}), "vtr", "1.40.8");
  CHECK(good.ok && good.libraryName == "libvtr.so" && good.libraryBytes == elf && good.dependencies.size() == 1);
  CHECK(!update::InspectQmod(DeflateZip({{"mod.json", modJson}, {"libvtr.so", elf}}), "vtr", "1.45.3").ok);
  CHECK(!update::InspectQmod(DeflateZip({{"mod.json", modJson}, {"libvtr.so", elf}}), "vivify", "1.40.8").ok);
  CHECK(!update::InspectQmod(DeflateZip({{"mod.json", modJson}}), "vtr", "1.40.8").ok);
  CHECK(!update::InspectQmod(DeflateZip({{"mod.json", modJson}, {"libvtr.so", "not elf"}}), "vtr", "1.40.8").ok);
  CHECK(!update::InspectQmod("garbage", "vtr", "1.40.8").ok);
  // A real stored zip still reads, and ReadStored still refuses deflate.
  CHECK(!zip::ReadStored(DeflateZip({{"a", "hello hello hello"}}), err));
  CHECK(zip::ReadAny(DeflateZip({{"a", "hello hello hello"}}), err)->at("a") == "hello hello hello");
}

int main() {
  for (auto const& [name, fn] : Registry()) {
    int before = gFailures;
    fn();
    std::printf("%s %s\n", gFailures == before ? "[ OK ]" : "[FAIL]", name);
  }
  std::printf("\n%d checks, %d failures\n", gChecks, gFailures);
  return gFailures == 0 ? 0 : 1;
}

TEST(NoteAssignmentsParsed) {
  auto doc = json::Parse(R"({"customData":{"customEvents":[
    {"b":4,"t":"AssignObjectPrefab","d":{"colorNotes":{"track":"t1","asset":"assets/a2.prefab"}}},
    {"b":0,"t":"AssignObjectPrefab","d":{"colorNotes":{"asset":"assets/arrow.prefab","anyDirectionAsset":"assets/dot.prefab",
       "debrisAsset":"assets/debris.prefab"},"burstSliders":{"asset":"assets/head.prefab"},
       "burstSliderElements":{"asset":"assets/link.prefab"},"bombNotes":{"asset":"assets/bomb.prefab"}}}]}})");
  CHECK(doc.value.has_value());
  index::MapEntry e;
  index::CollectNoteAssignments(*doc.value, "Expert.dat", e.notes);
  CHECK(e.notes.size() == 6);
  CHECK(e.HasCustomNotes());
  std::stable_sort(e.notes.begin(), e.notes.end(), [](auto const& a, auto const& b) { return a.beat < b.beat; });
  auto arrow = e.PrimaryNote(index::NoteKind::Arrow);
  CHECK(arrow && arrow->asset == "assets/arrow.prefab" && arrow->debrisAsset == "assets/debris.prefab");
  CHECK(e.PrimaryNote(index::NoteKind::Bomb)->asset == "assets/bomb.prefab");
  // Round trip through the index cache.
  auto back = index::MapEntry::FromCacheJson(e.ToCacheJson());
  CHECK(back && back->notes.size() == 6 && back->PrimaryNote(index::NoteKind::ChainLink)->asset == "assets/link.prefab");
}

TEST(NotesBecomeReeSabersNoteAndBombPresets) {
  index::MapEntry map;
  map.folderName = "f";
  map.songName = "Notes";
  NotesSource s;
  auto add = [&](index::NoteKind k, std::string const& asset) {
    NotePartSource p;
    p.assignment.kind = k;
    p.assignment.asset = asset;
    p.prefab = Hand(asset);
    s.parts.push_back(std::move(p));
  };
  add(index::NoteKind::Arrow, "assets/arrow.prefab");
  add(index::NoteKind::ChainLink, "assets/link.prefab");
  add(index::NoteKind::Bomb, "assets/bomb.prefab");
  auto r = ConvertNotes(map, s, {});
  CHECK(r.status == ConversionStatus::Success);
  CHECK(r.packages.size() == 2 && r.validations.size() == 2 && r.validations[0].ok && r.validations[1].ok);
  auto const& notes = r.packages[0].preset;
  CHECK(notes.Find("RootSettings")->GetNumber("Type") == 7.0);
  std::set<int> types;
  for (auto const& root : notes.Find("Roots")->AsArray()) types.insert(static_cast<int>(root.GetNumber("Type").value()));
  // Body (kept, empty), arrow + dot (no dot prefab: Vivify shows the arrow one), chain link + tail.
  CHECK((types == std::set<int>{7, 8, 9, 11, 13}));
  CHECK(r.packages[1].preset.Find("RootSettings")->GetNumber("Type") == 12.0);
  // Note parts follow the game (note) colour the way ReeSabers' exports do: no forced source.
  std::string text = json::Write(notes);
  for (char const* bad : {"\"colorSource\":1", "\"colorSource\": 1", "\"colorSource\":2", "\"colorSource\": 2"})
    CHECK(text.find(bad) == std::string::npos);
  // Nothing to convert.
  CHECK(ConvertNotes(map, NotesSource{}, {}).status == ConversionStatus::Failed);
  // The validator refuses a saber root inside a notes preset.
  auto bad = reesabers::NewPackage("P", "P", "d", reesabers::kRootNotes);
  reesabers::AddModule(bad, reesabers::kRootSaber, reesabers::GroupModule("g", {}, {}, {}));
  bad.Finish();
  CHECK(reesabers::Validate(bad.bytes).error.find("does not belong") != std::string::npos);
}

TEST(TrailTextureTurnsAndNoteOutlines) {
  // 2 wide x 1 high [A B]: one CCW turn gives 1 wide x 2 high [B; A]; four turns are the identity.
  std::string img = std::string{1, 1, 1, 1} + std::string{2, 2, 2, 2};
  uint32_t w = 2, h = 1;
  png::RotateCcw(img, w, h, 1);
  CHECK(w == 1 && h == 2 && img[0] == 2 && img[4] == 1);
  png::RotateCcw(img, w, h, 3);
  CHECK(w == 2 && h == 1 && img[0] == 1 && img[4] == 2);
  // A shader outline becomes an inflated back-face copy, capped to the model's size.
  MaterialInfo m;
  m.name = "Outlined";
  m.shader = "Custom/Unlit Outline";
  m.colors["_Color"] = Color{1, 1, 1, 1};
  m.colors["_OutlineColor"] = Color{1, 1, 1, 1};
  m.floats["_OutlineThickness"] = 0.125f;
  Report r;
  auto mapping = materials::Map(m, r, "m");
  CHECK(mapping.outlineColor.has_value() && mapping.outlineWidth == 0.125f);
  auto o = reesabers::OutlineModule("o", "x.glb", *mapping.outlineColor, mapping.outlineWidth, 0.5f);
  auto const* cfg = o.Find("Config");
  CHECK(std::fabs(cfg->Find("MeshSettings")->GetNumber("inflate").value() - 10.0) < 1e-3);
  CHECK(cfg->Find("MaterialSettings")->GetNumber("cullMode") == 1.0);
  CHECK(cfg->Find("ForceColorOverride")->AsBool());
}

TEST(TextureMirror) {
  // 2x2: [A B; C D] -> X: [B A; D C], Y: [C D; A B].
  auto img = [] { return std::string{1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4}; };
  std::string x = img();
  png::Mirror(x, 2, 2, true, false);
  CHECK(x[0] == 2 && x[4] == 1 && x[8] == 4 && x[12] == 3);
  std::string y = img();
  png::Mirror(y, 2, 2, false, true);
  CHECK(y[0] == 3 && y[4] == 4 && y[8] == 1 && y[12] == 2);
  std::string both = img();
  png::Mirror(both, 2, 2, true, true);
  CHECK(both[0] == 4 && both[12] == 1);
}

TEST(PreviewRendererSurvivesBadMeshes) {
  PreviewModel m;
  m.mesh.positions = {0, 0, 0, 1, 0, 0, 0, 0, 1, std::nanf(""), 0, 0};  // faces the preview camera
  m.mesh.submeshes = {{0, 1, 2, 0, 1, 99, 0, 1, 3}};  // a good triangle, an out-of-range index, a NaN vertex
  render::View view;
  view.size = 32;
  auto img = render::Draw({m}, view);
  CHECK(img.size() == 32u * 32u * 4u);
  bool drew = false;
  for (size_t i = 3; i < img.size(); i += 4) drew |= img[i] != 0;
  CHECK(drew);
}
