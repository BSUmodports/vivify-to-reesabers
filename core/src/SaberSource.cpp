#include "vtr/SaberSource.hpp"

#include <cmath>

#include "vtr/Hash.hpp"

namespace vtr {

size_t MeshData::TriangleCount() const {
  size_t n = 0;
  for (auto const& s : submeshes) n += s.size() / 3;
  return n;
}

std::string MeshData::Validate(size_t maxVertices, size_t maxTriangles) const {
  if (positions.empty() || positions.size() % 3 != 0) return "mesh has no vertex positions";
  size_t const vc = VertexCount();
  if (vc > maxVertices) return "mesh has more than " + std::to_string(maxVertices) + " vertices";
  if (!normals.empty() && normals.size() != positions.size()) return "normal count does not match vertex count";
  if (!uv0.empty() && uv0.size() != vc * 2) return "UV count does not match vertex count";
  for (float f : positions)
    if (!std::isfinite(f)) return "mesh has non-finite positions";
  size_t tris = 0;
  for (auto const& s : submeshes) {
    if (s.size() % 3 != 0) return "submesh index count is not a multiple of 3";
    for (uint32_t i : s)
      if (i >= vc) return "triangle index out of range";
    tris += s.size() / 3;
  }
  if (tris == 0) return "mesh has no triangles";
  if (tris > maxTriangles) return "mesh has more than " + std::to_string(maxTriangles) + " triangles";
  return {};
}

namespace {

json::Value FloatArray(std::vector<float> const& v) {
  json::Array a;
  a.reserve(v.size());
  for (float f : v) a.emplace_back(f);
  return json::Value(std::move(a));
}

bool ReadFloats(json::Value const* v, std::vector<float>& out) {
  if (v == nullptr) return true;
  if (!v->IsArray()) return false;
  out.reserve(v->AsArray().size());
  for (auto const& x : v->AsArray()) {
    if (!x.IsNumber()) return false;
    out.push_back(static_cast<float>(x.AsNumber()));
  }
  return true;
}

json::Value ColorJson(Color const& c) { return json::Value(json::Array{c.r, c.g, c.b, c.a}); }

std::optional<Color> ColorFrom(json::Value const* v) {
  if (v == nullptr || !v->IsArray() || v->AsArray().size() != 4) return std::nullopt;
  auto const& a = v->AsArray();
  return Color{static_cast<float>(a[0].AsNumber()), static_cast<float>(a[1].AsNumber()),
               static_cast<float>(a[2].AsNumber()), static_cast<float>(a[3].AsNumber())};
}

json::Value MaterialJson(MaterialInfo const& m) {
  json::Value o = json::Value::MakeObject();
  o.Set("name", m.name);
  o.Set("shader", m.shader);
  o.Set("color", m.color ? ColorJson(*m.color) : json::Value());
  o.Set("mainTextureName", m.mainTextureName);
  o.Set("mainTextureReadable", m.mainTextureReadable);
  o.Set("mainTexturePng", m.mainTexturePng.empty() ? json::Value() : json::Value(hash::Base64Encode(m.mainTexturePng)));
  o.Set("mainTextureDownscaled", m.mainTextureDownscaled);
  return o;
}

MaterialInfo MaterialFrom(json::Value const& v) {
  MaterialInfo m;
  m.name = v.GetString("name").value_or("");
  m.shader = v.GetString("shader").value_or("");
  m.color = ColorFrom(v.Find("color"));
  m.mainTextureName = v.GetString("mainTextureName").value_or("");
  if (auto const* r = v.Find("mainTextureReadable")) m.mainTextureReadable = r->AsBool();
  if (auto png = v.GetString("mainTexturePng")) m.mainTexturePng = hash::Base64Decode(*png).value_or("");
  if (auto const* d = v.Find("mainTextureDownscaled")) m.mainTextureDownscaled = d->AsBool();
  return m;
}

json::Value Vec3Json(std::optional<index::Vec3> const& v) {
  if (!v) return json::Value();
  return json::Value(json::Array{v->x, v->y, v->z});
}

std::optional<index::Vec3> Vec3From(json::Value const* v) {
  if (v == nullptr || !v->IsArray() || v->AsArray().size() != 3) return std::nullopt;
  auto const& a = v->AsArray();
  return index::Vec3{static_cast<float>(a[0].AsNumber()), static_cast<float>(a[1].AsNumber()),
                     static_cast<float>(a[2].AsNumber())};
}

json::Value HandJson(HandSource const& h) {
  json::Value o = json::Value::MakeObject();
  o.Set("assetPath", h.assetPath);
  o.Set("prefabFound", h.prefabFound);
  o.Set("rendererCount", static_cast<uint64_t>(h.rendererCount));
  json::Value mats = json::Value::MakeArray();
  for (auto const& m : h.materials) mats.Push(MaterialJson(m));
  o.Set("materials", std::move(mats));
  json::Value parts = json::Value::MakeArray();
  for (auto const& p : h.parts) {
    json::Value po = json::Value::MakeObject();
    po.Set("name", p.name);
    po.Set("skinned", p.skinned);
    json::Value idx = json::Value::MakeArray();
    for (int i : p.materialIndices) idx.Push(i);
    po.Set("materialIndices", std::move(idx));
    po.Set("mesh", ToJson(p.mesh));
    parts.Push(std::move(po));
  }
  o.Set("parts", std::move(parts));
  json::Value skipped = json::Value::MakeArray();
  for (auto const& s : h.skippedRenderers) skipped.Push(s);
  o.Set("skippedRenderers", std::move(skipped));
  return o;
}

std::optional<HandSource> HandFrom(json::Value const* v, std::string& error) {
  if (v == nullptr || v->IsNull()) return std::nullopt;
  HandSource h;
  h.assetPath = v->GetString("assetPath").value_or("");
  if (auto const* f = v->Find("prefabFound")) h.prefabFound = f->AsBool();
  h.rendererCount = static_cast<size_t>(v->GetNumber("rendererCount").value_or(0));
  if (auto const* mats = v->Find("materials"))
    for (auto const& m : mats->AsArray()) h.materials.push_back(MaterialFrom(m));
  if (auto const* parts = v->Find("parts")) {
    for (auto const& p : parts->AsArray()) {
      MeshPart part;
      part.name = p.GetString("name").value_or("");
      if (auto const* s = p.Find("skinned")) part.skinned = s->AsBool();
      if (auto const* idx = p.Find("materialIndices"))
        for (auto const& i : idx->AsArray()) part.materialIndices.push_back(static_cast<int>(i.AsNumber(-1)));
      auto const* mesh = p.Find("mesh");
      if (mesh == nullptr) {
        error = "part '" + part.name + "' has no mesh";
        return std::nullopt;
      }
      auto m = MeshFromJson(*mesh, error);
      if (!m) return std::nullopt;
      part.mesh = std::move(*m);
      h.parts.push_back(std::move(part));
    }
  }
  if (auto const* skipped = v->Find("skippedRenderers"))
    for (auto const& s : skipped->AsArray()) h.skippedRenderers.push_back(s.AsString());
  return h;
}

json::Value TrailJson(TrailSource const& t) {
  json::Value o = json::Value::MakeObject();
  o.Set("asset", t.assignment.asset);
  o.Set("topPos", Vec3Json(t.assignment.topPos));
  o.Set("bottomPos", Vec3Json(t.assignment.bottomPos));
  o.Set("duration", t.assignment.duration ? json::Value(*t.assignment.duration) : json::Value());
  o.Set("samplingFrequency",
        t.assignment.samplingFrequency ? json::Value(*t.assignment.samplingFrequency) : json::Value());
  o.Set("granularity", t.assignment.granularity ? json::Value(*t.assignment.granularity) : json::Value());
  o.Set("materialFound", t.materialFound);
  o.Set("material", t.material ? MaterialJson(*t.material) : json::Value());
  return o;
}

std::optional<TrailSource> TrailFrom(json::Value const* v) {
  if (v == nullptr || v->IsNull()) return std::nullopt;
  TrailSource t;
  t.assignment.asset = v->GetString("asset").value_or("");
  t.assignment.topPos = Vec3From(v->Find("topPos"));
  t.assignment.bottomPos = Vec3From(v->Find("bottomPos"));
  if (auto d = v->GetNumber("duration")) t.assignment.duration = static_cast<float>(*d);
  if (auto s = v->GetNumber("samplingFrequency")) t.assignment.samplingFrequency = static_cast<int>(*s);
  if (auto g = v->GetNumber("granularity")) t.assignment.granularity = static_cast<int>(*g);
  if (auto const* f = v->Find("materialFound")) t.materialFound = f->AsBool();
  if (auto const* m = v->Find("material"); m != nullptr && m->IsObject()) t.material = MaterialFrom(*m);
  return t;
}

}  // namespace

json::Value ToJson(MeshData const& m) {
  json::Value o = json::Value::MakeObject();
  o.Set("name", m.name);
  o.Set("positions", FloatArray(m.positions));
  o.Set("normals", FloatArray(m.normals));
  o.Set("uv0", FloatArray(m.uv0));
  json::Value subs = json::Value::MakeArray();
  for (auto const& s : m.submeshes) {
    json::Array a;
    a.reserve(s.size());
    for (uint32_t i : s) a.emplace_back(i);
    subs.Push(json::Value(std::move(a)));
  }
  o.Set("submeshes", std::move(subs));
  return o;
}

std::optional<MeshData> MeshFromJson(json::Value const& v, std::string& error) {
  MeshData m;
  m.name = v.GetString("name").value_or("");
  if (!ReadFloats(v.Find("positions"), m.positions) || !ReadFloats(v.Find("normals"), m.normals) ||
      !ReadFloats(v.Find("uv0"), m.uv0)) {
    error = "mesh '" + m.name + "' has non-numeric attributes";
    return std::nullopt;
  }
  if (auto const* subs = v.Find("submeshes")) {
    for (auto const& s : subs->AsArray()) {
      std::vector<uint32_t> idx;
      for (auto const& i : s.AsArray()) {
        double d = i.AsNumber(-1);
        if (d < 0 || d > 4294967295.0) {
          error = "mesh '" + m.name + "' has an invalid index";
          return std::nullopt;
        }
        idx.push_back(static_cast<uint32_t>(d));
      }
      m.submeshes.push_back(std::move(idx));
    }
  }
  return m;
}

json::Value SaberSource::ToJson() const {
  json::Value o = json::Value::MakeObject();
  o.Set("format", "vtr-saber-source/1");
  o.Set("mapFolderName", mapFolderName);
  o.Set("songName", songName);
  o.Set("bundleFile", bundleFile);
  o.Set("bundleSha256", bundleSha256);
  o.Set("bundleOrigin", bundleOrigin);
  o.Set("left", left ? HandJson(*left) : json::Value());
  o.Set("right", right ? HandJson(*right) : json::Value());
  o.Set("leftTrail", leftTrail ? TrailJson(*leftTrail) : json::Value());
  o.Set("rightTrail", rightTrail ? TrailJson(*rightTrail) : json::Value());
  o.Set("extraction", extraction.ToJson());
  return o;
}

std::optional<SaberSource> SaberSource::FromJson(json::Value const& v, std::string& error) {
  if (v.GetString("format").value_or("") != "vtr-saber-source/1") {
    error = "not a vtr-saber-source/1 document";
    return std::nullopt;
  }
  SaberSource s;
  s.mapFolderName = v.GetString("mapFolderName").value_or("");
  s.songName = v.GetString("songName").value_or("");
  s.bundleFile = v.GetString("bundleFile").value_or("");
  s.bundleSha256 = v.GetString("bundleSha256").value_or("");
  s.bundleOrigin = v.GetString("bundleOrigin").value_or("");
  s.left = HandFrom(v.Find("left"), error);
  if (!error.empty()) return std::nullopt;
  s.right = HandFrom(v.Find("right"), error);
  if (!error.empty()) return std::nullopt;
  s.leftTrail = TrailFrom(v.Find("leftTrail"));
  s.rightTrail = TrailFrom(v.Find("rightTrail"));
  return s;
}

}  // namespace vtr
