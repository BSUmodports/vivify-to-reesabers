#include "vtr/BundleSaber.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <optional>
#include <set>

#include "vtr/Hash.hpp"
#include "vtr/Png.hpp"
#include "vtr/TextureDecode.hpp"
#include "vtr/UnityAssets.hpp"
#include "vtr/UnityBundle.hpp"

namespace vtr {

namespace {

using unity::AssetFile;
using unity::ObjectRef;
using unity::Value;

constexpr size_t kMaxVertices = 2'000'000;
constexpr size_t kMaxRenderers = 512;
constexpr size_t kMaxNodes = 512;
constexpr size_t kMaxClips = 8;
constexpr int kMaxSamples = 241;  // 8 s at 30 samples per second
constexpr uint32_t kMaxTextureSize = 1024;
constexpr int64_t kMaxTexturePixels = 4096ll * 4096ll;

using Mat4 = std::array<float, 16>;  // column-major
using Q = std::array<float, 4>;
using V3 = std::array<float, 3>;

Mat4 Identity() { return {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}; }

Mat4 Multiply(Mat4 const& a, Mat4 const& b) {
  Mat4 r{};
  for (int c = 0; c < 4; c++)
    for (int row = 0; row < 4; row++) {
      float s = 0;
      for (int k = 0; k < 4; k++) s += a[k * 4 + row] * b[c * 4 + k];
      r[c * 4 + row] = s;
    }
  return r;
}

Mat4 Trs(V3 t, Q q, V3 s) {
  float x = q[0], y = q[1], z = q[2], w = q[3];
  float xx = x * x, yy = y * y, zz = z * z, xy = x * y, xz = x * z, yz = y * z, wx = w * x, wy = w * y, wz = w * z;
  Mat4 m = Identity();
  m[0] = (1 - 2 * (yy + zz)) * s[0];
  m[1] = (2 * (xy + wz)) * s[0];
  m[2] = (2 * (xz - wy)) * s[0];
  m[4] = (2 * (xy - wz)) * s[1];
  m[5] = (1 - 2 * (xx + zz)) * s[1];
  m[6] = (2 * (yz + wx)) * s[1];
  m[8] = (2 * (xz + wy)) * s[2];
  m[9] = (2 * (yz - wx)) * s[2];
  m[10] = (1 - 2 * (xx + yy)) * s[2];
  m[12] = t[0];
  m[13] = t[1];
  m[14] = t[2];
  return m;
}

Q QMul(Q a, Q b) {
  return {a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1], a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
          a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3], a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]};
}

V3 Rotate(Q q, V3 v) {
  Q p{v[0], v[1], v[2], 0};
  Q r = QMul(QMul(q, p), Q{-q[0], -q[1], -q[2], q[3]});
  return {r[0], r[1], r[2]};
}

// Unity's Quaternion.Euler (degrees; Z, then X, then Y).
Q Euler(V3 deg) {
  constexpr float kRad = 3.14159265358979f / 180.0f;
  auto axis = [](int i, float a) {
    Q q{0, 0, 0, std::cos(a / 2)};
    q[i] = std::sin(a / 2);
    return q;
  };
  return QMul(QMul(axis(1, deg[1] * kRad), axis(0, deg[0] * kRad)), axis(2, deg[2] * kRad));
}

Q Normalize(Q q) {
  float l = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
  if (!(l > 1e-8f)) return {0, 0, 0, 1};
  return {q[0] / l, q[1] / l, q[2] / l, q[3] / l};
}

V3 Vec3(Value const& v, V3 fallback = {0, 0, 0}) {
  if (v.IsNull()) return fallback;
  return {static_cast<float>(v["x"].Num()), static_cast<float>(v["y"].Num()), static_cast<float>(v["z"].Num())};
}

Q Quat(Value const& v) {
  if (v.IsNull()) return {0, 0, 0, 1};
  return {static_cast<float>(v["x"].Num()), static_cast<float>(v["y"].Num()), static_cast<float>(v["z"].Num()),
          static_cast<float>(v["w"].Num(1))};
}

std::string RendererClassName(int32_t classId) {
  switch (classId) {
    case 96: return "TrailRenderer";
    case 120: return "LineRenderer";
    case 199: return "ParticleSystemRenderer";
    case 212: return "SpriteRenderer";
    case 227: return "BillboardRenderer";
    case 1971053207: return "SpriteShapeRenderer";
    case 483693784: return "TilemapRenderer";
    default: return "Renderer (class " + std::to_string(classId) + ")";
  }
}

std::string Lower(std::string s) {
  for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

bool IsRendererClass(int32_t c) {
  return c == unity::kClassMeshRenderer || c == unity::kClassSkinnedMeshRenderer || c == 96 || c == 120 || c == 199 ||
         c == 212 || c == 227 || c == 1971053207 || c == 483693784;
}

// Texture properties whose pixels VTR embeds (they have a ReeSabers slot).
bool WantsPixels(std::string const& property) {
  static char const* const kSlots[] = {"_MainTex",     "_BaseMap", "_MainTexture", "_Albedo",      "_BumpMap",
                                       "_NormalMap",   "_Normal",  "_EmissionMap", "_GlowMap",     "_EmissionTex",
                                       "_MetallicGlossMap", "_MetallicMap"};
  for (char const* k : kSlots)
    if (property == k) return true;
  return false;
}

// Unity's built-in primitive meshes (Library/unity default resources), which
// a bundle references but does not contain. Same sizes and orientation as
// Unity's; tessellation may differ slightly.
std::optional<MeshData> BuiltinMesh(int64_t pathId) {
  MeshData m;
  constexpr float kPi = 3.14159265358979f;
  auto vert = [&](float x, float y, float z, float nx, float ny, float nz, float u, float v) {
    m.positions.insert(m.positions.end(), {x, y, z});
    m.normals.insert(m.normals.end(), {nx, ny, nz});
    m.uv0.insert(m.uv0.end(), {u, v});
    return static_cast<uint32_t>(m.positions.size() / 3 - 1);
  };
  std::vector<uint32_t> tris;
  // Quad facing `n` (needs cross(a, b) = -n) with corners c +- a +- b.
  auto quad = [&](std::array<float, 3> c, std::array<float, 3> a, std::array<float, 3> b, std::array<float, 3> n) {
    uint32_t i0 = vert(c[0] - a[0] - b[0], c[1] - a[1] - b[1], c[2] - a[2] - b[2], n[0], n[1], n[2], 0, 0);
    uint32_t i1 = vert(c[0] + a[0] - b[0], c[1] + a[1] - b[1], c[2] + a[2] - b[2], n[0], n[1], n[2], 1, 0);
    uint32_t i2 = vert(c[0] + a[0] + b[0], c[1] + a[1] + b[1], c[2] + a[2] + b[2], n[0], n[1], n[2], 1, 1);
    uint32_t i3 = vert(c[0] - a[0] + b[0], c[1] - a[1] + b[1], c[2] - a[2] + b[2], n[0], n[1], n[2], 0, 1);
    // Unity (left-handed) front faces are clockwise seen from the normal.
    tris.insert(tris.end(), {i0, i2, i1, i0, i3, i2});
  };
  switch (pathId) {
    case 10202:  // Cube, 1 m
      m.name = "Cube";
      quad({0, 0, 0.5f}, {-0.5f, 0, 0}, {0, 0.5f, 0}, {0, 0, 1});
      quad({0, 0, -0.5f}, {0.5f, 0, 0}, {0, 0.5f, 0}, {0, 0, -1});
      quad({0.5f, 0, 0}, {0, 0, 0.5f}, {0, 0.5f, 0}, {1, 0, 0});
      quad({-0.5f, 0, 0}, {0, 0, -0.5f}, {0, 0.5f, 0}, {-1, 0, 0});
      quad({0, 0.5f, 0}, {0.5f, 0, 0}, {0, 0, 0.5f}, {0, 1, 0});
      quad({0, -0.5f, 0}, {0.5f, 0, 0}, {0, 0, -0.5f}, {0, -1, 0});
      break;
    case 10210:  // Quad, 1 m, facing -Z
      m.name = "Quad";
      quad({0, 0, 0}, {0.5f, 0, 0}, {0, 0.5f, 0}, {0, 0, -1});
      break;
    case 10209: {  // Plane, 10 m, 10x10 cells, facing +Y
      m.name = "Plane";
      for (int z = 0; z <= 10; z++)
        for (int x = 0; x <= 10; x++) vert(5.0f - x, 0, 5.0f - z, 0, 1, 0, x / 10.0f, z / 10.0f);
      for (uint32_t z = 0; z < 10; z++)
        for (uint32_t x = 0; x < 10; x++) {
          uint32_t a = z * 11 + x, b = a + 1, c = a + 11, d = c + 1;
          tris.insert(tris.end(), {a, c, b, b, c, d});
        }
      break;
    }
    case 10207:    // Sphere, radius 0.5
    case 10208:    // Capsule, radius 0.5, height 2
    case 10206: {  // Cylinder, radius 0.5, height 2
      int const seg = 24;
      bool const cylinder = pathId == 10206;
      m.name = pathId == 10207 ? "Sphere" : cylinder ? "Cylinder" : "Capsule";
      // Rings from top to bottom: (y, radius, normal y, normal radial).
      std::vector<std::array<float, 4>> rings;
      if (cylinder) {
        rings = {{1, 0.5f, 0, 1}, {-1, 0.5f, 0, 1}};
      } else {
        float half = pathId == 10208 ? 0.5f : 0.0f;
        for (int i = 0; i <= 8; i++) {  // top hemisphere
          float a = kPi / 2 * (1 - i / 8.0f);
          rings.push_back({half + 0.5f * std::sin(a), 0.5f * std::cos(a), std::sin(a), std::cos(a)});
        }
        for (int i = 1; i <= 8; i++) {  // bottom hemisphere
          float a = -kPi / 2 * (i / 8.0f);
          rings.push_back({-half + 0.5f * std::sin(a), 0.5f * std::cos(a), std::sin(a), std::cos(a)});
        }
      }
      uint32_t first = 0;
      for (size_t r = 0; r < rings.size(); r++)
        for (int k = 0; k <= seg; k++) {
          float a = 2 * kPi * k / seg;
          float cx = std::cos(a), sz = std::sin(a);
          auto const& g = rings[r];
          uint32_t i = vert(g[1] * cx, g[0], g[1] * sz, g[3] * cx, g[2], g[3] * sz, static_cast<float>(k) / seg,
                            1.0f - static_cast<float>(r) / static_cast<float>(rings.size() - 1));
          if (r == 0 && k == 0) first = i;
        }
      for (uint32_t r = 0; r + 1 < rings.size(); r++)
        for (uint32_t k = 0; k < static_cast<uint32_t>(seg); k++) {
          uint32_t a = first + r * (seg + 1) + k, b = a + 1, c = a + seg + 1, d = c + 1;
          tris.insert(tris.end(), {a, b, c, b, d, c});
        }
      if (cylinder)
        for (float y : {1.0f, -1.0f}) {  // caps
          uint32_t centre = vert(0, y, 0, 0, y, 0, 0.5f, 0.5f);
          uint32_t ring = static_cast<uint32_t>(m.positions.size() / 3);
          for (int k = 0; k <= seg; k++) {
            float a = 2 * kPi * k / seg;
            vert(0.5f * std::cos(a), y, 0.5f * std::sin(a), 0, y, 0, 0.5f + 0.5f * std::cos(a), 0.5f + 0.5f * std::sin(a));
          }
          for (uint32_t k = 0; k < static_cast<uint32_t>(seg); k++) {
            if (y > 0) tris.insert(tris.end(), {centre, ring + k + 1, ring + k});
            else tris.insert(tris.end(), {centre, ring + k, ring + k + 1});
          }
        }
      break;
    }
    default:
      return std::nullopt;
  }
  m.submeshes.push_back(std::move(tris));
  return m;
}

// ---------------------------------------------------------------------------
// The reader: one per bundle.
// ---------------------------------------------------------------------------
class Extractor {
 public:
  Extractor(AssetFile const& file, BundleExtractOptions const& options, Report& report)
      : f_(file), opt_(options), report_(report) {}

  void Step(std::string const& s) const {
    if (opt_.step) opt_.step(s);
  }

  std::optional<Value> Read(ObjectRef ref, std::vector<std::string> const* only = nullptr) const {
    std::string error;
    auto v = f_.Read(ref, error, only);
    if (!v && !error.empty()) last_ = error;
    return v;
  }

  // ---- textures ----
  std::string TextureToPng(ObjectRef ref, std::string& name, bool& downscaled, std::string& why, std::string* trailNote,
                           std::string* opacityPng = nullptr) {
    downscaled = false;
    int32_t cls = f_.ClassOf(ref);
    if (cls != unity::kClassTexture2D) {
      why = "not a 2D texture";
      return {};
    }
    auto tex = Read(ref);
    if (!tex) {
      why = "texture could not be read (" + last_ + ")";
      return {};
    }
    name = (*tex)["m_Name"].Str();
    int w = static_cast<int>((*tex)["m_Width"].Int()), h = static_cast<int>((*tex)["m_Height"].Int());
    if (w <= 0 || h <= 0 || static_cast<int64_t>(w) * h > kMaxTexturePixels) {
      why = "texture size " + std::to_string(w) + "x" + std::to_string(h) + " is out of range";
      return {};
    }
    int32_t format = static_cast<int32_t>((*tex)["m_TextureFormat"].Int());
    std::string const* data = &(*tex)["image data"].s;
    std::string streamed;
    if (data->empty()) {
      Value const& sd = (*tex)["m_StreamData"];
      uint64_t size = static_cast<uint64_t>(sd["size"].Int());
      if (size == 0) {
        why = "texture has no pixel data";
        return {};
      }
      std::string error;
      if (!f_.ReadResource(sd["path"].Str(), static_cast<uint64_t>(sd["offset"].Int()), size, streamed, error)) {
        why = error;
        return {};
      }
      data = &streamed;
    }
    std::vector<uint8_t> decoded;
    std::string error;
    if (!texdecode::DecodeUnityTexture(format, reinterpret_cast<uint8_t const*>(data->data()), data->size(), w, h,
                                       decoded, error)) {
      why = error;
      return {};
    }
    // Unity rows run bottom to top; PNG rows top to bottom.
    std::string rgba(static_cast<size_t>(w) * h * 4, '\0');
    for (int y = 0; y < h; y++)
      std::memcpy(rgba.data() + static_cast<size_t>(h - 1 - y) * w * 4, decoded.data() + static_cast<size_t>(y) * w * 4,
                  static_cast<size_t>(w) * 4);
    uint32_t ow = static_cast<uint32_t>(w), oh = static_cast<uint32_t>(h);
    std::string small;
    if (png::Downscale(ow, oh, reinterpret_cast<uint8_t const*>(rgba.data()), kMaxTextureSize, ow, oh, small)) {
      rgba.swap(small);
      downscaled = true;
    }
    if (trailNote != nullptr) {
      switch (png::PrepareTrailTexture(rgba)) {
        case png::TrailTextureFix::Invisible:
          *trailNote = "it is transparent or black, which would hide the trail in ReeSabers";
          why = *trailNote;
          return {};
        case png::TrailTextureFix::AlphaFromBrightness:
          *trailNote = "it had no usable alpha (made for additive blending), so alpha was taken from brightness";
          break;
        case png::TrailTextureFix::Unchanged:
          break;
      }
      if (opt_.relayTrailTextures) {
        png::RelayTrailForReeSabers(rgba, ow, oh);
        *trailNote += std::string(trailNote->empty() ? "" : "; ") + "turned to ReeSabers' trail texture layout";
      }
      if (int turns = ((opt_.trailTextureTurns % 4) + 4) % 4) {
        png::RotateCcw(rgba, ow, oh, turns);
        *trailNote += std::string(trailNote->empty() ? "" : "; ") + "turned " + std::to_string(turns * 90) +
                      " degrees counter-clockwise";
      }
      if (opt_.trailMirrorX || opt_.trailMirrorY) {
        png::Mirror(rgba, ow, oh, opt_.trailMirrorX, opt_.trailMirrorY);
        *trailNote += std::string(trailNote->empty() ? "" : "; ") + "mirrored" + (opt_.trailMirrorX ? " left-right" : "") +
                      (opt_.trailMirrorX && opt_.trailMirrorY ? " and" : "") + (opt_.trailMirrorY ? " top-bottom" : "");
      }
      if (opacityPng != nullptr) {
        std::string grey = png::AlphaAsGrey(rgba);
        *opacityPng = png::EncodeRgba(ow, oh, reinterpret_cast<uint8_t const*>(grey.data()));
      }
    } else if (opt_.modelMirrorX || opt_.modelMirrorY) {
      png::Mirror(rgba, ow, oh, opt_.modelMirrorX, opt_.modelMirrorY);
    }
    return png::EncodeRgba(ow, oh, reinterpret_cast<uint8_t const*>(rgba.data()));
  }

  // ---- shaders ----
  struct ShaderProp {
    std::string name;
    int type = 0;  // 0 Color, 1 Vector, 2 Float, 3 Range, 4 Texture, 5 Int
    Vec4 def{0, 0, 0, 0};
  };
  struct ShaderInfo {
    std::string name;
    bool parsed = false;
    std::vector<ShaderProp> props;
    int queue = 2000;
    std::optional<bool> usesVertexColor;
  };

  static int QueueFromTag(std::string tag) {
    if (tag.empty()) return -1;
    int offset = 0;
    auto sign = tag.find_first_of("+-");
    if (sign != std::string::npos) {
      offset = std::atoi(tag.c_str() + sign + 1) * (tag[sign] == '-' ? -1 : 1);
      tag = tag.substr(0, sign);
    }
    std::string t;
    for (char c : tag)
      if (!std::isspace(static_cast<unsigned char>(c))) t.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    int base = t == "background" ? 1000 : t == "geometry" ? 2000 : t == "alphatest" ? 2450 : t == "transparent" ? 3000
             : t == "overlay" ? 4000 : -1;
    if (base < 0) {
      if (!t.empty() && std::all_of(t.begin(), t.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)); }))
        return std::atoi(t.c_str());
      return -1;
    }
    return base + offset;
  }

  ShaderInfo const& Shader(ObjectRef from, Value const& pptr) {
    static ShaderInfo const kBuiltin{"(built-in shader)", false, {}, 2000, std::nullopt};
    static ShaderInfo const kNone{"", false, {}, 2000, std::nullopt};
    ObjectRef ref = f_.Resolve(from, pptr);
    if (!ref) return f_.IsBuiltin(from, pptr) ? kBuiltin : kNone;
    auto key = std::make_pair(ref.file, ref.pathId);
    auto it = shaders_.find(key);
    if (it != shaders_.end()) return it->second;
    ShaderInfo info;
    std::vector<std::string> only{"m_ParsedForm",      "m_Name",           "compressedBlob",
                                  "offsets",           "compressedLengths", "decompressedLengths"};
    if (auto v = Read(ref, &only)) {
      Value const& pf = (*v)["m_ParsedForm"];
      info.name = pf["m_Name"].Str();
      if (info.name.empty()) info.name = (*v)["m_Name"].Str();
      for (auto const& p : pf["m_PropInfo"]["m_Props"].items) {
        ShaderProp sp;
        sp.name = p["m_Name"].Str();
        sp.type = static_cast<int>(p["m_Type"].Int());
        Value const& dv = p["m_DefValue[0]"];
        if (!dv.IsNull()) {
          sp.def = {static_cast<float>(p["m_DefValue[0]"].Num()), static_cast<float>(p["m_DefValue[1]"].Num()),
                    static_cast<float>(p["m_DefValue[2]"].Num()), static_cast<float>(p["m_DefValue[3]"].Num())};
        }
        info.props.push_back(std::move(sp));
      }
      info.parsed = !pf.IsNull();
      info.usesVertexColor = unity::ShaderReadsVertexColor(*v);
      Value const& subs = pf["m_SubShaders"];
      if (subs.size() > 0) {
        for (auto const& tag : subs.at(0)["m_Tags"]["tags"].items)
          if (Lower(tag["first"].Str()) == "queue") {
            int q = QueueFromTag(tag["second"].Str());
            if (q >= 0) info.queue = q;
          }
      }
    }
    return shaders_.emplace(key, std::move(info)).first->second;
  }

  // ---- materials ----
  MaterialInfo ReadMaterial(ObjectRef ref, bool forTrail) {
    MaterialInfo info;
    auto mat = Read(ref);
    if (!mat) {
      info.name = "(unreadable material)";
      report_.Warn("extract.material", "material", "a material could not be read: " + last_);
      return info;
    }
    info.name = (*mat)["m_Name"].Str();
    ShaderInfo const& shader = Shader(ref, (*mat)["m_Shader"]);
    info.shader = shader.name;
    info.usesVertexColor = shader.usesVertexColor;
    int64_t custom = (*mat)["m_CustomRenderQueue"].Int(-1);
    info.renderQueue = custom >= 0 ? static_cast<int>(custom) : shader.queue;
    Value const& valid = (*mat)["m_ValidKeywords"];
    if (!valid.IsNull()) {
      for (auto const& k : valid.items) info.keywords.push_back(k.Str());
    } else {
      std::string kw = (*mat)["m_ShaderKeywords"].Str();
      size_t p = 0;
      while (p < kw.size()) {
        size_t e = kw.find(' ', p);
        if (e == std::string::npos) e = kw.size();
        if (e > p) info.keywords.push_back(kw.substr(p, e - p));
        p = e + 1;
      }
    }

    Value const& saved = (*mat)["m_SavedProperties"];
    std::map<std::string, Vec4> colors;
    std::map<std::string, float> floats;
    struct Tex {
      Value const* ptr;
      Vec4 st;
    };
    std::map<std::string, Tex> texs;
    std::vector<std::string> order;  // material order, used when the shader is unknown
    for (auto const& p : saved["m_Colors"].items) {
      Value const& c = p["second"];
      colors[p["first"].Str()] = {static_cast<float>(c["r"].Num()), static_cast<float>(c["g"].Num()),
                                  static_cast<float>(c["b"].Num()), static_cast<float>(c["a"].Num())};
    }
    for (auto const& p : saved["m_Floats"].items) floats[p["first"].Str()] = static_cast<float>(p["second"].Num());
    for (auto const& p : saved["m_Ints"].items) floats[p["first"].Str()] = static_cast<float>(p["second"].Num());
    for (auto const& p : saved["m_TexEnvs"].items) {
      Value const& t = p["second"];
      texs[p["first"].Str()] = {&t["m_Texture"],
                                {static_cast<float>(t["m_Scale"]["x"].Num(1)), static_cast<float>(t["m_Scale"]["y"].Num(1)),
                                 static_cast<float>(t["m_Offset"]["x"].Num()), static_cast<float>(t["m_Offset"]["y"].Num())}};
      order.push_back(p["first"].Str());
    }

    std::vector<ShaderProp> props = shader.props;
    if (props.empty()) {
      // Shader unknown (built-in or unreadable): take the material's own values.
      for (auto const& [n, c] : colors) props.push_back({n, 0, c});
      for (auto const& [n, v] : floats) props.push_back({n, 2, {v, 0, 0, 0}});
      for (auto const& n : order) props.push_back({n, 4, {}});
    }
    bool const readPixels = opt_.readTextures;
    bool havePixels = false;
    for (auto const& p : props) {
      switch (p.type) {
        case 0: {
          auto it = colors.find(p.name);
          Vec4 c = it != colors.end() ? it->second : p.def;
          info.colors[p.name] = Color{c[0], c[1], c[2], c[3]};
          break;
        }
        case 1: {
          auto it = colors.find(p.name);
          info.vectors[p.name] = it != colors.end() ? it->second : p.def;
          break;
        }
        case 2:
        case 3:
        case 5: {
          auto it = floats.find(p.name);
          info.floats[p.name] = it != floats.end() ? it->second : p.def[0];
          break;
        }
        case 4: {
          TextureSlot slot;
          slot.property = p.name;
          auto it = texs.find(p.name);
          if (it != texs.end()) {
            slot.scaleX = it->second.st[0];
            slot.scaleY = it->second.st[1];
            slot.offsetX = it->second.st[2];
            slot.offsetY = it->second.st[3];
            ObjectRef tref = f_.Resolve(ref, *it->second.ptr);
            if (tref) {
              bool want = WantsPixels(p.name) || !havePixels;
              std::string texName;
              if (readPixels && want) {
                Step("texture " + p.name + " of material " + info.name);
                std::string why;
                slot.png = TextureToPng(tref, texName, slot.downscaled, why, forTrail ? &slot.note : nullptr,
                                        forTrail ? &slot.opacityPng : nullptr);
                if (slot.png.empty() && slot.note.empty() && !why.empty()) slot.note = "not read: " + why;
                havePixels |= !slot.png.empty();
              } else {
                std::vector<std::string> only{"m_Name"};
                if (auto tv = Read(tref, &only)) texName = (*tv)["m_Name"].Str();
              }
              slot.name = texName.empty() ? info.name + p.name : texName;
            }
          }
          info.textures.push_back(std::move(slot));
          break;
        }
        default:
          break;
      }
    }
    if (auto it = info.colors.find("_Color"); it != info.colors.end()) info.color = it->second;
    TextureSlot const* main = info.Texture("_MainTex");
    if (main == nullptr || main->name.empty())
      for (auto const& t : info.textures)
        if (!t.png.empty()) {
          main = &t;
          break;
        }
    if (main != nullptr && !main->name.empty()) {
      info.mainTextureName = main->name;
      info.mainTexturePng = main->png;
      info.mainTextureReadable = !main->png.empty();
      info.mainTextureDownscaled = main->downscaled;
    }
    return info;
  }

  // ---- meshes ----
  static int ComponentSize(int format) {
    static constexpr int kSizes[] = {4, 2, 1, 1, 2, 2, 1, 1, 2, 2, 4, 4};
    return format >= 0 && format < 12 ? kSizes[format] : 0;
  }

  static float Component(char const* p, int format) {
    auto u16 = [&] { return static_cast<uint16_t>(static_cast<uint8_t>(p[0]) | (static_cast<uint8_t>(p[1]) << 8)); };
    switch (format) {
      case 0: {
        float f;
        std::memcpy(&f, p, 4);
        return f;
      }
      case 1: {
        uint16_t h = u16();
        int s = (h >> 15) & 1, e = (h >> 10) & 31, m = h & 1023;
        float v = e == 0 ? std::ldexp(static_cast<float>(m), -24)
                         : e == 31 ? 65504.0f : std::ldexp(static_cast<float>(m | 1024), e - 25);
        return s ? -v : v;
      }
      case 2: return static_cast<uint8_t>(p[0]) / 255.0f;
      case 3: return std::max(-1.0f, static_cast<int8_t>(p[0]) / 127.0f);
      case 4: return u16() / 65535.0f;
      case 5: return std::max(-1.0f, static_cast<int16_t>(u16()) / 32767.0f);
      case 6: return static_cast<uint8_t>(p[0]);
      case 7: return static_cast<int8_t>(p[0]);
      case 8: return u16();
      case 9: return static_cast<int16_t>(u16());
      case 10: {
        uint32_t v;
        std::memcpy(&v, p, 4);
        return static_cast<float>(v);
      }
      case 11: {
        int32_t v;
        std::memcpy(&v, p, 4);
        return static_cast<float>(v);
      }
      default: return 0;
    }
  }

  // PackedBitVector -> raw unsigned items.
  static std::vector<uint32_t> UnpackBits(Value const& pbv) {
    std::vector<uint32_t> out;
    uint32_t n = static_cast<uint32_t>(pbv["m_NumItems"].Int());
    int bits = static_cast<int>(pbv["m_BitSize"].Int());
    std::string const& data = pbv["m_Data"].s;
    if (bits <= 0 || bits > 32 || static_cast<uint64_t>(n) * bits > data.size() * 8ull) return out;
    out.reserve(n);
    size_t indexPos = 0;
    int bitPos = 0;
    for (uint32_t i = 0; i < n; i++) {
      uint64_t x = 0;
      int got = 0;
      while (got < bits) {
        x |= static_cast<uint64_t>(static_cast<uint8_t>(data[indexPos]) >> bitPos) << got;
        int num = std::min(bits - got, 8 - bitPos);
        bitPos += num;
        got += num;
        if (bitPos == 8) {
          indexPos++;
          bitPos = 0;
        }
      }
      out.push_back(static_cast<uint32_t>(x & ((bits == 32) ? 0xFFFFFFFFull : ((1ull << bits) - 1))));
    }
    return out;
  }

  static std::vector<float> UnpackFloats(Value const& pbv) {
    std::vector<float> out;
    int bits = static_cast<int>(pbv["m_BitSize"].Int());
    auto raw = UnpackBits(pbv);
    double maxv = bits >= 32 ? 4294967295.0 : static_cast<double>((1ull << bits) - 1);
    double range = pbv["m_Range"].Num(), start = pbv["m_Start"].Num();
    out.reserve(raw.size());
    for (uint32_t x : raw) out.push_back(static_cast<float>(x * range / maxv + start));
    return out;
  }

  // Reads one mesh in Unity's own space (no transform). Returns an error.
  std::string DecodeMesh(ObjectRef ref, MeshData& out) {
    auto mesh = Read(ref);
    if (!mesh) return "mesh could not be read (" + last_ + ")";
    Value const& m = *mesh;
    out.name = m["m_Name"].Str();
    Value const& vd = m["m_VertexData"];
    size_t vc = static_cast<size_t>(vd["m_VertexCount"].Int());
    std::string const* data = &vd["m_DataSize"].s;
    std::string streamed;
    if (vc > 0 && data->empty()) {
      Value const& sd = m["m_StreamData"];
      uint64_t size = static_cast<uint64_t>(sd["size"].Int());
      std::string error;
      if (size > 0 && f_.ReadResource(sd["path"].Str(), static_cast<uint64_t>(sd["offset"].Int()), size, streamed, error))
        data = &streamed;
    }
    std::vector<uint32_t> indices;
    bool indices16 = true;
    if (vc > 0 && !data->empty()) {
      if (vc > kMaxVertices) return "mesh has more than 2,000,000 vertices";
      struct Ch {
        int stream, offset, format, dim;
      };
      std::vector<Ch> ch;
      for (auto const& c : vd["m_Channels"].items)
        ch.push_back({static_cast<int>(c["stream"].Int()), static_cast<int>(c["offset"].Int()),
                      static_cast<int>(c["format"].Int()), static_cast<int>(c["dimension"].Int()) & 0xF});
      if (ch.empty()) return "mesh has no vertex layout";
      int streams = 0;
      for (auto const& c : ch) streams = std::max(streams, c.stream + 1);
      std::vector<size_t> sOffset(streams), sStride(streams);
      size_t off = 0;
      for (int s = 0; s < streams; s++) {
        size_t stride = 0;
        for (auto const& c : ch)
          if (c.stream == s && c.dim > 0) stride += static_cast<size_t>(c.dim) * ComponentSize(c.format);
        sOffset[s] = off;
        sStride[s] = stride;
        off += vc * stride;
        off = (off + 15) & ~static_cast<size_t>(15);
      }
      auto read = [&](size_t channel, int want, std::vector<float>& dst) {
        if (channel >= ch.size() || ch[channel].dim < want) return;
        Ch const& c = ch[channel];
        int cs = ComponentSize(c.format);
        if (cs == 0) return;
        size_t base = sOffset[c.stream] + c.offset, stride = sStride[c.stream];
        if (base + (vc - 1) * stride + static_cast<size_t>(want) * cs > data->size()) return;
        dst.resize(vc * want);
        for (size_t v = 0; v < vc; v++)
          for (int k = 0; k < want; k++) dst[v * want + k] = Component(data->data() + base + v * stride + k * cs, c.format);
      };
      read(0, 3, out.positions);
      read(1, 3, out.normals);
      read(4, 2, out.uv0);
      if (out.positions.size() != vc * 3) return "mesh vertex data is incomplete";
      indices16 = m["m_IndexFormat"].Int() == 0;
      std::string const& ib = m["m_IndexBuffer"].s;
      if (indices16) {
        indices.resize(ib.size() / 2);
        for (size_t i = 0; i < indices.size(); i++)
          indices[i] = static_cast<uint8_t>(ib[2 * i]) | (static_cast<uint8_t>(ib[2 * i + 1]) << 8);
      } else {
        indices.resize(ib.size() / 4);
        std::memcpy(indices.data(), ib.data(), indices.size() * 4);
      }
    } else {
      // Compressed mesh (Mesh Compression on in the import settings).
      Value const& cm = m["m_CompressedMesh"];
      auto pos = UnpackFloats(cm["m_Vertices"]);
      if (pos.size() < 3) return "mesh has no vertices";
      vc = pos.size() / 3;
      if (vc > kMaxVertices) return "mesh has more than 2,000,000 vertices";
      pos.resize(vc * 3);
      out.positions = std::move(pos);
      auto uv = UnpackFloats(cm["m_UV"]);
      if (uv.size() >= vc * 2) {
        uv.resize(vc * 2);
        out.uv0 = std::move(uv);
      }
      indices = UnpackBits(cm["m_Triangles"]);
    }
    if (!out.normals.empty() && out.normals.size() != vc * 3) out.normals.clear();
    if (!out.uv0.empty() && out.uv0.size() != vc * 2) out.uv0.clear();
    size_t const unit = indices16 ? 2 : 4;
    for (auto const& sm : m["m_SubMeshes"].items) {
      std::vector<uint32_t> tris;
      size_t first = static_cast<size_t>(sm["firstByte"].Int()) / unit;
      size_t count = static_cast<size_t>(sm["indexCount"].Int());
      int topology = static_cast<int>(sm["topology"].Int());
      int64_t baseVertex = sm["baseVertex"].Int();
      if (first <= indices.size() && count <= indices.size() - first) {
        auto idx = [&](size_t i) { return static_cast<int64_t>(indices[first + i]) + baseVertex; };
        auto add = [&](int64_t a, int64_t b, int64_t c) {
          if (a < 0 || b < 0 || c < 0 || a >= static_cast<int64_t>(vc) || b >= static_cast<int64_t>(vc) ||
              c >= static_cast<int64_t>(vc))
            return;
          tris.insert(tris.end(), {static_cast<uint32_t>(a), static_cast<uint32_t>(b), static_cast<uint32_t>(c)});
        };
        if (topology == 0) {
          for (size_t i = 0; i + 2 < count; i += 3) add(idx(i), idx(i + 1), idx(i + 2));
        } else if (topology == 2) {  // quads
          for (size_t i = 0; i + 3 < count; i += 4) {
            add(idx(i), idx(i + 1), idx(i + 2));
            add(idx(i), idx(i + 2), idx(i + 3));
          }
        }
      }
      out.submeshes.push_back(std::move(tris));  // lines/points stay empty (reported by caller)
    }
    return {};
  }

  static void TransformMesh(MeshData& mesh, Mat4 const& m) {
    for (size_t i = 0; i + 2 < mesh.positions.size(); i += 3) {
      float x = mesh.positions[i], y = mesh.positions[i + 1], z = mesh.positions[i + 2];
      mesh.positions[i] = m[0] * x + m[4] * y + m[8] * z + m[12];
      mesh.positions[i + 1] = m[1] * x + m[5] * y + m[9] * z + m[13];
      mesh.positions[i + 2] = m[2] * x + m[6] * y + m[10] * z + m[14];
    }
    for (size_t i = 0; i + 2 < mesh.normals.size(); i += 3) {
      float x = mesh.normals[i], y = mesh.normals[i + 1], z = mesh.normals[i + 2];
      mesh.normals[i] = m[0] * x + m[4] * y + m[8] * z;
      mesh.normals[i + 1] = m[1] * x + m[5] * y + m[9] * z;
      mesh.normals[i + 2] = m[2] * x + m[6] * y + m[10] * z;
    }
    bool mirrored = (m[0] * (m[5] * m[10] - m[9] * m[6]) - m[4] * (m[1] * m[10] - m[9] * m[2]) +
                     m[8] * (m[1] * m[6] - m[5] * m[2])) < 0;
    if (mirrored)
      for (auto& tris : mesh.submeshes)
        for (size_t i = 0; i + 2 < tris.size(); i += 3) std::swap(tris[i + 1], tris[i + 2]);
  }

  // ---- hierarchy ----
  struct Node {
    ObjectRef transform, gameObject;
    std::string name;
    int parent = -1;
    V3 pos{0, 0, 0}, scale{1, 1, 1};
    Q rot{0, 0, 0, 1};
    std::vector<std::pair<ObjectRef, int32_t>> components;
    std::vector<int> children;
  };

  bool BuildHierarchy(ObjectRef go, std::vector<Node>& nodes) {
    auto root = Read(go);
    if (!root) return false;
    ObjectRef rootTransform;
    for (auto const& c : (*root)["m_Component"].items) {
      Value const& p = c["component"].IsNull() ? c["second"] : c["component"];
      ObjectRef r = f_.Resolve(go, p);
      int32_t cls = f_.ClassOf(r);
      if (cls == unity::kClassTransform || cls == unity::kClassRectTransform) rootTransform = r;
    }
    if (!rootTransform) return false;
    AddNode(rootTransform, -1, nodes, 0);
    return !nodes.empty();
  }

  void AddNode(ObjectRef transform, int parent, std::vector<Node>& nodes, int depth) {
    if (nodes.size() >= kMaxNodes || depth > 128) return;
    auto t = Read(transform);
    if (!t) return;
    Node n;
    n.transform = transform;
    n.parent = parent;
    n.pos = Vec3((*t)["m_LocalPosition"]);
    n.rot = Quat((*t)["m_LocalRotation"]);
    n.scale = Vec3((*t)["m_LocalScale"], {1, 1, 1});
    n.gameObject = f_.Resolve(transform, (*t)["m_GameObject"]);
    if (auto g = Read(n.gameObject)) {
      n.name = (*g)["m_Name"].Str();
      for (auto const& c : (*g)["m_Component"].items) {
        Value const& p = c["component"].IsNull() ? c["second"] : c["component"];
        ObjectRef r = f_.Resolve(n.gameObject, p);
        if (r) n.components.emplace_back(r, f_.ClassOf(r));
      }
    }
    int index = static_cast<int>(nodes.size());
    if (parent >= 0) nodes[parent].children.push_back(index);
    nodes.push_back(std::move(n));
    std::vector<ObjectRef> kids;
    for (auto const& c : (*t)["m_Children"].items) kids.push_back(f_.Resolve(transform, c));
    for (auto const& k : kids)
      if (k) AddNode(k, index, nodes, depth + 1);
  }

  static std::string NodePath(std::vector<Node> const& nodes, int i, int below = 0) {
    std::string path;
    for (int t = i; t >= 0 && t != below; t = nodes[t].parent) path = path.empty() ? nodes[t].name : nodes[t].name + "/" + path;
    return path;
  }

  static Mat4 ToSaberSpace(std::vector<Node> const& nodes, int i) {
    std::vector<int> chain;
    for (int t = i; t >= 0; t = nodes[t].parent) chain.push_back(t);
    Mat4 m = Identity();
    for (auto it = chain.rbegin(); it != chain.rend(); ++it)
      m = Multiply(m, Trs(nodes[*it].pos, nodes[*it].rot, nodes[*it].scale));
    return m;
  }

  // ---- animation clips ----
  struct Curve {
    // Streamed (cubic segments), dense (samples) or constant.
    std::vector<std::pair<float, std::array<float, 4>>> segments;
    std::vector<float> samples;
    float rate = 0, begin = 0;
    std::optional<float> constant;
    // Legacy keyframes: time, value, in, out.
    std::vector<std::array<float, 4>> keys;

    float Eval(float t) const {
      if (constant) return *constant;
      if (!segments.empty()) {
        size_t lo = 0, hi = segments.size();
        while (lo + 1 < hi) {
          size_t mid = (lo + hi) / 2;
          if (segments[mid].first <= t) lo = mid;
          else hi = mid;
        }
        auto const& [time, c] = segments[lo];
        float dt = std::isfinite(time) ? t - time : 0;
        if (t < time) dt = 0;
        return ((c[0] * dt + c[1]) * dt + c[2]) * dt + c[3];
      }
      if (!samples.empty()) {
        float x = (t - begin) * rate;
        if (!(x > 0)) return samples.front();
        size_t i = static_cast<size_t>(x);
        if (i + 1 >= samples.size()) return samples.back();
        float fr = x - static_cast<float>(i);
        return samples[i] + (samples[i + 1] - samples[i]) * fr;
      }
      if (!keys.empty()) {
        if (t <= keys.front()[0]) return keys.front()[1];
        if (t >= keys.back()[0]) return keys.back()[1];
        size_t i = 0;
        while (i + 1 < keys.size() && keys[i + 1][0] <= t) i++;
        auto const& a = keys[i];
        auto const& b = keys[i + 1];
        float dt = b[0] - a[0];
        if (!(dt > 0)) return a[1];
        float s = (t - a[0]) / dt;
        if (!std::isfinite(a[3]) || !std::isfinite(b[2])) return a[1];  // constant (stepped) tangent
        float s2 = s * s, s3 = s2 * s;
        float h00 = 2 * s3 - 3 * s2 + 1, h10 = s3 - 2 * s2 + s, h01 = -2 * s3 + 3 * s2, h11 = s3 - s2;
        return h00 * a[1] + h10 * dt * a[3] + h01 * b[1] + h11 * dt * b[2];
      }
      return 0;
    }
  };

  enum class Target { Position, Rotation, Scale, Euler, Material };
  struct Binding {
    uint32_t pathHash = 0;
    std::string path;  // legacy clips
    bool legacy = false;
    Target target = Target::Position;
    uint32_t propertyHash = 0;  // material: crc32(name) & 0x0FFFFFFF
    std::string property;       // legacy material: "_Color"
    int component = 0;          // material: 0-3 vector, 4-7 colour, 8 float; else unused
    std::vector<Curve> curves;  // 3 or 4 (transform) or 1 (material)
  };
  struct Clip {
    std::string name;
    float start = 0, stop = 0, rate = 30;
    bool loop = false;
    std::vector<Binding> bindings;
  };

  static std::vector<float> FloatsOf(Value const& v) {
    std::vector<float> out;
    if (v.kind == Value::Kind::Prims && v.elemSize == 4 && v.elemKind == 'f') {
      out.resize(v.size());
      std::memcpy(out.data(), v.s.data(), out.size() * 4);
    } else {
      for (size_t i = 0; i < v.size(); i++) out.push_back(static_cast<float>(v.kind == Value::Kind::Prims ? v.PrimAt(i) : v.at(i).Num()));
    }
    return out;
  }

  std::optional<Clip> ReadClip(ObjectRef ref) {
    auto v = Read(ref);
    if (!v) return std::nullopt;
    Clip clip;
    clip.name = (*v)["m_Name"].Str();
    clip.rate = static_cast<float>((*v)["m_SampleRate"].Num(30));
    if ((*v)["m_Legacy"].Bool()) {
      float stop = 0;
      auto addVec = [&](Value const& list, Target target, int dims) {
        for (auto const& c : list.items) {
          Binding b;
          b.legacy = true;
          b.path = c["path"].Str();
          b.target = target;
          b.curves.resize(dims);
          for (auto const& k : c["curve"]["m_Curve"].items) {
            float t = static_cast<float>(k["time"].Num());
            stop = std::max(stop, t);
            static char const* const kAxes[] = {"x", "y", "z", "w"};
            for (int d = 0; d < dims; d++)
              b.curves[d].keys.push_back({t, static_cast<float>(k["value"][kAxes[d]].Num()),
                                          static_cast<float>(k["inSlope"][kAxes[d]].Num()),
                                          static_cast<float>(k["outSlope"][kAxes[d]].Num())});
          }
          clip.bindings.push_back(std::move(b));
        }
      };
      addVec((*v)["m_PositionCurves"], Target::Position, 3);
      addVec((*v)["m_RotationCurves"], Target::Rotation, 4);
      addVec((*v)["m_ScaleCurves"], Target::Scale, 3);
      addVec((*v)["m_EulerCurves"], Target::Euler, 3);
      for (auto const& c : (*v)["m_FloatCurves"].items) {
        int64_t cls = c["classID"].Int();
        std::string attr = c["attribute"].Str();
        if ((cls != unity::kClassMeshRenderer && cls != unity::kClassSkinnedMeshRenderer) || attr.rfind("material.", 0) != 0)
          continue;
        std::string rest = attr.substr(9);
        auto dot = rest.rfind('.');
        Binding b;
        b.legacy = true;
        b.path = c["path"].Str();
        b.target = Target::Material;
        b.property = dot == std::string::npos ? rest : rest.substr(0, dot);
        std::string comp = dot == std::string::npos ? "" : rest.substr(dot + 1);
        static std::string const kComps = "xyzwrgba";
        auto ci = comp.size() == 1 ? kComps.find(comp[0]) : std::string::npos;
        b.component = ci == std::string::npos ? 8 : static_cast<int>(ci);
        b.propertyHash = hash::Crc32(b.property) & 0x0FFFFFFFu;
        b.curves.resize(1);
        for (auto const& k : c["curve"]["m_Curve"].items) {
          float t = static_cast<float>(k["time"].Num());
          stop = std::max(stop, t);
          b.curves[0].keys.push_back({t, static_cast<float>(k["value"].Num()), static_cast<float>(k["inSlope"].Num()),
                                      static_cast<float>(k["outSlope"].Num())});
        }
        clip.bindings.push_back(std::move(b));
      }
      clip.start = 0;
      clip.stop = stop;
      clip.loop = (*v)["m_WrapMode"].Int() == 2;
      return clip;
    }

    Value const& muscle = (*v)["m_MuscleClip"];
    clip.start = static_cast<float>(muscle["m_StartTime"].Num());
    clip.stop = static_cast<float>(muscle["m_StopTime"].Num());
    clip.loop = muscle["m_LoopTime"].Bool();
    Value const& data = muscle["m_Clip"]["data"];
    // All curves: streamed, then dense, then constant.
    std::vector<Curve> curves;
    Value const& sc = data["m_StreamedClip"];
    size_t streamedCount = static_cast<size_t>(sc["curveCount"].Int());
    {
      std::string const& raw = sc["data"].s;
      curves.resize(streamedCount);
      size_t p = 0;
      auto f32 = [&](size_t at) {
        float x;
        std::memcpy(&x, raw.data() + at, 4);
        return x;
      };
      while (p + 8 <= raw.size()) {
        float time = f32(p);
        uint32_t keys;
        std::memcpy(&keys, raw.data() + p + 4, 4);
        p += 8;
        if (keys > (raw.size() - p) / 20) break;
        for (uint32_t k = 0; k < keys; k++, p += 20) {
          int32_t index;
          std::memcpy(&index, raw.data() + p, 4);
          if (index < 0 || static_cast<size_t>(index) >= streamedCount) continue;
          curves[index].segments.push_back({time, {f32(p + 4), f32(p + 8), f32(p + 12), f32(p + 16)}});
        }
      }
    }
    Value const& dc = data["m_DenseClip"];
    size_t denseCount = static_cast<size_t>(dc["m_CurveCount"].Int());
    {
      auto samples = FloatsOf(dc["m_SampleArray"]);
      size_t frames = static_cast<size_t>(dc["m_FrameCount"].Int());
      for (size_t c = 0; c < denseCount; c++) {
        Curve cv;
        cv.rate = static_cast<float>(dc["m_SampleRate"].Num(30));
        cv.begin = static_cast<float>(dc["m_BeginTime"].Num());
        for (size_t fr = 0; fr < frames && fr * denseCount + c < samples.size(); fr++)
          cv.samples.push_back(samples[fr * denseCount + c]);
        if (cv.samples.empty()) cv.constant = 0.0f;
        curves.push_back(std::move(cv));
      }
    }
    for (float value : FloatsOf(data["m_ConstantClip"]["data"])) {
      Curve cv;
      cv.constant = value;
      curves.push_back(std::move(cv));
    }
    size_t next = 0;
    for (auto const& gb : (*v)["m_ClipBindingConstant"]["genericBindings"].items) {
      if (gb["isPPtrCurve"].Int() != 0) continue;
      int64_t typeId = gb["typeID"].Int();
      uint32_t attribute = static_cast<uint32_t>(gb["attribute"].Int());
      int dims = 1;
      Binding b;
      b.pathHash = static_cast<uint32_t>(gb["path"].Int());
      if (typeId == unity::kClassTransform) {
        switch (attribute) {
          case 1: dims = 3; b.target = Target::Position; break;
          case 2: dims = 4; b.target = Target::Rotation; break;
          case 3: dims = 3; b.target = Target::Scale; break;
          case 4: dims = 3; b.target = Target::Euler; break;
          default: dims = 1; break;
        }
        if (attribute < 1 || attribute > 4) {
          next += dims;
          continue;
        }
      } else if ((typeId == unity::kClassMeshRenderer || typeId == unity::kClassSkinnedMeshRenderer) &&
                 gb["customType"].Int() == 22) {
        b.target = Target::Material;
        b.propertyHash = attribute & 0x0FFFFFFFu;
        b.component = static_cast<int>(attribute >> 28);
      } else {
        next += 1;
        continue;
      }
      if (next + dims > curves.size()) break;
      for (int d = 0; d < dims; d++) b.curves.push_back(curves[next + d]);
      next += dims;
      clip.bindings.push_back(std::move(b));
    }
    return clip;
  }

  void SampleAnimations(std::vector<Node> const& nodes, HandSource& hand) {
    struct Found {
      ObjectRef clip;
      int owner;
      char const* source;
    };
    std::vector<Found> found;
    auto addClip = [&](ObjectRef clip, int owner, char const* source) {
      if (!clip || owner < 0 || f_.ClassOf(clip) != unity::kClassAnimationClip) return;
      for (auto const& f : found)
        if (f.clip == clip && f.owner == owner) return;
      if (found.size() >= kMaxClips) {
        report_.Warn("animation.limit", hand.assetPath, "more than 8 animation clips; the rest were not read");
        return;
      }
      found.push_back({clip, owner, source});
    };
    std::function<void(ObjectRef, int, int)> addController = [&](ObjectRef controller, int owner, int depth) {
      if (!controller || depth > 4) return;
      auto c = Read(controller);
      if (!c) return;
      int32_t cls = f_.ClassOf(controller);
      if (cls == unity::kClassAnimatorOverrideController) {
        for (auto const& p : (*c)["m_Clips"].items) {
          ObjectRef over = f_.Resolve(controller, p["m_OverrideClip"]);
          addClip(over ? over : f_.Resolve(controller, p["m_OriginalClip"]), owner, "Animator");
        }
        addController(f_.Resolve(controller, (*c)["m_Controller"]), owner, depth + 1);
      } else {
        for (auto const& p : (*c)["m_AnimationClips"].items) addClip(f_.Resolve(controller, p), owner, "Animator");
      }
    };
    for (size_t i = 0; i < nodes.size(); i++)
      for (auto const& [ref, cls] : nodes[i].components) {
        if (cls == unity::kClassAnimator) {
          std::vector<std::string> only{"m_Controller"};
          if (auto a = Read(ref, &only)) addController(f_.Resolve(ref, (*a)["m_Controller"]), static_cast<int>(i), 0);
        } else if (cls == unity::kClassAnimation) {
          std::vector<std::string> only{"m_Animation"};
          if (auto a = Read(ref, &only)) addClip(f_.Resolve(ref, (*a)["m_Animation"]), static_cast<int>(i), "Animation");
        }
      }
    if (found.empty()) return;

    // Material values a clip may drive, per renderer node: base value by name.
    std::vector<std::map<std::string, Vec4>> base(nodes.size());
    for (auto const& part : hand.parts) {
      if (part.node < 0 || static_cast<size_t>(part.node) >= nodes.size()) continue;
      for (int m : part.materialIndices) {
        if (m < 0 || static_cast<size_t>(m) >= hand.materials.size()) continue;
        auto const& mat = hand.materials[m];
        for (auto const& [name, c] : mat.colors) base[part.node].emplace(name, Vec4{c.r, c.g, c.b, c.a});
        for (auto const& t : mat.textures)
          base[part.node].emplace(t.property + "_ST", Vec4{t.scaleX, t.scaleY, t.offsetX, t.offsetY});
      }
    }

    for (auto const& f : found) {
      auto clip = ReadClip(f.clip);
      if (!clip) continue;
      Step("sample clip " + clip->name);
      AnimationClipInfo info;
      info.name = clip->name;
      info.source = f.source;
      info.ownerNode = f.owner;
      info.length = std::max(0.0f, clip->stop - clip->start);
      info.frameRate = clip->rate;
      info.looping = clip->loop;
      int samples = std::clamp(static_cast<int>(std::ceil(info.length * 30.0f)) + 1, 2, kMaxSamples);
      if (info.length > (kMaxSamples - 1) / 30.0f)
        report_.Property("animation", hand.assetPath + " clip '" + clip->name + "'", PropertyStatus::Approximated,
                         "longer than 8 s; sampled less densely");

      // Bindings -> nodes (paths are relative to the owner).
      std::map<uint32_t, int> byHash;
      std::map<std::string, int> byPath;
      for (size_t i = 0; i < nodes.size(); i++) {
        bool under = false;
        for (int t = static_cast<int>(i); t >= 0; t = nodes[t].parent)
          if (t == f.owner) under = true;
        if (!under) continue;
        std::string rel = static_cast<int>(i) == f.owner ? "" : NodePath(nodes, static_cast<int>(i), f.owner);
        byHash.emplace(hash::Crc32(rel), static_cast<int>(i));
        byPath.emplace(rel, static_cast<int>(i));
      }
      struct Bound {
        Binding const* b;
        int node;
        std::string property;  // material
      };
      std::vector<Bound> bound;
      for (auto const& b : clip->bindings) {
        int node = -1;
        if (b.legacy) {
          auto it = byPath.find(b.path);
          if (it != byPath.end()) node = it->second;
        } else {
          auto it = byHash.find(b.pathHash);
          if (it != byHash.end()) node = it->second;
        }
        if (node < 0) continue;
        std::string property;
        if (b.target == Target::Material) {
          for (auto const& [name, v] : base[node])
            if ((hash::Crc32(name) & 0x0FFFFFFFu) == b.propertyHash) property = name;
          if (property.empty()) continue;
        }
        bound.push_back({&b, node, property});
      }

      std::vector<NodeTrack> tracks(nodes.size());
      for (size_t i = 0; i < nodes.size(); i++) tracks[i].node = static_cast<int>(i);
      std::map<std::pair<int, std::string>, MaterialTrack> mats;
      for (int s = 0; s < samples; s++) {
        float time = info.length * static_cast<float>(s) / static_cast<float>(samples - 1);
        float t = clip->start + time;
        info.times.push_back(time);
        std::vector<V3> pos(nodes.size()), scale(nodes.size());
        std::vector<Q> rot(nodes.size());
        for (size_t i = 0; i < nodes.size(); i++) {
          pos[i] = nodes[i].pos;
          rot[i] = nodes[i].rot;
          scale[i] = nodes[i].scale;
        }
        std::map<std::pair<int, std::string>, Vec4> matValues;
        for (auto const& bd : bound) {
          auto const& c = bd.b->curves;
          switch (bd.b->target) {
            case Target::Position: pos[bd.node] = {c[0].Eval(t), c[1].Eval(t), c[2].Eval(t)}; break;
            case Target::Scale: scale[bd.node] = {c[0].Eval(t), c[1].Eval(t), c[2].Eval(t)}; break;
            case Target::Rotation: rot[bd.node] = Normalize({c[0].Eval(t), c[1].Eval(t), c[2].Eval(t), c[3].Eval(t)}); break;
            case Target::Euler: rot[bd.node] = Euler({c[0].Eval(t), c[1].Eval(t), c[2].Eval(t)}); break;
            case Target::Material: {
              auto key = std::make_pair(bd.node, bd.property);
              auto it = matValues.find(key);
              if (it == matValues.end()) it = matValues.emplace(key, base[bd.node][bd.property]).first;
              int comp = bd.b->component;
              if (comp >= 0 && comp < 8) it->second[comp % 4] = c[0].Eval(t);
              else if (comp == 8) it->second[0] = c[0].Eval(t);
              break;
            }
          }
        }
        std::vector<V3> wpos(nodes.size());
        std::vector<Q> wrot(nodes.size());
        for (size_t i = 0; i < nodes.size(); i++) {
          int parent = nodes[i].parent;
          if (parent >= 0 && static_cast<size_t>(parent) < i) {
            V3 scaled{scale[parent][0] * pos[i][0], scale[parent][1] * pos[i][1], scale[parent][2] * pos[i][2]};
            V3 r = Rotate(wrot[parent], scaled);
            wpos[i] = {wpos[parent][0] + r[0], wpos[parent][1] + r[1], wpos[parent][2] + r[2]};
            wrot[i] = QMul(wrot[parent], rot[i]);
          } else {
            wpos[i] = pos[i];
            wrot[i] = rot[i];
          }
          tracks[i].position.push_back(wpos[i]);
          tracks[i].rotation.push_back(wrot[i]);
          tracks[i].scale.push_back(scale[i]);
        }
        for (auto const& [key, value] : matValues) {
          auto& mt = mats[key];
          mt.node = key.first;
          mt.property = key.second;
          mt.values.push_back(value);
        }
      }
      auto moved = [](auto const& list) {
        for (auto const& a : list)
          for (size_t k = 0; k < a.size(); k++)
            if (std::fabs(a[k] - list.front()[k]) > 1e-5f) return true;
        return false;
      };
      for (auto& t : tracks)
        if (moved(t.position) || moved(t.rotation) || moved(t.scale)) info.nodes.push_back(std::move(t));
      for (auto& [key, m] : mats)
        if (m.values.size() == static_cast<size_t>(samples) && moved(m.values)) info.materials.push_back(std::move(m));
      hand.clips.push_back(std::move(info));
    }
  }

  // ---- hands and trails ----
  HandSource ExtractHand(std::string const& assetPath) {
    HandSource hand;
    hand.assetPath = assetPath;
    Step("load prefab " + assetPath);
    ObjectRef go = f_.FindAsset(assetPath);
    if (!go || f_.ClassOf(go) != unity::kClassGameObject) return hand;  // prefabFound = false
    std::vector<Node> nodes;
    if (!BuildHierarchy(go, nodes)) {
      report_.Warn("extract.prefab", assetPath, "the prefab could not be read: " + last_);
      return hand;
    }
    hand.prefabFound = true;
    for (size_t i = 0; i < nodes.size(); i++) {
      NodeInfo n;
      n.path = i == 0 ? std::string() : NodePath(nodes, static_cast<int>(i));
      n.parent = nodes[i].parent;
      n.position = nodes[i].pos;
      n.rotation = nodes[i].rot;
      n.scale = nodes[i].scale;
      hand.nodes.push_back(std::move(n));
    }
    if (nodes.size() >= kMaxNodes) report_.Warn("extract.limit", assetPath, "more than 512 objects; the rest were skipped");

    size_t count = 0;
    std::map<std::pair<int, int64_t>, int> materialIndex;
    for (size_t i = 0; i < nodes.size(); i++) {
      Node const& node = nodes[i];
      for (auto const& [ref, cls] : node.components) {
        if (!IsRendererClass(cls)) continue;
        hand.rendererCount++;
        if (++count > kMaxRenderers) {
          if (count == kMaxRenderers + 1)
            report_.Warn("extract.limit", assetPath, "more than 512 renderers; the rest were skipped");
          continue;
        }
        std::string name = i == 0 ? node.name : NodePath(nodes, static_cast<int>(i));
        ObjectRef meshRef;
        std::optional<MeshData> builtin;
        bool skinned = false;
        auto resolveMesh = [&](ObjectRef from, Value const& pptr) {
          meshRef = f_.Resolve(from, pptr);
          if (!meshRef && f_.IsBuiltin(from, pptr)) builtin = BuiltinMesh(pptr["m_PathID"].Int());
        };
        auto renderer = Read(ref);
        if (!renderer) {
          hand.skippedRenderers.push_back(name + ": could not be read");
          continue;
        }
        if (cls == unity::kClassMeshRenderer) {
          for (auto const& [cref, ccls] : node.components)
            if (ccls == unity::kClassMeshFilter) {
              std::vector<std::string> only{"m_Mesh"};
              if (auto mf = Read(cref, &only)) resolveMesh(cref, (*mf)["m_Mesh"]);
            }
        } else if (cls == unity::kClassSkinnedMeshRenderer) {
          resolveMesh(ref, (*renderer)["m_Mesh"]);
          skinned = true;
        } else {
          hand.skippedRenderers.push_back(name + ": " + RendererClassName(cls) + " is not supported");
          continue;
        }
        if (!meshRef && !builtin) {
          hand.skippedRenderers.push_back(name + ": has no mesh");
          continue;
        }
        Step("read mesh " + name);
        MeshPart part;
        part.name = name;
        part.skinned = skinned;
        part.node = static_cast<int>(i);
        std::string error;
        if (builtin) {
          part.mesh = std::move(*builtin);
          report_.Property("model", name, PropertyStatus::Approximated,
                           "uses Unity's built-in " + part.mesh.name + " mesh, which VTR rebuilt (tessellation may differ)");
        } else {
          error = DecodeMesh(meshRef, part.mesh);
        }
        if (!error.empty()) {
          hand.skippedRenderers.push_back(name + ": " + error);
          continue;
        }
        TransformMesh(part.mesh, ToSaberSpace(nodes, static_cast<int>(i)));
        Value const& materials = (*renderer)["m_Materials"];
        for (size_t s = 0; s < part.mesh.submeshes.size(); s++) {
          if (part.mesh.submeshes[s].empty())
            report_.Property("model", name + " submesh " + std::to_string(s), PropertyStatus::Unsupported,
                             "not a triangle list");
          ObjectRef mat = s < materials.size() ? f_.Resolve(ref, materials.at(s)) : ObjectRef{};
          if (!mat) {
            part.materialIndices.push_back(-1);
            continue;
          }
          auto key = std::make_pair(mat.file, mat.pathId);
          auto it = materialIndex.find(key);
          if (it == materialIndex.end()) {
            Step("read material of " + name);
            hand.materials.push_back(ReadMaterial(mat, false));
            it = materialIndex.emplace(key, static_cast<int>(hand.materials.size() - 1)).first;
          }
          part.materialIndices.push_back(it->second);
        }
        hand.parts.push_back(std::move(part));
      }
    }
    if (opt_.readAnimations) {
      Step("sample animations of " + assetPath);
      SampleAnimations(nodes, hand);
    }
    return hand;
  }

  TrailSource ExtractTrail(index::TrailAssignment const& a) {
    TrailSource trail;
    trail.assignment = a;
    Step("load trail material " + a.asset);
    ObjectRef ref = f_.FindAsset(a.asset);
    if (ref && f_.ClassOf(ref) == unity::kClassMaterial) {
      trail.materialFound = true;
      trail.material = ReadMaterial(ref, true);
    }
    return trail;
  }

 private:
  AssetFile const& f_;
  BundleExtractOptions const& opt_;
  Report& report_;
  mutable std::string last_;
  std::map<std::pair<int, int64_t>, ShaderInfo> shaders_;
};

}  // namespace

SaberSource ExtractFromBundle(index::MapEntry const& map, std::filesystem::path const& bundle,
                              std::string const& bundleOrigin, std::string const& bundleSha256,
                              BundleExtractOptions const& options) {
  SaberSource source;
  source.mapFolderName = map.folderName;
  source.songName = map.songName;
  source.bundleFile = bundle.filename().string();
  source.bundleOrigin = bundleOrigin;
  source.bundleSha256 = bundleSha256;
  auto const left = map.PrimaryFor(index::Hand::Left);
  auto const right = map.PrimaryFor(index::Hand::Right);

  if (options.step) options.step("open bundle");
  AssetFile file;
  std::string error;
  if (!file.Open(bundle, error)) {
    source.extraction.Error("extract.bundle", source.bundleFile, "The map's bundle could not be read: " + error);
    return source;
  }
  try {
    Extractor x(file, options, source.extraction);
    if (left && !left->asset.empty()) source.left = x.ExtractHand(left->asset);
    if (right && !right->asset.empty()) {
      // Most maps use one prefab for both hands: read it once.
      if (source.left && left->asset == right->asset) source.right = source.left;
      else source.right = x.ExtractHand(right->asset);
    }
    if (options.wantTrails) {
      if (left && left->trail) source.leftTrail = x.ExtractTrail(*left->trail);
      if (right && right->trail) {
        if (source.leftTrail && left->trail->asset == right->trail->asset) {
          source.rightTrail = source.leftTrail;
          source.rightTrail->assignment = *right->trail;
        } else {
          source.rightTrail = x.ExtractTrail(*right->trail);
        }
      }
    }
  } catch (std::exception const& e) {
    source.extraction.Error("extract.exception", source.bundleFile, std::string("Reading the bundle failed: ") + e.what());
  }
  if (file.Platform() != unity::kBuildTargetAndroid)
    source.extraction.Property("bundle", source.bundleFile, PropertyStatus::Converted,
                               "read directly from the " + bundleOrigin + " (built for " +
                                   unity::BuildTargetName(file.Platform()) + "); the map's shaders are not used");
  else
    source.extraction.Property("bundle", source.bundleFile, PropertyStatus::Converted,
                               "read directly from the " + bundleOrigin + " (built for Android)");
  for (auto const* a : {left ? &*left : nullptr, right ? &*right : nullptr})
    if (a != nullptr && a->additive)
      source.extraction.Property("model", "loadMode", PropertyStatus::Approximated,
                                 "Additive (the map keeps the game's saber too); ReeSabers shows only the preset");
  return source;
}

NotesSource ExtractNotesFromBundle(index::MapEntry const& map, std::filesystem::path const& bundle,
                                   std::string const& bundleOrigin, std::string const& bundleSha256,
                                   BundleExtractOptions const& options) {
  NotesSource source;
  source.mapFolderName = map.folderName;
  source.songName = map.songName;
  source.bundleFile = bundle.filename().string();
  source.bundleOrigin = bundleOrigin;
  source.bundleSha256 = bundleSha256;
  if (map.notes.empty()) return source;
  if (options.step) options.step("open bundle for notes");
  AssetFile file;
  std::string error;
  if (!file.Open(bundle, error)) {
    source.extraction.Error("notes.bundle", source.bundleFile, "The map's bundle could not be read for notes: " + error);
    return source;
  }
  try {
    Extractor x(file, options, source.extraction);
    std::map<std::string, size_t> read;  // asset -> index in parts (one prefab used for several kinds)
    for (auto kind : {index::NoteKind::Arrow, index::NoteKind::Dot, index::NoteKind::ChainHead,
                      index::NoteKind::ChainLink, index::NoteKind::Bomb}) {
      auto primary = map.PrimaryNote(kind);
      if (!primary) continue;
      std::set<std::string> others;
      for (auto const& n : map.notes)
        if (n.kind == kind && n.asset != primary->asset) others.insert(n.asset);
      if (!others.empty())
        source.extraction.Warn("notes.several", index::ToString(kind),
                               "The map uses " + std::to_string(others.size() + 1) + " different " +
                                   index::ToString(kind) + " prefabs (on different tracks or beats). ReeSabers gives "
                                   "every note one look, so VTR converted the first: " + primary->asset);
      if (!primary->track.empty())
        source.extraction.Property("notes", index::ToString(kind), PropertyStatus::Approximated,
                                   "the map applies it to notes on track '" + primary->track +
                                       "'; ReeSabers applies it to all notes");
      if (!primary->debrisAsset.empty())
        source.extraction.Property("notes", std::string(index::ToString(kind)) + " debris", PropertyStatus::Unsupported,
                                   "cut debris prefab '" + primary->debrisAsset +
                                       "' not converted: ReeSabers notes have no debris part");
      NotePartSource part;
      part.assignment = *primary;
      auto it = read.find(primary->asset);
      if (it != read.end()) {
        part.prefab = source.parts[it->second].prefab;
      } else {
        part.prefab = x.ExtractHand(primary->asset);
        read[primary->asset] = source.parts.size();
      }
      source.parts.push_back(std::move(part));
    }
  } catch (std::exception const& e) {
    source.extraction.Error("notes.exception", source.bundleFile, std::string("Reading note prefabs failed: ") + e.what());
  }
  return source;
}

namespace {
// How complete a read is: prefabs missing (lower is better), then model parts.
std::pair<int, size_t> SaberScore(index::MapEntry const& map, SaberSource const& s) {
  int missing = 0;
  size_t parts = 0;
  for (auto hand : {index::Hand::Left, index::Hand::Right}) {
    auto a = map.PrimaryFor(hand);
    auto const& h = hand == index::Hand::Left ? s.left : s.right;
    if (a && !a->asset.empty() && (!h || !h->prefabFound || h->parts.empty())) missing++;
    if (h) parts += h->parts.size();
    auto const& t = hand == index::Hand::Left ? s.leftTrail : s.rightTrail;
    if (a && a->trail && t && !t->materialFound) missing++;
  }
  if (s.extraction.HasErrors()) missing += 10;
  return {missing, parts};
}

std::pair<int, size_t> NotesScore(NotesSource const& s) {
  int missing = 0;
  size_t parts = 0;
  for (auto const& p : s.parts) {
    if (!p.prefab.prefabFound || p.prefab.parts.empty()) missing++;
    parts += p.prefab.parts.size();
  }
  if (s.extraction.HasErrors()) missing += 10;
  return {missing, parts};
}

template <typename Source, typename Read, typename Score>
Source FirstComplete(std::vector<index::BundleChoice> const& candidates, Read read, Score score) {
  std::optional<Source> best;
  std::pair<int, size_t> bestScore{1 << 30, 0};
  std::vector<std::string> tried;
  for (size_t i = 0; i < candidates.size(); i++) {
    Source s = read(candidates[i], i);
    auto sc = score(s);
    tried.push_back(candidates[i].path.filename().string() + " (" + index::ToString(candidates[i].origin) + ")");
    bool better = !best || sc.first < bestScore.first || (sc.first == bestScore.first && sc.second > bestScore.second);
    if (better) {
      best = std::move(s);
      bestScore = sc;
    }
    if (sc.first == 0) break;
  }
  if (!best) return Source{};
  if (tried.size() > 1) {
    std::string list;
    for (auto const& t : tried) list += (list.empty() ? "" : ", ") + t;
    if (bestScore.first == 0)
      best->extraction.Property("bundle", best->bundleFile, PropertyStatus::Approximated,
                                "the first bundle tried lacked part of the map's assets, so VTR read this one (tried: " +
                                    list + ")");
    else
      best->extraction.Warn("bundle.incomplete", best->bundleFile,
                            "No bundle of this map held everything it assigns (tried: " + list +
                                "); VTR used the most complete one");
  }
  return std::move(*best);
}
}  // namespace

SaberSource ExtractFromBundles(index::MapEntry const& map, std::vector<index::BundleChoice> const& candidates,
                               std::string const& bundleSha256, BundleExtractOptions const& options) {
  return FirstComplete<SaberSource>(
      candidates,
      [&](index::BundleChoice const& c, size_t i) {
        return ExtractFromBundle(map, c.path, index::ToString(c.origin), i == 0 ? bundleSha256 : "", options);
      },
      [&](SaberSource const& s) { return SaberScore(map, s); });
}

NotesSource ExtractNotesFromBundles(index::MapEntry const& map, std::vector<index::BundleChoice> const& candidates,
                                    std::string const& bundleSha256, BundleExtractOptions const& options) {
  return FirstComplete<NotesSource>(
      candidates,
      [&](index::BundleChoice const& c, size_t i) {
        return ExtractNotesFromBundle(map, c.path, index::ToString(c.origin), i == 0 ? bundleSha256 : "", options);
      },
      [&](NotesSource const& s) { return NotesScore(s); });
}

}  // namespace vtr
