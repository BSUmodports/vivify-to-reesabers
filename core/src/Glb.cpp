#include "vtr/Glb.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

#include "vtr/Json.hpp"

namespace vtr::glb {

namespace {

constexpr uint32_t kMagic = 0x46546C67;  // "glTF"
constexpr uint32_t kJson = 0x4E4F534A;   // "JSON"
constexpr uint32_t kBin = 0x004E4942;    // "BIN\0"

void PutU32(std::string& s, uint32_t v) {
  for (int i = 0; i < 4; i++) s.push_back(static_cast<char>((v >> (8 * i)) & 0xFF));
}

uint32_t GetU32(std::string const& s, size_t at) {
  uint32_t v = 0;
  for (int i = 0; i < 4; i++) v |= static_cast<uint32_t>(static_cast<unsigned char>(s[at + i])) << (8 * i);
  return v;
}

void Align4(std::string& s, char pad) {
  while (s.size() % 4) s.push_back(pad);
}

template <typename T>
void Append(std::string& bin, T const* data, size_t count) {
  bin.append(reinterpret_cast<char const*>(data), count * sizeof(T));
}

}  // namespace

std::string Write(std::vector<Primitive> const& primitives, std::string const& meshName) {
  std::string bin;
  json::Value accessors = json::Value::MakeArray();
  json::Value views = json::Value::MakeArray();
  json::Value materials = json::Value::MakeArray();
  json::Value prims = json::Value::MakeArray();

  auto addView = [&](size_t offset, size_t length, int target) {
    json::Value v = json::Value::MakeObject();
    v.Set("buffer", 0);
    v.Set("byteOffset", static_cast<uint64_t>(offset));
    v.Set("byteLength", static_cast<uint64_t>(length));
    v.Set("target", target);
    views.Push(std::move(v));
    return static_cast<int>(views.AsArray().size() - 1);
  };

  for (auto const& p : primitives) {
    MeshData const& m = *p.mesh;
    auto const& tri = m.submeshes.at(p.submesh);
    // Compact: write only the vertices this submesh uses, so each primitive is
    // self-contained and unused vertices do not inflate the file.
    std::vector<int64_t> remap(m.VertexCount(), -1);
    std::vector<uint32_t> used;
    for (uint32_t i : tri)
      if (remap[i] < 0) {
        remap[i] = static_cast<int64_t>(used.size());
        used.push_back(i);
      }
    std::vector<float> pos, nrm, uv;
    float mn[3] = {std::numeric_limits<float>::max(), std::numeric_limits<float>::max(),
                   std::numeric_limits<float>::max()};
    float mx[3] = {-mn[0], -mn[1], -mn[2]};
    bool const hasN = !m.normals.empty();
    bool const hasUv = !m.uv0.empty();
    for (uint32_t i : used) {
      float v[3] = {-m.positions[i * 3], m.positions[i * 3 + 1], m.positions[i * 3 + 2]};
      for (int k = 0; k < 3; k++) {
        pos.push_back(v[k]);
        mn[k] = std::min(mn[k], v[k]);
        mx[k] = std::max(mx[k], v[k]);
      }
      if (hasN) {
        float n[3] = {-m.normals[i * 3], m.normals[i * 3 + 1], m.normals[i * 3 + 2]};
        float len = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        if (len < 1e-8f) n[0] = 0, n[1] = 1, n[2] = 0, len = 1;  // glTF requires unit normals
        for (float c : n) nrm.push_back(c / len);
      }
      if (hasUv) {
        uv.push_back(m.uv0[i * 2]);
        uv.push_back(1.0f - m.uv0[i * 2 + 1]);  // glTF UV origin is top-left
      }
    }
    std::vector<uint32_t> idx;
    idx.reserve(tri.size());
    for (size_t t = 0; t + 2 < tri.size(); t += 3) {  // reverse winding for the X flip
      idx.push_back(static_cast<uint32_t>(remap[tri[t]]));
      idx.push_back(static_cast<uint32_t>(remap[tri[t + 2]]));
      idx.push_back(static_cast<uint32_t>(remap[tri[t + 1]]));
    }

    json::Value attrs = json::Value::MakeObject();
    auto addAccessor = [&](int view, int componentType, size_t count, char const* type) {
      json::Value a = json::Value::MakeObject();
      a.Set("bufferView", view);
      a.Set("componentType", componentType);
      a.Set("count", static_cast<uint64_t>(count));
      a.Set("type", type);
      accessors.Push(std::move(a));
      return static_cast<int>(accessors.AsArray().size() - 1);
    };

    size_t off = bin.size();
    Append(bin, pos.data(), pos.size());
    int posAcc = addAccessor(addView(off, pos.size() * 4, 34962), 5126, used.size(), "VEC3");
    accessors.MutArray()[posAcc].Set("min", json::Value(json::Array{mn[0], mn[1], mn[2]}));
    accessors.MutArray()[posAcc].Set("max", json::Value(json::Array{mx[0], mx[1], mx[2]}));
    attrs.Set("POSITION", posAcc);
    if (hasN) {
      off = bin.size();
      Append(bin, nrm.data(), nrm.size());
      attrs.Set("NORMAL", addAccessor(addView(off, nrm.size() * 4, 34962), 5126, used.size(), "VEC3"));
    }
    if (hasUv) {
      off = bin.size();
      Append(bin, uv.data(), uv.size());
      attrs.Set("TEXCOORD_0", addAccessor(addView(off, uv.size() * 4, 34962), 5126, used.size(), "VEC2"));
    }
    off = bin.size();
    Append(bin, idx.data(), idx.size());
    int idxAcc = addAccessor(addView(off, idx.size() * 4, 34963), 5125, idx.size(), "SCALAR");

    json::Value mat = json::Value::MakeObject();
    mat.Set("name", p.materialName.empty() ? std::string("Material") : p.materialName);
    json::Value pbr = json::Value::MakeObject();
    auto clamp01 = [](float f) { return std::clamp(std::isfinite(f) ? f : 1.0f, 0.0f, 1.0f); };
    pbr.Set("baseColorFactor", json::Value(json::Array{clamp01(p.baseColor.r), clamp01(p.baseColor.g),
                                                       clamp01(p.baseColor.b), clamp01(p.baseColor.a)}));
    pbr.Set("metallicFactor", 0.0);
    pbr.Set("roughnessFactor", 0.5);
    mat.Set("pbrMetallicRoughness", std::move(pbr));
    mat.Set("doubleSided", false);
    materials.Push(std::move(mat));

    json::Value prim = json::Value::MakeObject();
    prim.Set("attributes", std::move(attrs));
    prim.Set("indices", idxAcc);
    prim.Set("material", static_cast<int>(materials.AsArray().size() - 1));
    prim.Set("mode", 4);
    prims.Push(std::move(prim));
  }

  json::Value doc = json::Value::MakeObject();
  json::Value asset = json::Value::MakeObject();
  asset.Set("version", "2.0");
  asset.Set("generator", "VTR (Vivify to ReeSabers)");
  doc.Set("asset", std::move(asset));
  doc.Set("scene", 0);
  json::Value scene = json::Value::MakeObject();
  scene.Set("nodes", json::Value(json::Array{0}));
  doc.Set("scenes", json::Value(json::Array{std::move(scene)}));
  json::Value node = json::Value::MakeObject();
  node.Set("name", meshName);
  node.Set("mesh", 0);
  doc.Set("nodes", json::Value(json::Array{std::move(node)}));
  json::Value mesh = json::Value::MakeObject();
  mesh.Set("name", meshName);
  mesh.Set("primitives", std::move(prims));
  doc.Set("meshes", json::Value(json::Array{std::move(mesh)}));
  doc.Set("materials", std::move(materials));
  doc.Set("accessors", std::move(accessors));
  doc.Set("bufferViews", std::move(views));
  json::Value buffer = json::Value::MakeObject();
  buffer.Set("byteLength", static_cast<uint64_t>(bin.size()));
  doc.Set("buffers", json::Value(json::Array{std::move(buffer)}));

  std::string js = json::Write(doc, false);
  Align4(js, ' ');
  Align4(bin, '\0');
  std::string out;
  PutU32(out, kMagic);
  PutU32(out, 2);
  PutU32(out, static_cast<uint32_t>(12 + 8 + js.size() + 8 + bin.size()));
  PutU32(out, static_cast<uint32_t>(js.size()));
  PutU32(out, kJson);
  out += js;
  PutU32(out, static_cast<uint32_t>(bin.size()));
  PutU32(out, kBin);
  out += bin;
  return out;
}

std::optional<Summary> Inspect(std::string const& bytes, std::string& error) {
  if (bytes.size() < 28 || GetU32(bytes, 0) != kMagic || GetU32(bytes, 4) != 2) {
    error = "not a glTF 2.0 binary";
    return std::nullopt;
  }
  if (GetU32(bytes, 8) != bytes.size()) {
    error = "glb length field does not match file size";
    return std::nullopt;
  }
  uint32_t jsonLen = GetU32(bytes, 12);
  if (GetU32(bytes, 16) != kJson || 20ull + jsonLen + 8 > bytes.size()) {
    error = "glb JSON chunk is malformed";
    return std::nullopt;
  }
  size_t binAt = 20 + jsonLen;
  uint32_t binLen = GetU32(bytes, binAt);
  if (GetU32(bytes, binAt + 4) != kBin || binAt + 8 + binLen > bytes.size()) {
    error = "glb BIN chunk is malformed";
    return std::nullopt;
  }
  auto parsed = json::Parse(std::string_view(bytes).substr(20, jsonLen));
  if (!parsed.value) {
    error = "glb JSON: " + parsed.error;
    return std::nullopt;
  }
  auto const& doc = *parsed.value;
  auto const& views = doc.Find("bufferViews") ? doc.Find("bufferViews")->AsArray() : json::Array{};
  auto const& accessors = doc.Find("accessors") ? doc.Find("accessors")->AsArray() : json::Array{};
  for (auto const& v : views) {
    double end = v.GetNumber("byteOffset").value_or(0) + v.GetNumber("byteLength").value_or(0);
    if (end > binLen) {
      error = "bufferView exceeds BIN chunk";
      return std::nullopt;
    }
  }
  auto componentSize = [](int t) { return t == 5126 || t == 5125 ? 4 : (t == 5123 || t == 5122 ? 2 : 1); };
  auto typeCount = [](std::string const& t) { return t == "VEC3" ? 3 : (t == "VEC2" ? 2 : (t == "VEC4" ? 4 : 1)); };
  for (auto const& a : accessors) {
    size_t view = static_cast<size_t>(a.GetNumber("bufferView").value_or(-1));
    if (view >= views.size()) {
      error = "accessor references a missing bufferView";
      return std::nullopt;
    }
    double need = a.GetNumber("count").value_or(0) * componentSize(static_cast<int>(a.GetNumber("componentType").value_or(0))) *
                  typeCount(a.GetString("type").value_or(""));
    if (need > views[view].GetNumber("byteLength").value_or(0)) {
      error = "accessor exceeds its bufferView";
      return std::nullopt;
    }
  }
  Summary s;
  if (auto const* meshes = doc.Find("meshes")) {
    for (auto const& mesh : meshes->AsArray()) {
      if (auto const* prims = mesh.Find("primitives")) {
        for (auto const& p : prims->AsArray()) {
          s.primitives++;
          size_t idx = static_cast<size_t>(p.GetNumber("indices").value_or(-1));
          if (idx < accessors.size()) s.triangles += static_cast<size_t>(accessors[idx].GetNumber("count").value_or(0)) / 3;
          if (auto const* attrs = p.Find("attributes")) {
            size_t pa = static_cast<size_t>(attrs->GetNumber("POSITION").value_or(-1));
            if (pa >= accessors.size()) {
              error = "primitive has no POSITION accessor";
              return std::nullopt;
            }
            s.vertices += static_cast<size_t>(accessors[pa].GetNumber("count").value_or(0));
          }
        }
      }
    }
  }
  if (s.primitives == 0) {
    error = "glb has no primitives";
    return std::nullopt;
  }
  return s;
}

}  // namespace vtr::glb
