// Included at the end of UnityBundle.cpp: implements vtr/UnityAssets.hpp with
// the archive helpers defined there (Reader, Layout, ReadLayout, ...).
#include <list>
#include <map>
#include <unordered_map>

#include "vtr/UnityAssets.hpp"

namespace vtr::unity {

namespace {

#include "UnityCommonStrings.inl"

char const* CommonString(uint32_t offset) {
  for (auto const& [o, s] : kCommonStrings)
    if (o == offset) return s;
  return "";
}

struct TNode {
  uint8_t level = 0, flags = 0;
  int32_t size = 0;
  uint32_t meta = 0;
  std::string type, name;
};

struct TType {
  int32_t classId = 0;
  std::vector<TNode> nodes;
  std::vector<std::vector<int>> kids;
};

struct SObj {
  uint64_t start = 0;  // relative to the serialized file
  uint32_t size = 0;
  int typeIndex = -1;
};

struct SFile {
  std::string name;  // archive node path, e.g. "CAB-0123..."
  uint64_t nodeOffset = 0, nodeSize = 0;
  int32_t platform = -1;
  bool typeTree = false;
  bool bigEndian = false;
  std::vector<TType> types;
  std::unordered_map<int64_t, SObj> objects;
  std::vector<std::string> externals;
};

Value const kNull{};

bool IsPrimitive(std::string const& type, int& size, char& kind) {
  static const std::map<std::string, std::pair<int, char>> kPrims = {
      {"bool", {1, 'b'}},       {"char", {1, 'u'}},          {"SInt8", {1, 'i'}},
      {"UInt8", {1, 'u'}},      {"SInt16", {2, 'i'}},        {"UInt16", {2, 'u'}},
      {"short", {2, 'i'}},      {"unsigned short", {2, 'u'}}, {"int", {4, 'i'}},
      {"SInt32", {4, 'i'}},     {"UInt32", {4, 'u'}},        {"unsigned int", {4, 'u'}},
      {"Type*", {4, 'u'}},      {"float", {4, 'f'}},         {"double", {8, 'f'}},
      {"SInt64", {8, 'i'}},     {"UInt64", {8, 'u'}},        {"long long", {8, 'i'}},
      {"unsigned long long", {8, 'u'}}, {"FileSize", {8, 'u'}}, {"long", {8, 'i'}},
      {"unsigned long", {8, 'u'}}};
  auto it = kPrims.find(type);
  if (it == kPrims.end()) return false;
  size = it->second.first;
  kind = it->second.second;
  return true;
}

uint64_t LoadLE(char const* p, int n) {
  uint64_t v = 0;
  for (int i = 0; i < n; i++) v |= static_cast<uint64_t>(static_cast<uint8_t>(p[i])) << (8 * i);
  return v;
}

void SetPrimitive(Value& out, char const* p, int size, char kind) {
  uint64_t raw = LoadLE(p, size);
  switch (kind) {
    case 'f':
      out.kind = Value::Kind::Float;
      if (size == 4) {
        uint32_t r32 = static_cast<uint32_t>(raw);
        float f;
        std::memcpy(&f, &r32, 4);
        out.f = f;
      } else {
        double d;
        std::memcpy(&d, &raw, 8);
        out.f = d;
      }
      break;
    case 'b':
      out.kind = Value::Kind::Bool;
      out.b = raw != 0;
      break;
    case 'i': {
      out.kind = Value::Kind::Int;
      int shift = 64 - 8 * size;
      out.i = static_cast<int64_t>(raw << shift) >> shift;
      break;
    }
    default:
      out.kind = Value::Kind::UInt;
      out.u = raw;
      break;
  }
}

class NodeReader {
 public:
  NodeReader(TType const& t, uint8_t const* data, size_t size) : t_(t), r_(data, size), data_(data) { r_.big(false); }
  Reader& reader() { return r_; }

  bool Read(int idx, Value& out, int depth) {
    if (!r_.ok() || depth > 64 || idx < 0 || static_cast<size_t>(idx) >= t_.nodes.size()) return false;
    TNode const& n = t_.nodes[idx];
    auto const& kids = t_.kids[idx];
    int psize = 0;
    char pkind = 'u';
    if (n.flags & 1) {
      if (kids.size() < 2) return false;
      uint32_t count = r_.u32();
      int el = kids[1];
      TNode const& e = t_.nodes[el];
      if (t_.kids[el].empty() && IsPrimitive(e.type, psize, pkind) && psize == e.size) {
        uint64_t bytes = static_cast<uint64_t>(count) * static_cast<uint64_t>(psize);
        if (bytes > r_.remaining()) return false;
        out.kind = Value::Kind::Prims;
        out.elemSize = psize;
        out.elemKind = pkind;
        out.s.assign(reinterpret_cast<char const*>(data_ + r_.pos()), static_cast<size_t>(bytes));
        r_.skip(static_cast<size_t>(bytes));
      } else {
        if (count > r_.remaining()) return false;
        out.kind = Value::Kind::Array;
        out.items.resize(count);
        for (uint32_t i = 0; i < count; i++)
          if (!Read(el, out.items[i], depth + 1)) return false;
      }
    } else if (n.type == "string") {
      uint32_t len = r_.u32();
      if (len > r_.remaining()) return false;
      out.kind = Value::Kind::String;
      out.s.assign(reinterpret_cast<char const*>(data_ + r_.pos()), len);
      r_.skip(len);
      if (!kids.empty() && (t_.nodes[kids[0]].meta & 0x4000)) r_.align(4);
    } else if (n.type == "TypelessData") {
      uint32_t len = r_.u32();
      if (len > r_.remaining()) return false;
      out.kind = Value::Kind::Prims;
      out.elemSize = 1;
      out.elemKind = 'u';
      out.s.assign(reinterpret_cast<char const*>(data_ + r_.pos()), len);
      r_.skip(len);
    } else if (kids.empty()) {
      if (IsPrimitive(n.type, psize, pkind) && psize == n.size) {
        if (r_.remaining() < static_cast<size_t>(psize)) return false;
        SetPrimitive(out, reinterpret_cast<char const*>(data_ + r_.pos()), psize, pkind);
        r_.skip(static_cast<size_t>(psize));
      } else {
        if (n.size < 0) return false;
        r_.skip(static_cast<size_t>(n.size));
      }
    } else if (kids.size() == 1 && (t_.nodes[kids[0]].flags & 1)) {
      if (!Read(kids[0], out, depth + 1)) return false;  // vector / map wrapper
    } else {
      out.kind = Value::Kind::Object;
      out.fields.resize(kids.size());
      for (size_t k = 0; k < kids.size(); k++) {
        out.fields[k].first = t_.nodes[kids[k]].name;
        if (!Read(kids[k], out.fields[k].second, depth + 1)) return false;
      }
    }
    if (n.meta & 0x4000) r_.align(4);
    return r_.ok();
  }

  bool Skip(int idx, int depth) {
    if (!r_.ok() || depth > 64) return false;
    TNode const& n = t_.nodes[idx];
    auto const& kids = t_.kids[idx];
    if (n.flags & 1) {
      if (kids.size() < 2) return false;
      uint32_t count = r_.u32();
      int el = kids[1];
      if (t_.kids[el].empty() && t_.nodes[el].size > 0) {
        uint64_t bytes = static_cast<uint64_t>(count) * static_cast<uint64_t>(t_.nodes[el].size);
        if (bytes > r_.remaining()) return false;
        r_.skip(static_cast<size_t>(bytes));
      } else {
        if (count > r_.remaining()) return false;
        for (uint32_t i = 0; i < count; i++)
          if (!Skip(el, depth + 1)) return false;
      }
    } else if (n.type == "string" || n.type == "TypelessData") {
      uint32_t len = r_.u32();
      if (len > r_.remaining()) return false;
      r_.skip(len);
      if (n.type == "string" && !kids.empty() && (t_.nodes[kids[0]].meta & 0x4000)) r_.align(4);
    } else if (kids.empty()) {
      if (n.size < 0) return false;
      r_.skip(static_cast<size_t>(n.size));
    } else {
      for (int k : kids)
        if (!Skip(k, depth + 1)) return false;
    }
    if (n.meta & 0x4000) r_.align(4);
    return r_.ok();
  }

 private:
  TType const& t_;
  Reader r_;
  uint8_t const* data_;
};

std::string Lower(std::string_view s) {
  std::string o(s);
  for (auto& c : o) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return o;
}

std::string BaseName(std::string const& path) {
  auto slash = path.find_last_of("/\\");
  return slash == std::string::npos ? path : path.substr(slash + 1);
}

}  // namespace

// ---------------------------------------------------------------------------
// Value
// ---------------------------------------------------------------------------
Value const& Value::operator[](std::string_view key) const {
  if (kind != Kind::Object) return kNull;
  for (auto const& [k, v] : fields)
    if (k == key) return v;
  return kNull;
}

Value const& Value::at(size_t index) const {
  if (kind != Kind::Array || index >= items.size()) return kNull;
  return items[index];
}

size_t Value::size() const {
  if (kind == Kind::Array) return items.size();
  if (kind == Kind::Prims && elemSize > 0) return s.size() / static_cast<size_t>(elemSize);
  return 0;
}

double Value::Num(double fallback) const {
  switch (kind) {
    case Kind::Int: return static_cast<double>(i);
    case Kind::UInt: return static_cast<double>(u);
    case Kind::Float: return f;
    case Kind::Bool: return b ? 1 : 0;
    default: return fallback;
  }
}

int64_t Value::Int(int64_t fallback) const {
  switch (kind) {
    case Kind::Int: return i;
    case Kind::UInt: return static_cast<int64_t>(u);
    case Kind::Float: return static_cast<int64_t>(f);
    case Kind::Bool: return b ? 1 : 0;
    default: return fallback;
  }
}

double Value::PrimAt(size_t index) const {
  if (kind != Kind::Prims || index >= size()) return 0;
  Value v;
  SetPrimitive(v, s.data() + index * static_cast<size_t>(elemSize), elemSize, elemKind);
  return v.Num();
}

// ---------------------------------------------------------------------------
// AssetFile
// ---------------------------------------------------------------------------
struct AssetFile::Impl {
  mutable std::ifstream in;
  Layout layout;
  std::vector<SFile> files;
  std::unordered_map<std::string, ObjectRef> container;  // lower-case path
  std::vector<std::string> containerPaths;

  // Decompressed-block cache (most recently used first).
  mutable std::list<std::pair<size_t, std::vector<uint8_t>>> cache;
  mutable size_t cacheBytes = 0;
  static constexpr size_t kCacheLimit = 24u * 1024 * 1024;

  std::vector<uint8_t> const* Block(size_t bi, std::string& error) const {
    for (auto it = cache.begin(); it != cache.end(); ++it)
      if (it->first == bi) {
        cache.splice(cache.begin(), cache, it);
        return &cache.front().second;
      }
    auto const& b = layout.blocks[bi];
    std::vector<uint8_t> data(b.u), comp;
    if (!ReadBlockInto(in, b, comp, data.data(), error)) return nullptr;
    cacheBytes += data.size();
    cache.emplace_front(bi, std::move(data));
    while (cacheBytes > kCacheLimit && cache.size() > 2) {
      cacheBytes -= cache.back().second.size();
      cache.pop_back();
    }
    return &cache.front().second;
  }

  // Reads [offset, offset + size) of the uncompressed archive data.
  bool ReadRange(uint64_t offset, uint64_t size, std::string& out, std::string& error) const {
    if (offset > layout.total || size > layout.total - offset) {
      error = "read outside the bundle data";
      return false;
    }
    out.resize(static_cast<size_t>(size));
    auto const& blocks = layout.blocks;
    // First block containing `offset`.
    size_t lo = 0, hi = blocks.size();
    while (lo + 1 < hi) {
      size_t mid = (lo + hi) / 2;
      if (blocks[mid].dataOffset <= offset) lo = mid;
      else hi = mid;
    }
    uint64_t done = 0;
    for (size_t bi = lo; bi < blocks.size() && done < size; bi++) {
      auto const& b = blocks[bi];
      if (b.dataOffset + b.u <= offset + done) continue;
      auto const* data = Block(bi, error);
      if (data == nullptr) return false;
      uint64_t from = offset + done - b.dataOffset;
      uint64_t take = std::min<uint64_t>(b.u - from, size - done);
      std::memcpy(out.data() + done, data->data() + from, static_cast<size_t>(take));
      done += take;
    }
    if (done != size) {
      error = "bundle data ended early";
      return false;
    }
    return true;
  }

  bool ParseFile(Archive::Node const& node, SFile& f, std::string& error) {
    f.name = node.path;
    f.nodeOffset = node.offset;
    f.nodeSize = node.size;
    if (node.size < 48) return false;
    std::string head;
    if (!ReadRange(node.offset, 48, head, error)) return false;
    Reader h(reinterpret_cast<uint8_t const*>(head.data()), head.size());
    uint64_t metadataSize = h.u32be(), fileSize = h.u32be();
    uint32_t version = h.u32be();
    uint64_t dataOffset = h.u32be();
    if (version < 9 || version > 100) return false;
    h.u8();
    h.skip(3);
    size_t headerSize = 20;
    if (version >= 22) {
      metadataSize = h.u32be();
      fileSize = h.u64be();
      dataOffset = h.u64be();
      h.skip(8);
      headerSize = 48;
    }
    if (!h.ok() || fileSize == 0 || fileSize > node.size || dataOffset == 0 || dataOffset > fileSize ||
        metadataSize == 0 || metadataSize > fileSize)
      return false;  // not a serialized file (e.g. .resS)
    if (version < 17) {
      error = "bundle was built with a Unity version older than 2017 (serialized file version " +
              std::to_string(version) + ")";
      return false;
    }
    std::string meta;
    if (!ReadRange(node.offset, std::min<uint64_t>(headerSize + metadataSize, node.size), meta, error)) return false;
    auto const* data = reinterpret_cast<uint8_t const*>(meta.data());
    Reader r(data, meta.size());
    r.skip(headerSize);
    bool const big = version < 22 ? head[16] != 0 : head[16] != 0;
    f.bigEndian = big;
    if (big) {
      error = "big-endian serialized file";
      return false;
    }
    r.big(false);
    r.cstr(64);
    f.platform = static_cast<int32_t>(r.u32());
    f.typeTree = r.u8() != 0;
    uint32_t typeCount = r.u32();
    if (!r.ok() || typeCount > 100000) return false;
    for (uint32_t i = 0; i < typeCount && r.ok(); i++) {
      TType t;
      t.classId = static_cast<int32_t>(r.u32());
      r.u8();   // stripped
      r.u16();  // script type index
      if (t.classId == 114) r.skip(16);
      r.skip(16);
      if (f.typeTree) {
        uint32_t nodeCount = r.u32(), stringSize = r.u32();
        if (!r.ok() || nodeCount > 1000000 || stringSize > meta.size()) return false;
        struct Raw {
          uint32_t typeOff, nameOff;
        };
        std::vector<Raw> raw(nodeCount);
        t.nodes.resize(nodeCount);
        for (uint32_t n = 0; n < nodeCount && r.ok(); n++) {
          auto& node2 = t.nodes[n];
          r.u16();
          node2.level = r.u8();
          node2.flags = r.u8();
          raw[n].typeOff = r.u32();
          raw[n].nameOff = r.u32();
          node2.size = static_cast<int32_t>(r.u32());
          r.u32();
          node2.meta = r.u32();
          if (version >= 19) r.skip(8);
        }
        if (!r.ok() || stringSize > r.remaining()) return false;
        std::string strings(reinterpret_cast<char const*>(data + r.pos()), stringSize);
        r.skip(stringSize);
        auto str = [&](uint32_t off) -> std::string {
          if (off & 0x80000000u) return CommonString(off & 0x7FFFFFFFu);
          if (off >= strings.size()) return {};
          return std::string(strings.c_str() + off);
        };
        for (uint32_t n = 0; n < nodeCount; n++) {
          t.nodes[n].type = str(raw[n].typeOff);
          t.nodes[n].name = str(raw[n].nameOff);
        }
        t.kids.resize(nodeCount);
        std::vector<int> stack;
        for (uint32_t n = 0; n < nodeCount; n++) {
          while (!stack.empty() && t.nodes[stack.back()].level >= t.nodes[n].level) stack.pop_back();
          if (!stack.empty()) t.kids[stack.back()].push_back(static_cast<int>(n));
          stack.push_back(static_cast<int>(n));
        }
        if (version >= 21) {
          uint32_t deps = r.u32();
          if (deps > r.remaining() / 4) return false;
          r.skip(static_cast<size_t>(deps) * 4);
        }
      }
      f.types.push_back(std::move(t));
    }
    uint32_t objectCount = r.u32();
    if (!r.ok() || objectCount > 10'000'000) return false;
    for (uint32_t i = 0; i < objectCount && r.ok(); i++) {
      r.align(4);
      int64_t pathId = static_cast<int64_t>(r.u64());
      uint64_t start = version >= 22 ? r.u64() : r.u32();
      SObj o;
      o.start = start + dataOffset;
      o.size = r.u32();
      o.typeIndex = static_cast<int32_t>(r.u32());
      if (o.start > node.size || o.size > node.size - o.start) continue;
      f.objects[pathId] = o;
    }
    uint32_t scripts = r.u32();
    if (!r.ok() || scripts > 1000000) return false;
    for (uint32_t i = 0; i < scripts && r.ok(); i++) {
      r.u32();
      r.align(4);
      r.u64();
    }
    uint32_t externals = r.u32();
    if (!r.ok() || externals > 100000) return false;
    for (uint32_t i = 0; i < externals && r.ok(); i++) {
      r.cstr(1024);
      r.skip(16);
      r.u32();
      f.externals.push_back(r.cstr(4096));
    }
    return r.ok();
  }

  int FileIndexByName(std::string const& name) const {
    for (size_t i = 0; i < files.size(); i++)
      if (files[i].name == name) return static_cast<int>(i);
    return -1;
  }
};

AssetFile::AssetFile() : impl_(std::make_unique<Impl>()) {}
AssetFile::~AssetFile() = default;

bool AssetFile::Open(std::filesystem::path const& bundle, std::string& error) {
  impl_ = std::make_unique<Impl>();
  uint64_t fileSize = 0;
  if (!OpenBundle(bundle, impl_->in, fileSize, error)) return false;
  if (!ReadLayout(impl_->in, fileSize, impl_->layout, error, 8ull * 1024 * 1024 * 1024)) return false;
  for (auto const& node : impl_->layout.nodes) {
    SFile f;
    std::string err;
    if (impl_->ParseFile(node, f, err)) impl_->files.push_back(std::move(f));
    else if (!err.empty()) {
      error = err;
      return false;
    }
  }
  if (impl_->files.empty()) {
    error = "the bundle contains no Unity serialized file";
    return false;
  }
  if (!HasTypeTrees()) {
    error = "the bundle was built without type information (DisableWriteTypeTree), so its objects cannot be read";
    return false;
  }
  // AssetBundle container: asset path -> object.
  for (size_t fi = 0; fi < impl_->files.size(); fi++) {
    auto const& f = impl_->files[fi];
    for (auto const& [pathId, o] : f.objects) {
      if (o.typeIndex < 0 || static_cast<size_t>(o.typeIndex) >= f.types.size()) continue;
      if (f.types[o.typeIndex].classId != 142) continue;
      std::vector<std::string> only{"m_Container"};
      std::string err;
      auto v = Read({static_cast<int>(fi), pathId}, err, &only);
      if (!v) continue;
      Value const& c = (*v)["m_Container"];
      for (auto const& pair : c.items) {
        std::string path = pair["first"].Str();
        ObjectRef ref = Resolve({static_cast<int>(fi), pathId}, pair["second"]["asset"]);
        if (path.empty() || !ref) continue;
        std::string key = Lower(path);
        if (impl_->container.emplace(key, ref).second) impl_->containerPaths.push_back(path);
      }
    }
  }
  return true;
}

std::string const& AssetFile::UnityVersion() const { return impl_->layout.unityVersion; }

int32_t AssetFile::Platform() const { return impl_->files.empty() ? -1 : impl_->files.front().platform; }

bool AssetFile::HasTypeTrees() const {
  for (auto const& f : impl_->files)
    if (!f.typeTree) return false;
  return !impl_->files.empty();
}

ObjectRef AssetFile::FindAsset(std::string_view assetPath) const {
  auto it = impl_->container.find(Lower(assetPath));
  return it == impl_->container.end() ? ObjectRef{} : it->second;
}

std::vector<std::string> AssetFile::AssetPaths() const { return impl_->containerPaths; }

int32_t AssetFile::ClassOf(ObjectRef ref) const {
  if (ref.file < 0 || static_cast<size_t>(ref.file) >= impl_->files.size()) return -1;
  auto const& f = impl_->files[ref.file];
  auto it = f.objects.find(ref.pathId);
  if (it == f.objects.end() || it->second.typeIndex < 0 || static_cast<size_t>(it->second.typeIndex) >= f.types.size())
    return -1;
  return f.types[it->second.typeIndex].classId;
}

std::optional<Value> AssetFile::Read(ObjectRef ref, std::string& error, std::vector<std::string> const* onlyFields) const {
  if (ref.file < 0 || static_cast<size_t>(ref.file) >= impl_->files.size()) {
    error = "object outside the bundle";
    return std::nullopt;
  }
  auto const& f = impl_->files[ref.file];
  auto it = f.objects.find(ref.pathId);
  if (it == f.objects.end()) {
    error = "object " + std::to_string(ref.pathId) + " is not in the bundle";
    return std::nullopt;
  }
  auto const& o = it->second;
  if (o.typeIndex < 0 || static_cast<size_t>(o.typeIndex) >= f.types.size() || f.types[o.typeIndex].nodes.empty()) {
    error = "object has no type information";
    return std::nullopt;
  }
  std::string bytes;
  if (!impl_->ReadRange(f.nodeOffset + o.start, o.size, bytes, error)) return std::nullopt;
  TType const& t = f.types[o.typeIndex];
  NodeReader nr(t, reinterpret_cast<uint8_t const*>(bytes.data()), bytes.size());
  Value v;
  bool ok = true;
  if (onlyFields == nullptr) {
    ok = nr.Read(0, v, 0);
  } else {
    v.kind = Value::Kind::Object;
    for (int k : t.kids[0]) {
      std::string const& name = t.nodes[k].name;
      bool want = std::find(onlyFields->begin(), onlyFields->end(), name) != onlyFields->end();
      if (want) {
        v.fields.emplace_back(name, Value{});
        ok = nr.Read(k, v.fields.back().second, 1);
      } else {
        ok = nr.Skip(k, 1);
      }
      if (!ok) break;
      if (want && v.fields.size() == onlyFields->size()) break;
    }
  }
  if (!ok) {
    error = "object " + std::to_string(ref.pathId) + " (class " + std::to_string(t.classId) +
            ") does not match its type information";
    return std::nullopt;
  }
  return v;
}

ObjectRef AssetFile::Resolve(ObjectRef from, Value const& pptr) const {
  int64_t fileId = pptr["m_FileID"].Int();
  int64_t pathId = pptr["m_PathID"].Int();
  if (pathId == 0 || from.file < 0 || static_cast<size_t>(from.file) >= impl_->files.size()) return {};
  if (fileId == 0) return {from.file, pathId};
  auto const& ext = impl_->files[from.file].externals;
  if (fileId < 0 || static_cast<size_t>(fileId) > ext.size()) return {};
  int fi = impl_->FileIndexByName(BaseName(ext[static_cast<size_t>(fileId - 1)]));
  if (fi < 0) return {};
  return {fi, pathId};
}

bool AssetFile::IsBuiltin(ObjectRef from, Value const& pptr) const {
  int64_t fileId = pptr["m_FileID"].Int();
  if (fileId <= 0 || from.file < 0 || static_cast<size_t>(from.file) >= impl_->files.size()) return false;
  auto const& ext = impl_->files[from.file].externals;
  if (static_cast<size_t>(fileId) > ext.size()) return false;
  std::string e = Lower(ext[static_cast<size_t>(fileId - 1)]);
  return e.find("unity default resources") != std::string::npos || e.find("unity_builtin_extra") != std::string::npos;
}

bool AssetFile::ReadResource(std::string const& path, uint64_t offset, uint64_t size, std::string& out,
                             std::string& error) const {
  std::string name = BaseName(path);
  for (auto const& n : impl_->layout.nodes) {
    if (n.path != name) continue;
    if (offset > n.size || size > n.size - offset) {
      error = "resource range outside " + name;
      return false;
    }
    return impl_->ReadRange(n.offset + offset, size, out, error);
  }
  error = "resource " + name + " is not in the bundle";
  return false;
}

std::optional<bool> ShaderReadsVertexColor(Value const& shader) {
  std::string const& blob = shader["compressedBlob"].s;
  if (blob.empty()) return std::nullopt;
  // Flatten [platform][segment] (2021+) or [platform] (2019/2020) tables.
  auto flatten = [](Value const& v) {
    std::vector<uint64_t> out;
    if (v.kind == Value::Kind::Prims) {
      for (size_t i = 0; i < v.size(); i++) out.push_back(static_cast<uint64_t>(v.PrimAt(i)));
    } else {
      for (auto const& inner : v.items)
        for (size_t i = 0; i < inner.size(); i++) out.push_back(static_cast<uint64_t>(inner.PrimAt(i)));
    }
    return out;
  };
  auto offsets = flatten(shader["offsets"]), clen = flatten(shader["compressedLengths"]),
       dlen = flatten(shader["decompressedLengths"]);
  if (offsets.empty() || offsets.size() != clen.size() || offsets.size() != dlen.size()) return std::nullopt;
  std::vector<uint8_t> out;
  bool any = false;
  for (size_t i = 0; i < offsets.size(); i++) {
    if (offsets[i] > blob.size() || clen[i] > blob.size() - offsets[i] || dlen[i] > 64u * 1024 * 1024) return std::nullopt;
    out.assign(static_cast<size_t>(dlen[i]), 0);
    if (!Lz4DecompressBlock(reinterpret_cast<uint8_t const*>(blob.data() + offsets[i]), static_cast<size_t>(clen[i]),
                            out.data(), out.size()))
      return std::nullopt;
    any = true;
    static constexpr char kColor[] = "COLOR";
    if (std::search(out.begin(), out.end(), kColor, kColor + 5) != out.end()) return true;
  }
  return any ? std::optional<bool>(false) : std::nullopt;
}

}  // namespace vtr::unity
