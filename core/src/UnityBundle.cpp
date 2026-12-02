// Unity AssetBundle (UnityFS) reader/writer and Mesh m_IsReadable patcher.
//
// The LZ4 and LZMA block decoders below are copied unmodified from
// trail-b1az3r/vivify-quest (src/VivifyBundleConvert.cpp, commit 28f9b38),
// Copyright (c) 2026 vivify-quest and Contributors, used under the Trail
// Blazer Repository License (TBRL) 1.0: https://github.com/trail-b1az3r/vivify-quest
// The archive layout and type-tree walk follow the same project's
// VivifyBundleConvert.cpp / VivifySerializedFile.cpp; that code was rewritten
// here (modified) to keep only what VTR needs.

#include "vtr/UnityBundle.hpp"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iterator>

#include "vtr/Paths.hpp"

namespace vtr::unity {

namespace detail {

// LZ4 block decompression (covers both LZ4 and LZ4HC -- same block format).
// ---------------------------------------------------------------------------

bool Lz4DecompressBlock(uint8_t const* src, size_t srcSize, uint8_t* dst, size_t dstSize) {
  size_t sp = 0;
  size_t dp = 0;
  while (sp < srcSize) {
    uint8_t const token = src[sp++];

    size_t literalLength = token >> 4;
    if (literalLength == 15) {
      for (;;) {
        if (sp >= srcSize) return false;
        uint8_t const add = src[sp++];
        literalLength += add;
        if (add != 255) break;
        if (literalLength > dstSize) return false;
      }
    }
    if (literalLength > srcSize - sp) return false;
    if (literalLength > dstSize - dp) return false;
    std::memcpy(dst + dp, src + sp, literalLength);
    sp += literalLength;
    dp += literalLength;

    // The last sequence in a block is literals only and stops here.
    if (sp == srcSize) break;
    if (srcSize - sp < 2) return false;

    size_t const offset = static_cast<size_t>(src[sp]) | (static_cast<size_t>(src[sp + 1]) << 8);
    sp += 2;
    if (offset == 0 || offset > dp) return false;

    size_t matchLength = token & 0x0F;
    if (matchLength == 15) {
      for (;;) {
        if (sp >= srcSize) return false;
        uint8_t const add = src[sp++];
        matchLength += add;
        if (add != 255) break;
        if (matchLength > dstSize) return false;
      }
    }
    matchLength += 4;
    if (matchLength > dstSize - dp) return false;

    // Matches may overlap the bytes they produce, so this must stay a byte
    // copy rather than a memcpy/memmove.
    size_t matchPos = dp - offset;
    for (size_t i = 0; i < matchLength; i++) {
      dst[dp++] = dst[matchPos++];
    }
  }
  return dp == dstSize;
}


// ---------------------------------------------------------------------------
// LZMA1 decompression, following the reference LZMA specification decoder.
// Unity stores 5 property bytes followed by the raw stream, with the
// uncompressed size known from the archive tables rather than from the stream.
// ---------------------------------------------------------------------------

class LzmaDecoder {
 public:
  // props: the 5-byte LZMA property header (lclppb byte + 4-byte dictionary size).
  bool Decode(uint8_t const* props, uint8_t const* src, size_t srcSize, uint8_t* dst, size_t dstSize) {
    uint32_t d = props[0];
    if (d >= 9 * 5 * 5) return false;
    _lc = static_cast<unsigned>(d % 9);
    d /= 9;
    _lp = static_cast<unsigned>(d % 5);
    _pb = static_cast<unsigned>(d / 5);

    _src = src;
    _srcSize = srcSize;
    _srcPos = 0;
    _dst = dst;
    _dstSize = dstSize;
    _dstPos = 0;

    if (!RangeInit()) return false;

    _litProbs.assign(static_cast<size_t>(0x300) << (_lc + _lp), kProbInit);
    _isMatch.assign(kNumStates << kNumPosBitsMax, kProbInit);
    _isRep.assign(kNumStates, kProbInit);
    _isRepG0.assign(kNumStates, kProbInit);
    _isRepG1.assign(kNumStates, kProbInit);
    _isRepG2.assign(kNumStates, kProbInit);
    _isRep0Long.assign(kNumStates << kNumPosBitsMax, kProbInit);
    _posSlot.assign(static_cast<size_t>(kNumLenToPosStates) * (1u << 6), kProbInit);
    _specPos.assign(kNumFullDistances, kProbInit);
    _align.assign(1u << kNumAlignBits, kProbInit);
    _lenDecoder.Reset();
    _repLenDecoder.Reset();

    unsigned state = 0;
    uint32_t rep0 = 0;
    uint32_t rep1 = 0;
    uint32_t rep2 = 0;
    uint32_t rep3 = 0;

    while (_dstPos < _dstSize) {
      unsigned const posState = static_cast<unsigned>(_dstPos) & ((1u << _pb) - 1);
      if (DecodeBit(_isMatch[(state << kNumPosBitsMax) + posState]) == 0) {
        if (!DecodeLiteral(state, rep0)) return false;
        state = state < 4 ? 0 : (state < 10 ? state - 3 : state - 6);
        continue;
      }

      uint32_t len;
      if (DecodeBit(_isRep[state]) != 0) {
        if (_dstPos == 0) return false;
        if (static_cast<uint64_t>(rep0) >= _dstPos) return false;
        if (DecodeBit(_isRepG0[state]) == 0) {
          if (DecodeBit(_isRep0Long[(state << kNumPosBitsMax) + posState]) == 0) {
            state = state < 7 ? 9 : 11;
            _dst[_dstPos] = _dst[_dstPos - rep0 - 1];
            _dstPos++;
            continue;
          }
        } else {
          uint32_t dist;
          if (DecodeBit(_isRepG1[state]) == 0) {
            dist = rep1;
          } else {
            if (DecodeBit(_isRepG2[state]) == 0) {
              dist = rep2;
            } else {
              dist = rep3;
              rep3 = rep2;
            }
            rep2 = rep1;
          }
          rep1 = rep0;
          rep0 = dist;
        }
        if (static_cast<uint64_t>(rep0) >= _dstPos) return false;
        len = _repLenDecoder.Decode(*this, posState);
        state = state < 7 ? 8 : 11;
      } else {
        rep3 = rep2;
        rep2 = rep1;
        rep1 = rep0;
        len = _lenDecoder.Decode(*this, posState);
        state = state < 7 ? 7 : 10;
        rep0 = DecodeDistance(len);
        if (rep0 == 0xFFFFFFFFu) {
          // End-of-stream marker. Only valid if we already produced everything.
          return _dstPos == _dstSize;
        }
        if (static_cast<uint64_t>(rep0) >= _dstPos) return false;
      }

      len += kMatchMinLen;
      if (len > _dstSize - _dstPos) return false;
      size_t matchPos = _dstPos - rep0 - 1;
      for (uint32_t i = 0; i < len; i++) {
        _dst[_dstPos++] = _dst[matchPos++];
      }
      if (_corrupted) return false;
    }
    return !_corrupted && _dstPos == _dstSize;
  }

 private:
  static constexpr unsigned kNumBitModelTotalBits = 11;
  static constexpr unsigned kNumMoveBits = 5;
  static constexpr uint16_t kProbInit = (1u << kNumBitModelTotalBits) / 2;
  static constexpr unsigned kNumPosBitsMax = 4;
  static constexpr unsigned kNumStates = 12;
  static constexpr unsigned kNumLenToPosStates = 4;
  static constexpr unsigned kNumAlignBits = 4;
  static constexpr unsigned kEndPosModelIndex = 14;
  static constexpr unsigned kNumFullDistances = 1u << (kEndPosModelIndex >> 1);
  static constexpr uint32_t kMatchMinLen = 2;
  static constexpr uint32_t kTopValue = 1u << 24;

  uint8_t NextByte() {
    if (_srcPos >= _srcSize) {
      _corrupted = true;
      return 0;
    }
    return _src[_srcPos++];
  }

  bool RangeInit() {
    if (_srcSize < 5) return false;
    if (NextByte() != 0) return false;
    _code = 0;
    _range = 0xFFFFFFFFu;
    for (int i = 0; i < 4; i++) _code = (_code << 8) | NextByte();
    return _code != _range;
  }

  void Normalize() {
    if (_range < kTopValue) {
      _range <<= 8;
      _code = (_code << 8) | NextByte();
    }
  }

  unsigned DecodeBit(uint16_t& prob) {
    uint32_t const bound = (_range >> kNumBitModelTotalBits) * prob;
    unsigned symbol;
    if (_code < bound) {
      prob = static_cast<uint16_t>(prob + (((1u << kNumBitModelTotalBits) - prob) >> kNumMoveBits));
      _range = bound;
      symbol = 0;
    } else {
      prob = static_cast<uint16_t>(prob - (prob >> kNumMoveBits));
      _code -= bound;
      _range -= bound;
      symbol = 1;
    }
    Normalize();
    return symbol;
  }

  uint32_t DecodeDirectBits(unsigned count) {
    uint32_t result = 0;
    do {
      _range >>= 1;
      _code -= _range;
      uint32_t const t = 0u - (_code >> 31);
      _code += _range & t;
      if (_code == _range) _corrupted = true;
      Normalize();
      result <<= 1;
      result += t + 1;
    } while (--count);
    return result;
  }

  uint32_t BitTreeDecode(uint16_t* probs, unsigned numBits) {
    uint32_t m = 1;
    for (unsigned i = 0; i < numBits; i++) m = (m << 1) + DecodeBit(probs[m]);
    return m - (1u << numBits);
  }

  uint32_t BitTreeReverseDecode(uint16_t* probs, unsigned numBits) {
    uint32_t m = 1;
    uint32_t symbol = 0;
    for (unsigned i = 0; i < numBits; i++) {
      unsigned const bit = DecodeBit(probs[m]);
      m = (m << 1) + bit;
      symbol |= static_cast<uint32_t>(bit) << i;
    }
    return symbol;
  }

  struct LenDecoder {
    uint16_t choice = kProbInit;
    uint16_t choice2 = kProbInit;
    uint16_t low[1u << kNumPosBitsMax][8];
    uint16_t mid[1u << kNumPosBitsMax][8];
    uint16_t high[256];

    void Reset() {
      choice = kProbInit;
      choice2 = kProbInit;
      for (auto& row : low) std::fill(std::begin(row), std::end(row), kProbInit);
      for (auto& row : mid) std::fill(std::begin(row), std::end(row), kProbInit);
      std::fill(std::begin(high), std::end(high), kProbInit);
    }

    uint32_t Decode(LzmaDecoder& rc, unsigned posState) {
      if (rc.DecodeBit(choice) == 0) return rc.BitTreeDecode(low[posState], 3);
      if (rc.DecodeBit(choice2) == 0) return 8 + rc.BitTreeDecode(mid[posState], 3);
      return 16 + rc.BitTreeDecode(high, 8);
    }
  };

  bool DecodeLiteral(unsigned state, uint32_t rep0) {
    if (_dstPos >= _dstSize) return false;
    unsigned prevByte = _dstPos > 0 ? _dst[_dstPos - 1] : 0;
    size_t const litState =
        ((_dstPos & ((1u << _lp) - 1)) << _lc) + (prevByte >> (8 - _lc));
    uint16_t* probs = _litProbs.data() + (static_cast<size_t>(0x300) * litState);

    unsigned symbol = 1;
    if (state >= 7) {
      if (static_cast<uint64_t>(rep0) + 1 > _dstPos) return false;
      unsigned matchByte = _dst[_dstPos - rep0 - 1];
      do {
        unsigned const matchBit = (matchByte >> 7) & 1;
        matchByte = static_cast<unsigned>(matchByte << 1) & 0xFF;
        unsigned const bit = DecodeBit(probs[((1 + matchBit) << 8) + symbol]);
        symbol = (symbol << 1) | bit;
        if (matchBit != bit) break;
      } while (symbol < 0x100);
    }
    while (symbol < 0x100) symbol = (symbol << 1) | DecodeBit(probs[symbol]);
    _dst[_dstPos++] = static_cast<uint8_t>(symbol);
    return !_corrupted;
  }

  uint32_t DecodeDistance(uint32_t len) {
    unsigned lenState = len < kNumLenToPosStates ? static_cast<unsigned>(len) : kNumLenToPosStates - 1;
    uint32_t const posSlot = BitTreeDecode(_posSlot.data() + (static_cast<size_t>(lenState) << 6), 6);
    if (posSlot < 4) return posSlot;

    unsigned const numDirectBits = static_cast<unsigned>((posSlot >> 1) - 1);
    uint32_t dist = (2 | (posSlot & 1)) << numDirectBits;
    if (posSlot < kEndPosModelIndex) {
      dist += BitTreeReverseDecode(_specPos.data() + dist - posSlot, numDirectBits);
    } else {
      dist += DecodeDirectBits(numDirectBits - kNumAlignBits) << kNumAlignBits;
      dist += BitTreeReverseDecode(_align.data(), kNumAlignBits);
    }
    return dist;
  }

  uint8_t const* _src = nullptr;
  size_t _srcSize = 0;
  size_t _srcPos = 0;
  uint8_t* _dst = nullptr;
  size_t _dstSize = 0;
  size_t _dstPos = 0;

  uint32_t _range = 0;
  uint32_t _code = 0;
  bool _corrupted = false;

  unsigned _lc = 0;
  unsigned _lp = 0;
  unsigned _pb = 0;

  std::vector<uint16_t> _litProbs;
  std::vector<uint16_t> _isMatch;
  std::vector<uint16_t> _isRep;
  std::vector<uint16_t> _isRepG0;
  std::vector<uint16_t> _isRepG1;
  std::vector<uint16_t> _isRepG2;
  std::vector<uint16_t> _isRep0Long;
  std::vector<uint16_t> _posSlot;
  std::vector<uint16_t> _specPos;
  std::vector<uint16_t> _align;
  LenDecoder _lenDecoder;
  LenDecoder _repLenDecoder;
};


// ---------------------------------------------------------------------------
// Byte reader (big-endian header fields; serialized-file fields follow the
// file's endianness flag).
// ---------------------------------------------------------------------------
class Reader {
 public:
  Reader(uint8_t const* data, size_t size) : data_(data), size_(size) {}
  bool ok() const { return ok_; }
  size_t pos() const { return pos_; }
  size_t remaining() const { return pos_ <= size_ ? size_ - pos_ : 0; }
  void big(bool b) { big_ = b; }
  void skip(size_t n) {
    if (n > remaining()) {
      ok_ = false;
      pos_ = size_;
      return;
    }
    pos_ += n;
  }
  void align(size_t a) {
    size_t r = pos_ % a;
    if (r) skip(a - r);
  }
  uint8_t u8() {
    if (!remaining()) {
      ok_ = false;
      return 0;
    }
    return data_[pos_++];
  }
  uint64_t uN(int n, bool bigEndian) {
    if (remaining() < static_cast<size_t>(n)) {
      ok_ = false;
      pos_ = size_;
      return 0;
    }
    uint64_t v = 0;
    for (int i = 0; i < n; i++) {
      uint64_t b = data_[pos_ + i];
      v |= bigEndian ? b << (8 * (n - 1 - i)) : b << (8 * i);
    }
    pos_ += n;
    return v;
  }
  uint16_t u16() { return static_cast<uint16_t>(uN(2, big_)); }
  uint32_t u32() { return static_cast<uint32_t>(uN(4, big_)); }
  uint64_t u64() { return uN(8, big_); }
  uint16_t u16be() { return static_cast<uint16_t>(uN(2, true)); }
  uint32_t u32be() { return static_cast<uint32_t>(uN(4, true)); }
  uint64_t u64be() { return uN(8, true); }
  std::string cstr(size_t max) {
    std::string s;
    while (ok_ && s.size() <= max) {
      uint8_t c = u8();
      if (!ok_) break;
      if (c == 0) return s;
      s.push_back(static_cast<char>(c));
    }
    ok_ = false;
    return s;
  }

 private:
  uint8_t const* data_;
  size_t size_;
  size_t pos_ = 0;
  bool ok_ = true;
  bool big_ = true;
};

constexpr uint32_t kCompressionMask = 0x3F;
constexpr uint32_t kBlocksInfoAtEnd = 0x80;
constexpr uint32_t kCombined = 0x40;
constexpr uint32_t kPaddingAtStart = 0x200;
constexpr uint32_t kBlockSize = 128 * 1024;

bool Decompress(uint32_t method, uint8_t const* src, size_t srcSize, uint8_t* dst, size_t dstSize, std::string& err) {
  switch (method) {
    case 0:
      if (srcSize != dstSize) break;
      std::memcpy(dst, src, dstSize);
      return true;
    case 1:
      if (srcSize < 5) break;
      {
        LzmaDecoder d;
        if (d.Decode(src, src + 5, srcSize - 5, dst, dstSize)) return true;
      }
      break;
    case 2:
    case 3:
      if (Lz4DecompressBlock(src, srcSize, dst, dstSize)) return true;
      break;
    default:
      err = "unsupported compression id " + std::to_string(method);
      return false;
  }
  err = "a compressed block is corrupt";
  return false;
}

void PutU16(std::vector<uint8_t>& o, uint16_t v) {
  o.push_back(static_cast<uint8_t>(v >> 8));
  o.push_back(static_cast<uint8_t>(v));
}
void PutU32(std::vector<uint8_t>& o, uint32_t v) {
  for (int s = 24; s >= 0; s -= 8) o.push_back(static_cast<uint8_t>(v >> s));
}
void PutU64(std::vector<uint8_t>& o, uint64_t v) {
  for (int s = 56; s >= 0; s -= 8) o.push_back(static_cast<uint8_t>(v >> s));
}
void PutStr(std::vector<uint8_t>& o, std::string const& s) {
  o.insert(o.end(), s.begin(), s.end());
  o.push_back(0);
}

// ---------------------------------------------------------------------------
// Serialized files and type trees.
// ---------------------------------------------------------------------------
struct TypeNode {
  uint8_t level = 0, typeFlags = 0;
  uint32_t nameOffset = 0;
  int32_t byteSize = 0;
  uint32_t metaFlag = 0;
};

struct SerializedType {
  int32_t classId = 0;
  std::vector<TypeNode> nodes;
  std::string strings;
};

struct ObjectEntry {
  uint64_t start = 0;  // absolute within the node
  uint32_t size = 0;
  int32_t typeIndex = -1;
};

std::string NodeName(SerializedType const& t, TypeNode const& n) {
  if (n.nameOffset & 0x80000000u) return {};  // Unity's built-in common strings; not needed here
  if (n.nameOffset >= t.strings.size()) return {};
  return std::string(t.strings.c_str() + n.nameOffset);
}

std::vector<size_t> Children(std::vector<TypeNode> const& nodes, size_t parent) {
  std::vector<size_t> c;
  for (size_t i = parent + 1; i < nodes.size(); i++) {
    if (nodes[i].level <= nodes[parent].level) break;
    if (nodes[i].level == nodes[parent].level + 1) c.push_back(i);
  }
  return c;
}

// Advances past one field described by node `idx`.
void Walk(Reader& r, SerializedType const& t, size_t idx, int depth) {
  if (!r.ok() || idx >= t.nodes.size()) return;
  if (depth > 48) {
    r.skip(r.remaining());
    return;
  }
  TypeNode const& n = t.nodes[idx];
  auto kids = Children(t.nodes, idx);
  if (n.typeFlags & 0x1) {  // array: [size, data]
    if (kids.size() < 2) {
      r.skip(r.remaining());
      return;
    }
    uint32_t count = r.u32();
    if (!r.ok()) return;
    TypeNode const& el = t.nodes[kids[1]];
    if (el.byteSize > 0 && Children(t.nodes, kids[1]).empty()) {
      uint64_t bytes = static_cast<uint64_t>(count) * static_cast<uint64_t>(el.byteSize);
      if (bytes > r.remaining()) {
        r.skip(r.remaining());
        return;
      }
      r.skip(static_cast<size_t>(bytes));
    } else {
      if (count > r.remaining()) {
        r.skip(r.remaining());
        return;
      }
      for (uint32_t i = 0; i < count && r.ok(); i++) Walk(r, t, kids[1], depth + 1);
    }
  } else if (kids.empty()) {
    if (n.byteSize < 0) {
      r.skip(r.remaining());
      return;
    }
    r.skip(static_cast<size_t>(n.byteSize));
  } else {
    for (size_t k : kids) Walk(r, t, k, depth + 1);
  }
  if (n.metaFlag & 0x4000) r.align(4);
}

struct SerializedFile {
  bool parsed = false;
  bool typeTree = false;
  bool bigEndian = false;
  size_t platformOffset = 0;  // m_TargetPlatform, relative to the node
  int32_t platform = -1;
  std::vector<SerializedType> types;
  std::vector<ObjectEntry> objects;
};

SerializedFile ParseSerialized(uint8_t const* data, size_t size) {
  SerializedFile f;
  if (size < 48) return f;
  Reader r(data, size);
  uint64_t metadataSize = r.u32be(), fileSize = r.u32be();
  uint32_t version = r.u32be();
  uint64_t dataOffset = r.u32be();
  if (!r.ok() || version < 9 || version > 100) return f;
  bool bigEndian = r.u8() != 0;
  r.skip(3);
  if (version >= 22) {
    metadataSize = r.u32be();
    fileSize = r.u64be();
    dataOffset = r.u64be();
    r.skip(8);
  }
  if (!r.ok() || fileSize == 0 || fileSize > size || dataOffset == 0 || dataOffset > fileSize || metadataSize == 0 ||
      metadataSize > fileSize)
    return f;  // e.g. a .resS payload node
  r.big(bigEndian);
  f.bigEndian = bigEndian;
  r.cstr(64);  // unity version
  f.platformOffset = r.pos();
  f.platform = static_cast<int32_t>(r.u32());
  f.typeTree = version >= 13 ? r.u8() != 0 : true;
  uint32_t typeCount = r.u32();
  if (!r.ok() || typeCount > 100000) return f;
  for (uint32_t i = 0; i < typeCount && r.ok(); i++) {
    SerializedType t;
    t.classId = static_cast<int32_t>(r.u32());
    if (version >= 16) r.u8();
    if (version >= 17) r.u16();
    if (version >= 13) {
      bool scriptHash = (version < 16 && t.classId < 0) || (version >= 16 && t.classId == 114);
      if (scriptHash) r.skip(16);
      r.skip(16);
    }
    if (f.typeTree) {
      uint32_t nodeCount = r.u32(), stringSize = r.u32();
      if (!r.ok() || nodeCount > 1000000 || stringSize > size) return f;
      for (uint32_t n = 0; n < nodeCount && r.ok(); n++) {
        TypeNode node;
        r.u16();  // version
        node.level = r.u8();
        node.typeFlags = r.u8();
        r.u32();  // type string
        node.nameOffset = r.u32();
        node.byteSize = static_cast<int32_t>(r.u32());
        r.u32();  // index
        node.metaFlag = r.u32();
        if (version >= 19) r.skip(8);
        t.nodes.push_back(node);
      }
      if (!r.ok() || stringSize > r.remaining()) return f;
      t.strings.assign(reinterpret_cast<char const*>(data + r.pos()), stringSize);
      r.skip(stringSize);
      if (version >= 21) {
        uint32_t deps = r.u32();
        if (deps < size) r.skip(static_cast<size_t>(deps) * 4);
      }
    }
    f.types.push_back(std::move(t));
  }
  uint32_t objectCount = r.u32();
  if (!r.ok() || objectCount > 10'000'000) return f;
  for (uint32_t i = 0; i < objectCount && r.ok(); i++) {
    if (version >= 14) r.align(4);
    r.u64();  // path id
    uint64_t start = version >= 22 ? r.u64() : r.u32();
    ObjectEntry o;
    o.start = start + dataOffset;
    o.size = r.u32();
    o.typeIndex = static_cast<int32_t>(r.u32());
    f.objects.push_back(o);
  }
  f.parsed = r.ok();
  return f;
}

}  // namespace detail
using namespace detail;

namespace detail {

struct BlockRef {
  uint32_t u = 0, c = 0;
  uint16_t f = 0;
  uint64_t fileOffset = 0, dataOffset = 0;
};

struct Layout {
  uint32_t formatVersion = 0;
  std::string unityVersion, unityRevision;
  std::vector<BlockRef> blocks;
  std::vector<Archive::Node> nodes;
  uint64_t total = 0;
  uint32_t maxU = 0, maxC = 0;
};

bool ReadAt(std::ifstream& in, uint64_t offset, size_t count, std::vector<uint8_t>& out) {
  out.resize(count);
  if (count == 0) return true;
  in.clear();
  in.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
  return static_cast<bool>(in.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(count)));
}

// Reads only the header and the block/directory table, never the data.
bool ReadLayout(std::ifstream& in, uint64_t fileSize, Layout& L, std::string& error, uint64_t maxUncompressed) {
  std::vector<uint8_t> head;
  if (!ReadAt(in, 0, static_cast<size_t>(std::min<uint64_t>(fileSize, 512)), head)) {
    error = "cannot read bundle";
    return false;
  }
  Reader r(head.data(), head.size());
  if (r.cstr(16) != "UnityFS") {
    error = "not a UnityFS bundle";
    return false;
  }
  L.formatVersion = r.u32be();
  L.unityVersion = r.cstr(64);
  L.unityRevision = r.cstr(64);
  r.u64be();  // total size
  uint32_t compressedInfo = r.u32be(), uncompressedInfo = r.u32be(), flags = r.u32be();
  if (!r.ok() || uncompressedInfo == 0 || uncompressedInfo > 64u * 1024 * 1024) {
    error = "bundle header is corrupt";
    return false;
  }
  if (L.formatVersion >= 7) r.align(16);
  uint64_t afterHeader = r.pos(), infoAt, blocksAt;
  if (flags & kBlocksInfoAtEnd) {
    if (compressedInfo > fileSize) {
      error = "bundle header is corrupt";
      return false;
    }
    infoAt = fileSize - compressedInfo;
    blocksAt = afterHeader;
  } else {
    infoAt = afterHeader;
    blocksAt = afterHeader + compressedInfo;
  }
  if (flags & kPaddingAtStart) blocksAt += (16 - blocksAt % 16) % 16;
  std::vector<uint8_t> infoRaw;
  if (infoAt + compressedInfo > fileSize || !ReadAt(in, infoAt, compressedInfo, infoRaw)) {
    error = "bundle block table is out of bounds";
    return false;
  }
  std::vector<uint8_t> info(uncompressedInfo);
  if (!Decompress(flags & kCompressionMask, infoRaw.data(), infoRaw.size(), info.data(), info.size(), error)) return false;
  Reader ir(info.data(), info.size());
  ir.skip(16);
  uint32_t blockCount = ir.u32be();
  if (!ir.ok() || blockCount > (1u << 22)) {
    error = "bundle block table is corrupt";
    return false;
  }
  uint64_t fileOffset = blocksAt;
  L.blocks.resize(blockCount);
  for (auto& b : L.blocks) {
    b.u = ir.u32be();
    b.c = ir.u32be();
    b.f = ir.u16be();
    b.fileOffset = fileOffset;
    b.dataOffset = L.total;
    fileOffset += b.c;
    L.total += b.u;
    L.maxU = std::max(L.maxU, b.u);
    L.maxC = std::max(L.maxC, b.c);
  }
  uint32_t nodeCount = ir.u32be();
  if (!ir.ok() || nodeCount > (1u << 20) || L.total > maxUncompressed || fileOffset > fileSize) {
    error = fileOffset > fileSize ? "bundle blocks run past the end of the file" : "bundle is corrupt or too large";
    return false;
  }
  L.nodes.resize(nodeCount);
  for (auto& n : L.nodes) {
    n.offset = ir.u64be();
    n.size = ir.u64be();
    n.flags = ir.u32be();
    n.path = ir.cstr(1024);
  }
  if (!ir.ok()) {
    error = "bundle directory is corrupt";
    return false;
  }
  for (auto const& n : L.nodes)
    if (n.offset > L.total || n.size > L.total - n.offset) {
      error = "bundle directory points outside the data";
      return false;
    }
  return true;
}

bool ReadBlockInto(std::ifstream& in, BlockRef const& b, std::vector<uint8_t>& comp, uint8_t* dst, std::string& error) {
  if (!ReadAt(in, b.fileOffset, b.c, comp)) {
    error = "bundle block could not be read";
    return false;
  }
  return Decompress(b.f & kCompressionMask, comp.data(), comp.size(), dst, b.u, error);
}

bool OpenBundle(std::filesystem::path const& file, std::ifstream& in, uint64_t& size, std::string& error) {
  std::error_code ec;
  if (!std::filesystem::is_regular_file(std::filesystem::symlink_status(file, ec))) {
    error = "bundle is not a regular file";
    return false;
  }
  size = std::filesystem::file_size(file, ec);
  if (ec) {
    error = "cannot stat bundle";
    return false;
  }
  in.open(file, std::ios::binary);
  if (!in) {
    error = "cannot open bundle";
    return false;
  }
  return true;
}

}  // namespace detail

std::optional<uint64_t> AvailableMemoryBytes() {
  std::ifstream in("/proc/meminfo");
  std::string key;
  uint64_t value = 0;
  std::string unit;
  while (in >> key >> value >> unit)
    if (key == "MemAvailable:") return value * 1024;
  return std::nullopt;
}

bool ReadArchive(std::filesystem::path const& file, Archive& out, std::string& error, uint64_t maxUncompressed) {
  std::ifstream in;
  uint64_t size = 0;
  if (!OpenBundle(file, in, size, error)) return false;
  Layout L;
  if (!ReadLayout(in, size, L, error, maxUncompressed)) return false;
  out.formatVersion = L.formatVersion;
  out.unityVersion = L.unityVersion;
  out.unityRevision = L.unityRevision;
  out.nodes = L.nodes;
  out.data.assign(static_cast<size_t>(L.total), 0);
  std::vector<uint8_t> comp;
  for (auto const& b : L.blocks)
    if (!ReadBlockInto(in, b, comp, out.data.data() + b.dataOffset, error)) return false;
  return true;
}

namespace {
// Header + block table for `total` bytes of stored data; the data follows.
std::vector<uint8_t> ArchiveHeaderBytes(Archive const& a, uint64_t total) {
  std::vector<uint8_t> info(16, 0);  // hash: not checked by Unity for stored blocks
  uint64_t remaining = total;
  PutU32(info, static_cast<uint32_t>((remaining + kBlockSize - 1) / kBlockSize));
  while (remaining > 0) {
    uint32_t chunk = static_cast<uint32_t>(std::min<uint64_t>(remaining, kBlockSize));
    PutU32(info, chunk);
    PutU32(info, chunk);
    PutU16(info, 0);
    remaining -= chunk;
  }
  PutU32(info, static_cast<uint32_t>(a.nodes.size()));
  for (auto const& n : a.nodes) {
    PutU64(info, n.offset);
    PutU64(info, n.size);
    PutU32(info, n.flags);
    PutStr(info, n.path);
  }
  std::vector<uint8_t> out;
  PutStr(out, "UnityFS");
  PutU32(out, a.formatVersion);
  PutStr(out, a.unityVersion);
  PutStr(out, a.unityRevision);
  size_t sizeAt = out.size();
  PutU64(out, 0);
  PutU32(out, static_cast<uint32_t>(info.size()));
  PutU32(out, static_cast<uint32_t>(info.size()));
  PutU32(out, kCombined);
  if (a.formatVersion >= 7)
    while (out.size() % 16) out.push_back(0);
  out.insert(out.end(), info.begin(), info.end());
  uint64_t fileTotal = out.size() + total;
  for (int i = 0; i < 8; i++) out[sizeAt + i] = static_cast<uint8_t>(fileTotal >> (56 - 8 * i));
  return out;
}
}  // namespace

std::vector<uint8_t> WriteArchive(Archive const& a) {
  std::vector<uint8_t> out = ArchiveHeaderBytes(a, a.data.size());
  out.insert(out.end(), a.data.begin(), a.data.end());
  return out;
}

bool WriteArchiveFile(Archive const& a, std::filesystem::path const& dest, std::string& error) {
  std::error_code ec;
  std::filesystem::create_directories(dest.parent_path(), ec);
  std::filesystem::path tmp = dest;
  tmp += ".part";
  {
    std::ofstream os(tmp, std::ios::binary | std::ios::trunc);
    if (!os) {
      error = "cannot write " + tmp.string();
      return false;
    }
    auto header = ArchiveHeaderBytes(a, a.data.size());
    os.write(reinterpret_cast<char const*>(header.data()), static_cast<std::streamsize>(header.size()));
    os.write(reinterpret_cast<char const*>(a.data.data()), static_cast<std::streamsize>(a.data.size()));
    os.flush();
    if (!os) {
      os.close();
      std::filesystem::remove(tmp, ec);
      error = "writing the bundle copy failed (out of space?)";
      return false;
    }
  }
  std::filesystem::rename(tmp, dest, ec);
  if (ec) {
    std::filesystem::remove(tmp, ec);
    error = "cannot move the bundle copy into place";
    return false;
  }
  return true;
}

namespace {
// Sets m_IsReadable on every Mesh/Texture2D of one serialized file in place.
void MarkNodeReadable(uint8_t* base, size_t size, BundleSummary& s) {
  SerializedFile f = ParseSerialized(base, size);
  if (!f.parsed) return;
  s.serializedFiles++;
  for (auto const& o : f.objects) {
    if (o.typeIndex < 0 || static_cast<size_t>(o.typeIndex) >= f.types.size()) continue;
    auto const& t = f.types[static_cast<size_t>(o.typeIndex)];
    bool const isMesh = t.classId == kClassMesh;
    if (!isMesh && t.classId != kClassTexture2D) continue;
    if (!f.typeTree || t.nodes.empty() || o.start > size || o.size > size - o.start) {
      if (isMesh) s.meshesWithoutTypeTree++;
      continue;
    }
    Reader r(base + o.start, o.size);
    r.big(f.bigEndian);
    bool found = false;
    for (size_t child : Children(t.nodes, 0)) {
      if (!r.ok()) break;
      size_t before = r.pos();
      bool isFlag = NodeName(t, t.nodes[child]) == "m_IsReadable";
      Walk(r, t, child, 1);
      if (!isFlag) continue;
      if (t.nodes[child].byteSize == 1 && r.ok() && before < o.size) {
        uint8_t& flag = base[o.start + before];
        if (flag <= 1) {  // only touch a byte that really is a bool
          found = true;
          if (isMesh) {
            s.meshes++;
            if (flag) s.meshesAlreadyReadable++;
            else s.meshesPatched++;
          } else {
            s.textures++;
            if (!flag) s.texturesPatched++;
          }
          flag = 1;
        }
      }
      break;
    }
    if (!found && isMesh) s.meshesWithoutTypeTree++;
  }
}

// Sets m_TargetPlatform of one serialized file to Android in place.
void RetargetNode(uint8_t* base, size_t size, BundleSummary& s) {
  SerializedFile f = ParseSerialized(base, size);
  if (!f.parsed || f.platformOffset + 4 > size) return;
  if (s.sourcePlatform < 0) s.sourcePlatform = f.platform;
  if (f.platform == kBuildTargetAndroid) return;
  uint32_t v = static_cast<uint32_t>(kBuildTargetAndroid);
  for (int i = 0; i < 4; i++) base[f.platformOffset + i] = static_cast<uint8_t>(f.bigEndian ? v >> (8 * (3 - i)) : v >> (8 * i));
  s.retargeted++;
}
}  // namespace

BundleSummary MarkMeshesReadable(Archive& archive) {
  BundleSummary s;
  s.unityVersion = archive.unityVersion;
  for (auto const& node : archive.nodes) MarkNodeReadable(archive.data.data() + node.offset, static_cast<size_t>(node.size), s);
  s.ok = true;
  return s;
}

std::string BuildTargetName(int32_t target) {
  switch (target) {
    case 2: return "StandaloneOSX";
    case 5: return "StandaloneWindows";
    case 9: return "iOS";
    case 13: return "Android";
    case 19: return "StandaloneWindows64";
    case 20: return "WebGL";
    case 24: return "StandaloneLinux64";
    default: return "BuildTarget " + std::to_string(target);
  }
}

void RetargetToAndroid(Archive& archive, BundleSummary& summary) {
  for (auto const& node : archive.nodes) RetargetNode(archive.data.data() + node.offset, static_cast<size_t>(node.size), summary);
}

BundleSummary MakeReadableCopy(std::filesystem::path const& source, std::filesystem::path const& dest,
                               CopyOptions const& options) {
  // Streamed: only the serialized files (small; mesh vertex and texture pixel
  // data live in the .resS nodes) are held in memory, plus one block at a
  // time. The old version held the whole compressed and decompressed bundle
  // at once, which on Quest could get the game killed for memory.
  BundleSummary s;
  std::ifstream in;
  uint64_t fileSize = 0;
  if (!OpenBundle(source, in, fileSize, s.error)) return s;
  Layout L;
  if (!ReadLayout(in, fileSize, L, s.error, 4ull * 1024 * 1024 * 1024)) return s;
  s.unityVersion = L.unityVersion;

  auto isSerialized = [](Archive::Node const& n) {
    if (n.flags & 4) return true;  // ArchiveNodeFlags.SerializedFile
    auto dot = n.path.rfind('.');
    return dot == std::string::npos || n.path.find('/', dot) != std::string::npos;
  };
  std::vector<size_t> serialized;
  uint64_t serializedBytes = 0;
  for (size_t i = 0; i < L.nodes.size(); i++)
    if (isSerialized(L.nodes[i])) {
      serialized.push_back(i);
      serializedBytes += L.nodes[i].size;
    }
  uint64_t const needed = serializedBytes + L.maxU + L.maxC;
  s.memoryNeeded = needed;
  if (auto avail = options.availableMemory ? options.availableMemory : AvailableMemoryBytes()) {
    s.memoryAvailable = *avail;
    if (needed > *avail / 2) {
      s.error = "needs about " + std::to_string(needed >> 20) + " MB of free memory but only " +
                std::to_string(*avail >> 20) + " MB is available";
      return s;
    }
  }

  // Pass 1: decompress block by block, keeping only the serialized files.
  std::vector<std::vector<uint8_t>> files(serialized.size());
  for (size_t k = 0; k < serialized.size(); k++) files[k].resize(static_cast<size_t>(L.nodes[serialized[k]].size));
  std::vector<uint8_t> buf(L.maxU), comp;
  auto overlap = [&](BlockRef const& b, size_t k, auto&& fn) {
    auto const& n = L.nodes[serialized[k]];
    uint64_t lo = std::max(b.dataOffset, n.offset), hi = std::min(b.dataOffset + b.u, n.offset + n.size);
    if (lo < hi) fn(static_cast<size_t>(lo - b.dataOffset), static_cast<size_t>(lo - n.offset), static_cast<size_t>(hi - lo));
  };
  bool single = false;  // a one-block bundle stays decoded in `buf` for pass 2
  for (size_t bi = 0; bi < L.blocks.size(); bi++) {
    auto const& b = L.blocks[bi];
    bool touches = false;
    for (size_t k = 0; k < serialized.size(); k++) overlap(b, k, [&](size_t, size_t, size_t) { touches = true; });
    if (!touches) continue;
    if (!ReadBlockInto(in, b, comp, buf.data(), s.error)) return s;
    single = L.blocks.size() == 1;
    for (size_t k = 0; k < serialized.size(); k++)
      overlap(b, k, [&](size_t from, size_t to, size_t len) { std::memcpy(files[k].data() + to, buf.data() + from, len); });
    if (options.progress) options.progress(0.5f * static_cast<float>(bi + 1) / static_cast<float>(L.blocks.size()));
  }

  // Patch the serialized files.
  for (auto& f : files) {
    if (options.retargetToAndroid) RetargetNode(f.data(), f.size(), s);
    if (options.markReadable) MarkNodeReadable(f.data(), f.size(), s);
  }

  // Pass 2: write the uncompressed copy, overlaying the patched files.
  std::error_code ec;
  std::filesystem::create_directories(dest.parent_path(), ec);
  std::filesystem::path tmp = dest;
  tmp += ".part";
  {
    std::ofstream os(tmp, std::ios::binary | std::ios::trunc);
    if (!os) {
      s.error = "cannot write " + tmp.string();
      return s;
    }
    Archive header;
    header.formatVersion = L.formatVersion;
    header.unityVersion = L.unityVersion;
    header.unityRevision = L.unityRevision;
    header.nodes = L.nodes;
    auto bytes = ArchiveHeaderBytes(header, L.total);
    os.write(reinterpret_cast<char const*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    for (size_t bi = 0; bi < L.blocks.size() && os; bi++) {
      auto const& b = L.blocks[bi];
      if (!single && !ReadBlockInto(in, b, comp, buf.data(), s.error)) {
        os.close();
        std::filesystem::remove(tmp, ec);
        return s;
      }
      for (size_t k = 0; k < serialized.size(); k++)
        overlap(b, k, [&](size_t from, size_t to, size_t len) { std::memcpy(buf.data() + from, files[k].data() + to, len); });
      os.write(reinterpret_cast<char const*>(buf.data()), static_cast<std::streamsize>(b.u));
      if (options.progress) options.progress(0.5f + 0.5f * static_cast<float>(bi + 1) / static_cast<float>(L.blocks.size()));
    }
    os.flush();
    if (!os) {
      os.close();
      std::filesystem::remove(tmp, ec);
      s.error = "writing the bundle copy failed (out of space?)";
      return s;
    }
  }
  std::filesystem::rename(tmp, dest, ec);
  if (ec) {
    std::filesystem::remove(tmp, ec);
    s.error = "cannot move the bundle copy into place";
    return s;
  }
  s.ok = true;
  return s;
}

}  // namespace vtr::unity

// CPU object reader (vtr/UnityAssets.hpp); shares the archive code above.
#include "UnityAssets.inl"
