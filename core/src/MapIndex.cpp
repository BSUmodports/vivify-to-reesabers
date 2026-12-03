#include "vtr/MapIndex.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <map>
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

// Song-folder files that are never bundles (skipped before reading a signature).
bool NeverABundle(std::string const& lowerExt) {
  static char const* const kExt[] = {".dat", ".json", ".ogg", ".egg", ".wav", ".mp3", ".jpg", ".jpeg",
                                     ".png", ".bmp", ".txt", ".md",   ".zip", ".mp4", ".webm"};
  for (char const* e : kExt)
    if (lowerExt == e) return true;
  return false;
}

}  // namespace

char const* ToString(BundleOrigin origin) {
  switch (origin) {
    case BundleOrigin::Android: return "quest-bundle";
    case BundleOrigin::VivifyConverted: return "vivify-converted";
    case BundleOrigin::Unnamed: return "unnamed-bundle";
    case BundleOrigin::Pc: return "pc-bundle";
  }
  return "?";
}

std::optional<BundleChoice> BundleInfo::Best() const {
  if (android) return BundleChoice{*android, BundleOrigin::Android};
  if (converted) return BundleChoice{*converted, BundleOrigin::VivifyConverted};
  if (!unnamed.empty()) return BundleChoice{unnamed.front(), BundleOrigin::Unnamed};
  if (!windows.empty()) return BundleChoice{windows.front(), BundleOrigin::Pc};
  return std::nullopt;
}

std::vector<BundleChoice> BundleInfo::Candidates() const {
  std::vector<BundleChoice> out;
  auto add = [&](fs::path const& p, BundleOrigin o) {
    for (auto const& c : out)
      if (c.path == p) return;
    out.push_back({p, o});
  };
  if (auto b = Best()) add(b->path, b->origin);
  for (auto const& w : windows) add(w, BundleOrigin::Pc);
  if (android) add(*android, BundleOrigin::Android);
  if (converted) add(*converted, BundleOrigin::VivifyConverted);
  for (auto const& u : unnamed) add(u, BundleOrigin::Unnamed);
  return out;
}

bool IsUnityBundle(fs::path const& file) {
  std::ifstream in(file, std::ios::binary);
  char sig[7] = {};
  return in.read(sig, 7) && std::string_view(sig, 7) == "UnityFS";
}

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

char const* ToString(NoteKind kind) {
  switch (kind) {
    case NoteKind::Arrow: return "arrow note";
    case NoteKind::Dot: return "dot note";
    case NoteKind::ChainHead: return "chain head";
    case NoteKind::ChainLink: return "chain link";
    case NoteKind::Bomb: return "bomb";
  }
  return "note";
}

void CollectNoteAssignments(json::Value const& difficulty, std::string const& file, std::vector<NoteAssignment>& out,
                            size_t maxNotes) {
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
    double beat = 0;
    if (auto b = ev.GetNumber("b")) beat = *b;
    else if (auto t = MemberFloat(ev, "time")) beat = *t;
    else if (auto bb = ev.GetNumber("beat")) beat = *bb;
    struct Key {
      char const* object;
      char const* field;
      NoteKind kind;
    };
    static Key const kKeys[] = {{"colorNotes", "asset", NoteKind::Arrow},
                                {"colorNotes", "anyDirectionAsset", NoteKind::Dot},
                                {"burstSliders", "asset", NoteKind::ChainHead},
                                {"burstSliderElements", "asset", NoteKind::ChainLink},
                                {"bombNotes", "asset", NoteKind::Bomb}};
    for (auto const& k : kKeys) {
      json::Value const* obj = Member(*data, k.object);
      if (obj == nullptr || !obj->IsObject()) continue;
      auto asset = MemberString(*obj, k.field);
      if (!asset || asset->empty()) continue;
      if (out.size() >= maxNotes) return;
      NoteAssignment a;
      a.kind = k.kind;
      a.asset = *asset;
      a.debrisAsset = MemberString(*obj, "debrisAsset").value_or("");
      if (auto t = MemberString(*obj, "track")) a.track = *t;
      a.beat = beat;
      a.difficultyFile = file;
      out.push_back(std::move(a));
    }
  }
}

bool MapEntry::HasCustomNotes() const { return !notes.empty(); }

std::optional<NoteAssignment> MapEntry::PrimaryNote(NoteKind kind) const {
  for (auto const& n : notes)
    if (n.kind == kind && n.track.empty()) return n;
  for (auto const& n : notes)
    if (n.kind == kind) return n;
  return std::nullopt;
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
  json::Value unnamedJson = json::Value::MakeArray();
  for (auto const& u : bundles.unnamed) unnamedJson.Push(u.filename().string());
  b.Set("unnamed", std::move(unnamedJson));
  auto best = bundles.Best();
  b.Set("selected", best ? json::Value(best->path.filename().string()) : json::Value());
  b.Set("selectedOrigin", best ? json::Value(ToString(best->origin)) : json::Value());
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

  // Bundles in the song folder, found by content (the "UnityFS" signature),
  // classified by name. Only the first 7 bytes of a file are read here.
  std::vector<fs::path> files2021, files2019, otherPc;
  for (auto const& f : fs::directory_iterator(folder, ec)) {
    std::error_code fec;
    if (!f.is_regular_file(fec) || fec || f.is_symlink(fec)) continue;
    std::string lower = Lower(f.path().filename().string());
    if (f.path().extension() == ".vivify") entry.isVivifyMap = true;
    if (NeverABundle(Lower(f.path().extension().string()))) continue;
    if (!IsUnityBundle(f.path())) continue;
    entry.isVivifyMap = true;
    if (lower == Lower(kAndroidBundle)) entry.bundles.android = f.path();
    else if (lower.find("android") != std::string::npos || lower.find("quest") != std::string::npos) {
      if (!entry.bundles.android) entry.bundles.android = f.path();  // converter output under another name
    } else if (lower == Lower(kWindowsBundles[0])) files2021.push_back(f.path());
    else if (lower == Lower(kWindowsBundles[1])) files2019.push_back(f.path());
    else if (lower.find("windows") != std::string::npos || lower.find("standalone") != std::string::npos ||
             lower.find("win64") != std::string::npos)
      otherPc.push_back(f.path());
    else entry.bundles.unnamed.push_back(f.path());
  }
  for (auto* list : {&files2021, &files2019, &otherPc})
    entry.bundles.windows.insert(entry.bundles.windows.end(), list->begin(), list->end());
  std::sort(entry.bundles.unnamed.begin(), entry.bundles.unnamed.end());

  if (options.convertedRoot) {
    // Vivify-Quest's cache: ConvertedBundles/<prefix>/<prefix>_<hash>.vivify
    // (0.15.20+), or flat ConvertedBundles/<prefix>_<hash>.vivify (older).
    // Derived builds (eye/blit/tessellation, "name.x.vivify") are skipped; a
    // replay build is used only when no normal one exists.
    std::string const prefix = ConvertedPrefix(entry.folderName);
    std::optional<fs::file_time_type> newest, newestReplay;
    std::optional<fs::path> replay;
    auto consider = [&](fs::path const& p) {
      std::error_code fec;
      if (p.extension() != ".vivify" || !fs::is_regular_file(fs::symlink_status(p, fec))) return;
      // Only the main conversion, <prefix>_<16 hex digits>[_replay]: Vivify-Quest
      // keeps derived builds (_blit, _donor, eye and tessellation builds) beside
      // it, and those are not the map's full bundle.
      std::string stem = p.stem().string();
      bool const isReplay = stem.ends_with("_replay");
      std::string core = isReplay ? stem.substr(0, stem.size() - 7) : stem;
      if (core.size() < 17 || core[core.size() - 17] != '_') return;
      if (!std::all_of(core.end() - 16, core.end(), [](char c) { return std::isxdigit(static_cast<unsigned char>(c)); }))
        return;
      if (core.substr(0, core.size() - 17) != prefix) return;
      auto t = fs::last_write_time(p, fec);
      if (fec) return;
      if (stem.ends_with("_replay")) {
        if (!newestReplay || t > *newestReplay) newestReplay = t, replay = p;
      } else if (!newest || t > *newest) {
        newest = t;
        entry.bundles.converted = p;
      }
    };
    for (auto const& f : fs::directory_iterator(*options.convertedRoot / prefix, ec)) consider(f.path());
    ec.clear();
    if (!entry.bundles.converted)
      for (auto const& f : fs::directory_iterator(*options.convertedRoot, ec)) consider(f.path());
    if (!entry.bundles.converted && replay) entry.bundles.converted = replay;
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
  for (char const* key : {"coverImageFilename", "_coverImageFilename"})
    if (auto cover = info->GetString(key); cover && entry.coverFile.empty())
      if (auto norm = paths::NormalizeRelative(*cover); norm) entry.coverFile = *norm;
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
    CollectNoteAssignments(*diff, file, entry.notes);
  }
  std::stable_sort(entry.notes.begin(), entry.notes.end(),
                   [](NoteAssignment const& a, NoteAssignment const& b) { return a.beat < b.beat; });
  std::stable_sort(entry.sabers.begin(), entry.sabers.end(),
                   [](SaberAssignment const& a, SaberAssignment const& b) { return a.beat < b.beat; });

  bool hasModel = std::any_of(entry.sabers.begin(), entry.sabers.end(), [](auto const& s) { return !s.asset.empty(); });
  bool hasTrail = std::any_of(entry.sabers.begin(), entry.sabers.end(), [](auto const& s) { return s.trail.has_value(); });
  if (!hasModel && !hasTrail && entry.notes.empty()) {
    entry.ineligibleReason = "No custom saber or notes";
  } else if (!entry.bundles.Best()) {
    entry.ineligibleReason = "No asset bundle found";
  } else {
    entry.eligible = true;
    if (entry.bundles.Best()->origin == BundleOrigin::Pc)
      entry.report.Info("index.pc_bundle", subject,
                        "Only the PC bundle is installed; VTR will read a retargeted private copy of it");
  }
  return entry;
}

size_t IndexResult::EligibleCount() const {
  return static_cast<size_t>(std::count_if(maps.begin(), maps.end(), [](auto const& m) { return m.eligible; }));
}

bool MapEntry::HasCustomSaber() const {
  return std::any_of(sabers.begin(), sabers.end(), [](auto const& s) { return !s.asset.empty() || s.trail.has_value(); });
}

namespace {
json::Value PathJson(std::optional<fs::path> const& p) { return p ? json::Value(p->string()) : json::Value(); }
std::optional<fs::path> PathFrom(json::Value const* v) {
  if (v == nullptr || !v->IsString()) return std::nullopt;
  return fs::path(v->AsString());
}
json::Value Vec3J(std::optional<Vec3> const& v) {
  return v ? json::Value(json::Array{v->x, v->y, v->z}) : json::Value();
}
std::optional<Vec3> Vec3F(json::Value const* v) {
  if (v == nullptr || !v->IsArray() || v->AsArray().size() != 3) return std::nullopt;
  auto const& a = v->AsArray();
  return Vec3{static_cast<float>(a[0].AsNumber()), static_cast<float>(a[1].AsNumber()), static_cast<float>(a[2].AsNumber())};
}
}  // namespace

json::Value MapEntry::ToCacheJson() const {
  json::Value o = json::Value::MakeObject();
  o.Set("folder", folder.string());
  o.Set("folderName", folderName);
  o.Set("songName", songName);
  o.Set("songAuthor", songAuthor);
  o.Set("mapper", mapper);
  o.Set("isVivifyMap", isVivifyMap);
  o.Set("coverFile", coverFile);
  o.Set("eligible", eligible);
  o.Set("ineligibleReason", ineligibleReason);
  json::Value b = json::Value::MakeObject();
  b.Set("android", PathJson(bundles.android));
  b.Set("converted", PathJson(bundles.converted));
  json::Value win = json::Value::MakeArray(), un = json::Value::MakeArray();
  for (auto const& w : bundles.windows) win.Push(w.string());
  for (auto const& u : bundles.unnamed) un.Push(u.string());
  b.Set("windows", std::move(win));
  b.Set("unnamed", std::move(un));
  b.Set("androidCrc", bundles.androidCrc);
  o.Set("bundles", std::move(b));
  json::Value ss = json::Value::MakeArray();
  for (auto const& s : sabers) {
    json::Value so = json::Value::MakeObject();
    so.Set("hand", s.hand == Hand::Left ? 0 : 1);
    so.Set("asset", s.asset);
    so.Set("additive", s.additive);
    so.Set("beat", s.beat);
    so.Set("difficultyFile", s.difficultyFile);
    if (s.trail) {
      json::Value t = json::Value::MakeObject();
      t.Set("asset", s.trail->asset);
      t.Set("topPos", Vec3J(s.trail->topPos));
      t.Set("bottomPos", Vec3J(s.trail->bottomPos));
      t.Set("duration", s.trail->duration ? json::Value(*s.trail->duration) : json::Value());
      t.Set("samplingFrequency", s.trail->samplingFrequency ? json::Value(*s.trail->samplingFrequency) : json::Value());
      t.Set("granularity", s.trail->granularity ? json::Value(*s.trail->granularity) : json::Value());
      so.Set("trail", std::move(t));
    }
    ss.Push(std::move(so));
  }
  o.Set("sabers", std::move(ss));
  json::Value ns = json::Value::MakeArray();
  for (auto const& n : notes) {
    json::Value no = json::Value::MakeObject();
    no.Set("kind", static_cast<int>(n.kind));
    no.Set("asset", n.asset);
    no.Set("debrisAsset", n.debrisAsset);
    no.Set("track", n.track);
    no.Set("beat", n.beat);
    no.Set("difficultyFile", n.difficultyFile);
    ns.Push(std::move(no));
  }
  o.Set("notes", std::move(ns));
  json::Value cs = json::Value::MakeArray();
  for (auto const& c : colorSchemes) {
    json::Value co = json::Value::MakeObject();
    co.Set("difficultyFile", c.difficultyFile);
    co.Set("difficulty", c.difficulty);
    co.Set("left", c.left ? json::Value(ToHex(*c.left)) : json::Value());
    co.Set("right", c.right ? json::Value(ToHex(*c.right)) : json::Value());
    co.Set("source", c.source);
    cs.Push(std::move(co));
  }
  o.Set("colorSchemes", std::move(cs));
  o.Set("report", report.ToJson());
  return o;
}

std::optional<MapEntry> MapEntry::FromCacheJson(json::Value const& v) {
  if (!v.IsObject() || !v.GetString("folder")) return std::nullopt;
  MapEntry e;
  e.folder = *v.GetString("folder");
  e.folderName = v.GetString("folderName").value_or("");
  e.songName = v.GetString("songName").value_or("");
  e.songAuthor = v.GetString("songAuthor").value_or("");
  e.mapper = v.GetString("mapper").value_or("");
  if (auto const* x = v.Find("isVivifyMap")) e.isVivifyMap = x->AsBool();
  e.coverFile = v.GetString("coverFile").value_or("");
  if (auto const* x = v.Find("eligible")) e.eligible = x->AsBool();
  e.ineligibleReason = v.GetString("ineligibleReason").value_or("");
  if (auto const* b = v.Find("bundles")) {
    e.bundles.android = PathFrom(b->Find("android"));
    e.bundles.converted = PathFrom(b->Find("converted"));
    if (auto const* w = b->Find("windows"))
      for (auto const& x : w->AsArray()) e.bundles.windows.emplace_back(x.AsString());
    if (auto const* u = b->Find("unnamed"))
      for (auto const& x : u->AsArray()) e.bundles.unnamed.emplace_back(x.AsString());
    e.bundles.androidCrc = static_cast<uint32_t>(b->GetNumber("androidCrc").value_or(0));
  }
  if (auto const* ss = v.Find("sabers"))
    for (auto const& so : ss->AsArray()) {
      SaberAssignment a;
      a.hand = so.GetNumber("hand").value_or(1) == 0 ? Hand::Left : Hand::Right;
      a.asset = so.GetString("asset").value_or("");
      if (auto const* x = so.Find("additive")) a.additive = x->AsBool();
      a.beat = so.GetNumber("beat").value_or(0);
      a.difficultyFile = so.GetString("difficultyFile").value_or("");
      if (auto const* t = so.Find("trail"); t != nullptr && t->IsObject()) {
        TrailAssignment ta;
        ta.asset = t->GetString("asset").value_or("");
        ta.topPos = Vec3F(t->Find("topPos"));
        ta.bottomPos = Vec3F(t->Find("bottomPos"));
        if (auto d = t->GetNumber("duration")) ta.duration = static_cast<float>(*d);
        if (auto d = t->GetNumber("samplingFrequency")) ta.samplingFrequency = static_cast<int>(*d);
        if (auto d = t->GetNumber("granularity")) ta.granularity = static_cast<int>(*d);
        a.trail = std::move(ta);
      }
      e.sabers.push_back(std::move(a));
    }
  if (auto const* ns = v.Find("notes"))
    for (auto const& no : ns->AsArray()) {
      NoteAssignment n;
      int k = static_cast<int>(no.GetNumber("kind").value_or(0));
      n.kind = static_cast<NoteKind>(std::clamp(k, 0, 4));
      n.asset = no.GetString("asset").value_or("");
      n.debrisAsset = no.GetString("debrisAsset").value_or("");
      n.track = no.GetString("track").value_or("");
      n.beat = no.GetNumber("beat").value_or(0);
      n.difficultyFile = no.GetString("difficultyFile").value_or("");
      e.notes.push_back(std::move(n));
    }
  if (auto const* cs = v.Find("colorSchemes"))
    for (auto const& co : cs->AsArray()) {
      ColorScheme c;
      c.difficultyFile = co.GetString("difficultyFile").value_or("");
      c.difficulty = co.GetString("difficulty").value_or("");
      if (auto l = co.GetString("left")) c.left = ParseHexColor(*l);
      if (auto r = co.GetString("right")) c.right = ParseHexColor(*r);
      c.source = co.GetString("source").value_or("");
      e.colorSchemes.push_back(std::move(c));
    }
  if (auto const* r = v.Find("report"); r != nullptr) {
    if (auto const* ds = r->Find("diagnostics"))
      for (auto const& d : ds->AsArray()) {
        std::string sev = d.GetString("severity").value_or("info");
        e.report.Add(sev == "error" ? Severity::Error : sev == "warning" ? Severity::Warning : Severity::Info,
                     d.GetString("code").value_or(""), d.GetString("subject").value_or(""),
                     d.GetString("message").value_or(""));
      }
  }
  return e;
}

namespace {
int64_t MTime(fs::path const& p) {
  std::error_code ec;
  auto t = fs::last_write_time(p, ec);
  return ec ? -1 : static_cast<int64_t>(t.time_since_epoch().count());
}

// Changes when files are added to/removed from the folder, Info.dat is edited,
// or Vivify writes a new conversion for the map.
std::string FolderStamp(fs::path const& folder, Options const& options) {
  std::string s = std::to_string(MTime(folder)) + "|" + std::to_string(MTime(folder / "Info.dat")) + "|" +
                  std::to_string(MTime(folder / "info.dat"));
  if (options.convertedRoot)
    s += "|" + std::to_string(MTime(*options.convertedRoot / ConvertedPrefix(folder.filename().string())));
  return s;
}
}  // namespace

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

  // Previous results by folder path.
  std::map<std::string, json::Value const*> previous;
  // Older caches (no note assignments before 0.2.0; a Vivify-Quest derived build
  // could be picked as the converted bundle before 0.2.3): read everything again.
  if (options.cache != nullptr && options.cache->GetString("format").value_or("") == "vtr-index-cache/3")
    if (auto const* list = options.cache->Find("folders"))
      for (auto const& f : list->AsArray())
        if (auto p = f.GetString("path")) previous[*p] = &f;

  json::Value cacheFolders = json::Value::MakeArray();
  size_t done = 0;
  for (auto const& folder : folders) {
    if (options.cancel != nullptr && options.cancel->load()) {
      result.cancelled = true;
      break;
    }
    std::string const stamp = FolderStamp(folder, options);
    json::Value record = json::Value::MakeObject();
    record.Set("path", folder.string());
    record.Set("stamp", stamp);
    std::optional<MapEntry> entry;
    auto it = previous.find(folder.string());
    if (it != previous.end() && it->second->GetString("stamp") == stamp) {
      result.reused++;
      if (auto const* e = it->second->Find("entry"); e != nullptr && e->IsObject()) entry = MapEntry::FromCacheJson(*e);
      else entry = MapEntry{};  // known non-Vivify folder
    } else {
      result.indexed++;
      entry = IndexMapFolder(folder, options);
    }
    result.scannedFolders++;
    if (entry && entry->isVivifyMap) {
      record.Set("entry", entry->ToCacheJson());
      result.maps.push_back(std::move(*entry));
    }
    cacheFolders.Push(std::move(record));
    if (options.progress) options.progress(++done, folders.size());
  }
  result.cache = json::Value::MakeObject();
  result.cache.Set("format", "vtr-index-cache/3");
  result.cache.Set("folders", std::move(cacheFolders));
  std::stable_sort(result.maps.begin(), result.maps.end(), [](MapEntry const& a, MapEntry const& b) {
    if (a.eligible != b.eligible) return a.eligible;
    return Lower(a.DisplayName()) < Lower(b.DisplayName());
  });
  return result;
}

}  // namespace vtr::index
