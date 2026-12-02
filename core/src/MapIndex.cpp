#include "vtr/MapIndex.hpp"

#include <algorithm>
#include <cctype>
#include <set>

#include "vtr/Paths.hpp"

namespace fs = std::filesystem;

namespace vtr::index {

namespace {

std::string Lower(std::string_view s) {
  std::string out(s);
  for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return out;
}

// Vivify normalises asset keys/enums by lower-casing; it also accepts the v2
// underscore-prefixed member spelling. Look up "key" or "_key".
json::Value const* Member(json::Value const& obj, std::string_view key) {
  if (auto const* v = obj.Find(key)) return v;
  std::string underscored = "_" + std::string(key);
  return obj.Find(underscored);
}

std::optional<std::string> MemberString(json::Value const& obj, std::string_view key) {
  auto const* v = Member(obj, key);
  if (v == nullptr || !v->IsString()) return std::nullopt;
  return v->AsString();
}

std::optional<float> MemberFloat(json::Value const& obj, std::string_view key) {
  auto const* v = Member(obj, key);
  if (v == nullptr || !v->IsNumber()) return std::nullopt;
  return static_cast<float>(v->AsNumber());
}

std::optional<Vec3> MemberVec3(json::Value const& obj, std::string_view key) {
  auto const* v = Member(obj, key);
  if (v == nullptr || !v->IsArray() || v->AsArray().size() < 3) return std::nullopt;
  auto const& a = v->AsArray();
  if (!a[0].IsNumber() || !a[1].IsNumber() || !a[2].IsNumber()) return std::nullopt;
  return Vec3{static_cast<float>(a[0].AsNumber()), static_cast<float>(a[1].AsNumber()),
              static_cast<float>(a[2].AsNumber())};
}

bool ContainsVivify(json::Value const* list) {
  if (list == nullptr || !list->IsArray()) return false;
  for (auto const& v : list->AsArray())
    if (v.IsString() && Lower(v.AsString()) == "vivify") return true;
  return false;
}

std::optional<json::Value> LoadJson(fs::path const& file, uint64_t maxBytes, Report& report, std::string const& subject) {
  std::string error;
  auto text = paths::ReadFileBounded(file, maxBytes, error);
  if (!text) {
    report.Warn("index.read", subject, error);
    return std::nullopt;
  }
  auto parsed = json::Parse(*text);
  if (!parsed.value) {
    report.Warn("index.json", subject, file.filename().string() + ": invalid JSON (" + parsed.error + ")");
    return std::nullopt;
  }
  return std::move(*parsed.value);
}

std::optional<fs::path> FindInfo(fs::path const& folder) {
  for (char const* name : {"Info.dat", "info.dat"}) {
    std::error_code ec;
    if (fs::is_regular_file(folder / name, ec)) return folder / name;
  }
  return std::nullopt;
}

// Bundle checksum, v2 ("_assetBundle"/"_android2021") or v4 spelling.
uint32_t AndroidCrc(json::Value const& info) {
  json::Value const* custom = Member(info, "customData");
  if (custom == nullptr || !custom->IsObject()) return 0;
  json::Value const* bundle = Member(*custom, "assetBundle");
  if (bundle == nullptr || !bundle->IsObject()) return 0;
  json::Value const* crc = Member(*bundle, "android2021");
  return crc != nullptr && crc->IsNumber() ? static_cast<uint32_t>(crc->AsNumber()) : 0;
}

// {r,g,b[,a]} object (v2 colours, 0..1) -> Color.
std::optional<Color> ObjectColor(json::Value const* v) {
  if (v == nullptr || !v->IsObject()) return std::nullopt;
  auto r = MemberFloat(*v, "r"), g = MemberFloat(*v, "g"), b = MemberFloat(*v, "b");
  if (!r || !g || !b) return std::nullopt;
  return Color{*r, *g, *b, MemberFloat(*v, "a").value_or(1.0f)};
}

std::optional<Color> AnyColor(json::Value const* v) {
  if (v == nullptr) return std::nullopt;
  if (v->IsString()) return ParseHexColor(v->AsString());
  return ObjectColor(v);
}

}  // namespace

std::string ConvertedPrefix(std::string_view folderName) {
  // Mirrors vivify-quest src/VivifyAssets.cpp ConvertedBundlePathFor().
  std::string prefix;
  for (char c : folderName) {
    if (prefix.size() >= 48) break;
    bool safe = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '-' || c == '_';
    prefix.push_back(safe ? c : '_');
  }
  return prefix;
}

void CollectSaberAssignments(json::Value const& difficulty, std::string const& file, std::vector<SaberAssignment>& out,
                             Report& report, size_t maxSabers) {
  json::Value const* custom = Member(difficulty, "customData");
  if (custom == nullptr || !custom->IsObject()) return;
  json::Value const* events = Member(*custom, "customEvents");
  if (events == nullptr || !events->IsArray()) return;
  for (auto const& ev : events->AsArray()) {
    if (!ev.IsObject()) continue;
    std::optional<std::string> type = ev.GetString("t");
    if (!type) type = MemberString(ev, "type");
    if (!type || Lower(*type) != "assignobjectprefab") continue;
    json::Value const* data = ev.Find("d");
    if (data == nullptr) data = Member(ev, "data");
    if (data == nullptr || !data->IsObject()) continue;
    json::Value const* saber = Member(*data, "saber");
    if (saber == nullptr || !saber->IsObject()) continue;

    double beat = 0;
    if (auto b = ev.GetNumber("b")) beat = *b;
    else if (auto t = MemberFloat(ev, "time")) beat = *t;
    else if (auto bb = ev.GetNumber("beat")) beat = *bb;

    bool additive = false;
    if (auto mode = MemberString(*data, "loadMode")) additive = Lower(*mode) == "additive";

    std::string handType = Lower(MemberString(*saber, "type").value_or("both"));
    std::vector<Hand> hands;
    if (handType == "both") hands = {Hand::Left, Hand::Right};
    else if (handType == "left" || handType == "sabera") hands = {Hand::Left};
    else if (handType == "right" || handType == "saberb") hands = {Hand::Right};
    else {
      report.Warn("index.saber_type", file, "AssignObjectPrefab saber type '" + handType + "' is not recognised");
      continue;
    }

    auto asset = MemberString(*saber, "asset");
    std::optional<TrailAssignment> trail;
    if (auto trailAsset = MemberString(*saber, "trailAsset")) {
      TrailAssignment t;
      t.asset = *trailAsset;
      t.topPos = MemberVec3(*saber, "trailTopPos");
      t.bottomPos = MemberVec3(*saber, "trailBottomPos");
      t.duration = MemberFloat(*saber, "trailDuration");
      if (auto f = MemberFloat(*saber, "trailSamplingFrequency")) t.samplingFrequency = static_cast<int>(*f);
      if (auto g = MemberFloat(*saber, "trailGranularity")) t.granularity = static_cast<int>(*g);
      trail = std::move(t);
    }
    if (!asset && !trail) continue;  // a clear (null) or an event with nothing VTR can use

    for (Hand h : hands) {
      if (out.size() >= maxSabers) {
        report.Warn("index.limit", file, "too many saber assignments; the rest were ignored");
        return;
      }
      SaberAssignment a;
      a.hand = h;
      a.asset = asset.value_or("");
      a.trail = trail;
      a.additive = additive;
      a.beat = beat;
      a.difficultyFile = file;
      out.push_back(std::move(a));
    }
  }
}

std::optional<SaberAssignment> MapEntry::PrimaryFor(Hand hand) const {
  for (auto const& s : sabers)
    if (s.hand == hand && !s.asset.empty()) return s;
  for (auto const& s : sabers)  // trail-only assignment
    if (s.hand == hand) return s;
  return std::nullopt;
}

std::string MapEntry::DisplayName() const {
  if (songName.empty()) return folderName;
  std::string s = songName;
  if (!mapper.empty()) s += " [" + mapper + "]";
  return s;
}

json::Value MapEntry::ToJson() const {
  json::Value o = json::Value::MakeObject();
  o.Set("folderName", folderName);
  o.Set("songName", songName);
  o.Set("songAuthor", songAuthor);
  o.Set("mapper", mapper);
  o.Set("isVivifyMap", isVivifyMap);
  json::Value b = json::Value::MakeObject();
  b.Set("android", bundles.android ? json::Value(bundles.android->filename().string()) : json::Value());
  b.Set("converted", bundles.converted ? json::Value(bundles.converted->filename().string()) : json::Value());
  json::Value win = json::Value::MakeArray();
  for (auto const& w : bundles.windows) win.Push(w.filename().string());
  b.Set("windows", std::move(win));
  b.Set("androidCrc", bundles.androidCrc);
  o.Set("bundles", std::move(b));
  json::Value sabersJson = json::Value::MakeArray();
  for (auto const& s : sabers) {
    json::Value so = json::Value::MakeObject();
    so.Set("hand", s.hand == Hand::Left ? "left" : "right");
    so.Set("asset", s.asset);
    so.Set("additive", s.additive);
    so.Set("beat", s.beat);
    so.Set("difficultyFile", s.difficultyFile);
    if (s.trail) {
      json::Value t = json::Value::MakeObject();
      t.Set("asset", s.trail->asset);
      auto vec = [](std::optional<Vec3> const& v) {
        if (!v) return json::Value();
        return json::Value(json::Array{v->x, v->y, v->z});
      };
      t.Set("topPos", vec(s.trail->topPos));
      t.Set("bottomPos", vec(s.trail->bottomPos));
      t.Set("duration", s.trail->duration ? json::Value(*s.trail->duration) : json::Value());
      t.Set("samplingFrequency", s.trail->samplingFrequency ? json::Value(*s.trail->samplingFrequency) : json::Value());
      t.Set("granularity", s.trail->granularity ? json::Value(*s.trail->granularity) : json::Value());
      so.Set("trail", std::move(t));
    }
    sabersJson.Push(std::move(so));
  }
  o.Set("sabers", std::move(sabersJson));
  json::Value schemes = json::Value::MakeArray();
  for (auto const& c : colorSchemes) {
    json::Value co = json::Value::MakeObject();
    co.Set("difficultyFile", c.difficultyFile);
    co.Set("difficulty", c.difficulty);
    co.Set("left", c.left ? json::Value(ToHex(*c.left)) : json::Value());
    co.Set("right", c.right ? json::Value(ToHex(*c.right)) : json::Value());
    co.Set("source", c.source);
    schemes.Push(std::move(co));
  }
  o.Set("colorSchemes", std::move(schemes));
  o.Set("eligible", eligible);
  o.Set("ineligibleReason", ineligibleReason);
  return o;
}

MapEntry IndexMapFolder(fs::path const& folder, Options const& options) {
  MapEntry entry;
  entry.folder = folder;
  entry.folderName = folder.filename().string();
  std::string const subject = entry.folderName;
  std::error_code ec;

  // Bundles present in the song folder (never opened or modified here).
  for (auto const& f : fs::directory_iterator(folder, ec)) {
    std::error_code fec;
    if (!f.is_regular_file(fec) || fec) continue;
    std::string name = f.path().filename().string();
    std::string lower = Lower(name);
    if (lower == Lower(kAndroidBundle)) entry.bundles.android = f.path();
    for (auto const* w : kWindowsBundles)
      if (lower == Lower(w)) entry.bundles.windows.push_back(f.path());
    if (f.path().extension() == ".vivify") entry.isVivifyMap = true;
  }
  if (options.convertedRoot) {
    fs::path dir = *options.convertedRoot / ConvertedPrefix(entry.folderName);
    std::optional<fs::file_time_type> newest;
    for (auto const& f : fs::directory_iterator(dir, ec)) {
      std::error_code fec;
      if (!f.is_regular_file(fec) || fec || f.path().extension() != ".vivify") continue;
      std::string stem = f.path().stem().string();
      // Skip Vivify's derived builds (replay/eye/blit/tessellation variants).
      if (stem.find('.') != std::string::npos || stem.size() < 18 || stem.ends_with("_replay")) continue;
      auto t = f.last_write_time(fec);
      if (fec) continue;
      if (!newest || t > *newest) {
        newest = t;
        entry.bundles.converted = f.path();
      }
    }
  }

  auto infoPath = FindInfo(folder);
  if (!infoPath) {
    entry.ineligibleReason = "No Info.dat";
    return entry;
  }
  auto info = LoadJson(*infoPath, options.limits.maxInfoBytes, entry.report, subject);
  if (!info) {
    entry.ineligibleReason = "Info.dat could not be read";
    return entry;
  }

  // v2 names, then v4 names.
  entry.songName = MemberString(*info, "songName").value_or("");
  entry.songAuthor = MemberString(*info, "songAuthorName").value_or("");
  entry.mapper = MemberString(*info, "levelAuthorName").value_or("");
  if (auto const* song = info->Find("song"); song != nullptr && song->IsObject()) {
    if (entry.songName.empty()) entry.songName = song->GetString("title").value_or("");
    if (entry.songAuthor.empty()) entry.songAuthor = song->GetString("author").value_or("");
  }
  entry.bundles.androidCrc = AndroidCrc(*info);
  if (entry.bundles.androidCrc != 0) entry.isVivifyMap = true;

  // Colour schemes declared in Info.dat (v2 "_colorSchemes[].colorScheme",
  // v4 "colorSchemes[]" with hex strings), referenced by index per difficulty.
  std::vector<std::pair<std::optional<Color>, std::optional<Color>>> infoSchemes;
  if (auto const* schemes = Member(*info, "colorSchemes"); schemes != nullptr && schemes->IsArray()) {
    for (auto const& sc : schemes->AsArray()) {
      json::Value const* body = sc.Find("colorScheme");
      if (body == nullptr) body = &sc;
      infoSchemes.emplace_back(AnyColor(body->Find("saberAColor")), AnyColor(body->Find("saberBColor")));
    }
  }

  // Difficulty files, v2 sets or v4 flat list.
  std::vector<std::string> files;
  auto considerDifficulty = [&](json::Value const& d, char const* fileKey) {
    auto file = MemberString(d, fileKey);
    if (!file) return;
    ColorScheme scheme;
    scheme.difficultyFile = *file;
    scheme.difficulty = MemberString(d, "difficulty").value_or("");
    if (auto idx = MemberFloat(d, "beatmapColorSchemeIdx"); idx && *idx >= 0 && *idx < infoSchemes.size()) {
      scheme.left = infoSchemes[static_cast<size_t>(*idx)].first;
      scheme.right = infoSchemes[static_cast<size_t>(*idx)].second;
      scheme.source = "Info.dat colour scheme " + std::to_string(static_cast<int>(*idx));
    }
    if (json::Value const* custom = Member(d, "customData"); custom != nullptr && custom->IsObject()) {
      if (ContainsVivify(Member(*custom, "requirements")) || ContainsVivify(Member(*custom, "suggestions")))
        entry.isVivifyMap = true;
      // Per-difficulty override (v2 "_colorLeft"/"_colorRight"; v4 "colorLeft"/"colorRight").
      auto left = ObjectColor(Member(*custom, "colorLeft")), right = ObjectColor(Member(*custom, "colorRight"));
      if (left || right) {
        if (left) scheme.left = left;
        if (right) scheme.right = right;
        scheme.source = "difficulty colorLeft/colorRight";
      }
    }
    if (scheme.left || scheme.right) entry.colorSchemes.push_back(scheme);
    if (std::find(files.begin(), files.end(), *file) == files.end()) files.push_back(*file);
  };
  if (auto const* sets = Member(*info, "difficultyBeatmapSets"); sets != nullptr && sets->IsArray()) {
    for (auto const& set : sets->AsArray()) {
      if (auto const* diffs = Member(set, "difficultyBeatmaps"); diffs != nullptr && diffs->IsArray())
        for (auto const& d : diffs->AsArray()) considerDifficulty(d, "beatmapFilename");
    }
  }
  if (auto const* diffs = info->Find("difficultyBeatmaps"); diffs != nullptr && diffs->IsArray()) {
    for (auto const& d : diffs->AsArray()) {
      considerDifficulty(d, "beatmapDataFilename");
      if (entry.mapper.empty()) {
        if (auto const* authors = d.Find("beatmapAuthors"); authors != nullptr && authors->IsObject()) {
          if (auto const* mappers = authors->Find("mappers"); mappers != nullptr && mappers->IsArray() &&
                                                              !mappers->AsArray().empty() &&
                                                              mappers->AsArray()[0].IsString())
            entry.mapper = mappers->AsArray()[0].AsString();
        }
      }
    }
  }

  if (!entry.isVivifyMap) {
    entry.ineligibleReason = "Not a Vivify map";
    return entry;
  }

  if (files.size() > options.limits.maxDifficulties) {
    entry.report.Warn("index.limit", subject, "only the first " + std::to_string(options.limits.maxDifficulties) +
                                                  " difficulty files were scanned");
    files.resize(options.limits.maxDifficulties);
  }
  for (auto const& file : files) {
    auto path = paths::SafeJoin(folder, file);
    if (!path) {
      entry.report.Warn("index.path", subject, "difficulty file name '" + file + "' is not a safe relative path");
      continue;
    }
    auto diff = LoadJson(*path, options.limits.maxDifficultyBytes, entry.report, subject);
    if (!diff) continue;
    CollectSaberAssignments(*diff, file, entry.sabers, entry.report, options.limits.maxSabersPerMap);
  }
  std::stable_sort(entry.sabers.begin(), entry.sabers.end(),
                   [](SaberAssignment const& a, SaberAssignment const& b) { return a.beat < b.beat; });

  bool hasModel = std::any_of(entry.sabers.begin(), entry.sabers.end(), [](auto const& s) { return !s.asset.empty(); });
  bool hasTrail = std::any_of(entry.sabers.begin(), entry.sabers.end(), [](auto const& s) { return s.trail.has_value(); });
  if (!hasModel && !hasTrail) {
    entry.ineligibleReason = "No custom saber";
  } else if (!entry.bundles.QuestBundle()) {
    entry.ineligibleReason = entry.bundles.windows.empty()
                                 ? "No Quest bundle found"
                                 : "Only a PC bundle: play the map once so Vivify converts it on this Quest";
  } else {
    entry.eligible = true;
  }
  return entry;
}

size_t IndexResult::EligibleCount() const {
  return static_cast<size_t>(std::count_if(maps.begin(), maps.end(), [](auto const& m) { return m.eligible; }));
}

IndexResult IndexAll(Options const& options) {
  IndexResult result;
  std::vector<fs::path> folders;
  std::set<std::string> seen;
  for (auto const& root : options.roots) {
    std::error_code ec;
    if (!fs::is_directory(root, ec)) continue;
    for (auto const& entry : fs::directory_iterator(root, ec)) {
      std::error_code fec;
      if (!entry.is_directory(fec) || fec || entry.is_symlink(fec)) continue;
      // The same storage is reachable under /sdcard and /storage/emulated/0.
      auto canonical = fs::weakly_canonical(entry.path(), fec).string();
      if (!seen.insert(fec ? entry.path().string() : canonical).second) continue;
      folders.push_back(entry.path());
      if (folders.size() >= options.limits.maxMaps) break;
    }
  }
  std::sort(folders.begin(), folders.end());
  size_t done = 0;
  for (auto const& folder : folders) {
    if (options.cancel != nullptr && options.cancel->load()) {
      result.cancelled = true;
      break;
    }
    MapEntry entry = IndexMapFolder(folder, options);
    result.scannedFolders++;
    if (entry.isVivifyMap) result.maps.push_back(std::move(entry));
    if (options.progress) options.progress(++done, folders.size());
  }
  std::stable_sort(result.maps.begin(), result.maps.end(), [](MapEntry const& a, MapEntry const& b) {
    if (a.eligible != b.eligible) return a.eligible;
    return Lower(a.DisplayName()) < Lower(b.DisplayName());
  });
  return result;
}

}  // namespace vtr::index
