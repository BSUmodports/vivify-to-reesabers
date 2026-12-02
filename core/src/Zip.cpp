#include "vtr/Zip.hpp"

#include <zlib.h>

#include "vtr/Hash.hpp"
#include "vtr/Paths.hpp"

namespace vtr::zip {

namespace {
void U16(std::string& s, uint16_t v) {
  s.push_back(static_cast<char>(v & 0xFF));
  s.push_back(static_cast<char>(v >> 8));
}
void U32(std::string& s, uint32_t v) {
  for (int i = 0; i < 4; i++) s.push_back(static_cast<char>((v >> (8 * i)) & 0xFF));
}
uint16_t R16(std::string const& s, size_t at) {
  return static_cast<uint16_t>(static_cast<unsigned char>(s[at]) | (static_cast<unsigned char>(s[at + 1]) << 8));
}
uint32_t R32(std::string const& s, size_t at) {
  uint32_t v = 0;
  for (int i = 0; i < 4; i++) v |= static_cast<uint32_t>(static_cast<unsigned char>(s[at + i])) << (8 * i);
  return v;
}
// Fixed DOS timestamp (1980-01-01) so identical inputs produce identical bytes.
constexpr uint16_t kTime = 0;
constexpr uint16_t kDate = (1 << 5) | 1;
}  // namespace

std::string WriteStored(std::vector<Entry> const& entries) {
  std::string out, central;
  for (auto const& e : entries) {
    uint32_t crc = hash::Crc32(e.data);
    uint32_t offset = static_cast<uint32_t>(out.size());
    U32(out, 0x04034b50);
    U16(out, 20);
    U16(out, 0x0800);  // UTF-8 names
    U16(out, 0);       // stored
    U16(out, kTime);
    U16(out, kDate);
    U32(out, crc);
    U32(out, static_cast<uint32_t>(e.data.size()));
    U32(out, static_cast<uint32_t>(e.data.size()));
    U16(out, static_cast<uint16_t>(e.name.size()));
    U16(out, 0);
    out += e.name;
    out += e.data;

    U32(central, 0x02014b50);
    U16(central, 20);
    U16(central, 20);
    U16(central, 0x0800);
    U16(central, 0);
    U16(central, kTime);
    U16(central, kDate);
    U32(central, crc);
    U32(central, static_cast<uint32_t>(e.data.size()));
    U32(central, static_cast<uint32_t>(e.data.size()));
    U16(central, static_cast<uint16_t>(e.name.size()));
    U16(central, 0);
    U16(central, 0);
    U16(central, 0);
    U16(central, 0);
    U32(central, 0);
    U32(central, offset);
    central += e.name;
  }
  uint32_t centralAt = static_cast<uint32_t>(out.size());
  out += central;
  U32(out, 0x06054b50);
  U16(out, 0);
  U16(out, 0);
  U16(out, static_cast<uint16_t>(entries.size()));
  U16(out, static_cast<uint16_t>(entries.size()));
  U32(out, static_cast<uint32_t>(central.size()));
  U32(out, centralAt);
  U16(out, 0);
  return out;
}

namespace {
bool Inflate(std::string const& in, size_t expected, std::string& out) {
  out.assign(expected, '\0');
  z_stream zs{};
  if (inflateInit2(&zs, -MAX_WBITS) != Z_OK) return false;
  zs.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(in.data()));
  zs.avail_in = static_cast<uInt>(in.size());
  zs.next_out = reinterpret_cast<Bytef*>(out.data());
  zs.avail_out = static_cast<uInt>(out.size());
  int rc = inflate(&zs, Z_FINISH);
  bool ok = rc == Z_STREAM_END && zs.total_out == expected;
  inflateEnd(&zs);
  return ok;
}

std::optional<std::map<std::string, std::string>> Read(std::string const& bytes, std::string& error,
                                                       ReadLimits const& limits, bool allowDeflate);
}  // namespace

std::optional<std::map<std::string, std::string>> ReadStored(std::string const& bytes, std::string& error,
                                                             ReadLimits const& limits) {
  return Read(bytes, error, limits, false);
}

std::optional<std::map<std::string, std::string>> ReadAny(std::string const& bytes, std::string& error,
                                                          ReadLimits const& limits) {
  return Read(bytes, error, limits, true);
}

namespace {
std::optional<std::map<std::string, std::string>> Read(std::string const& bytes, std::string& error,
                                                       ReadLimits const& limits, bool allowDeflate) {
  if (bytes.size() < 22) {
    error = "archive too small";
    return std::nullopt;
  }
  size_t eocd = std::string::npos;
  for (size_t i = bytes.size() - 22 + 1; i-- > 0 && bytes.size() - i <= 22 + 65535;) {
    if (R32(bytes, i) == 0x06054b50) {
      eocd = i;
      break;
    }
  }
  if (eocd == std::string::npos) {
    error = "no end-of-central-directory record";
    return std::nullopt;
  }
  uint16_t count = R16(bytes, eocd + 10);
  uint32_t cdSize = R32(bytes, eocd + 12), cdAt = R32(bytes, eocd + 16);
  if (count > limits.maxEntries) {
    error = "archive has too many entries";
    return std::nullopt;
  }
  if (static_cast<uint64_t>(cdAt) + cdSize > eocd) {
    error = "central directory out of bounds";
    return std::nullopt;
  }
  std::map<std::string, std::string> files;
  uint64_t total = 0;
  size_t p = cdAt;
  for (uint16_t i = 0; i < count; i++) {
    if (p + 46 > eocd || R32(bytes, p) != 0x02014b50) {
      error = "bad central directory entry";
      return std::nullopt;
    }
    uint16_t method = R16(bytes, p + 10);
    uint32_t crc = R32(bytes, p + 16), csize = R32(bytes, p + 20), usize = R32(bytes, p + 24);
    uint16_t nlen = R16(bytes, p + 28), xlen = R16(bytes, p + 30), clen = R16(bytes, p + 32);
    uint32_t local = R32(bytes, p + 42);
    if (p + 46 + nlen > eocd) {
      error = "bad entry name";
      return std::nullopt;
    }
    std::string name = bytes.substr(p + 46, nlen);
    p += 46 + nlen + xlen + clen;
    bool const deflated = method == 8 && allowDeflate;
    if ((method != 0 || csize != usize) && !deflated) {
      error = "entry '" + name + "' is compressed (only stored entries are accepted)";
      return std::nullopt;
    }
    auto norm = paths::NormalizeRelative(name);
    if (!norm || *norm != name) {
      error = "unsafe entry name '" + name + "'";
      return std::nullopt;
    }
    total += usize;
    if (total > limits.maxTotalBytes) {
      error = "archive exceeds size limit";
      return std::nullopt;
    }
    if (static_cast<uint64_t>(local) + 30 > bytes.size() || R32(bytes, local) != 0x04034b50) {
      error = "bad local header for '" + name + "'";
      return std::nullopt;
    }
    size_t dataAt = local + 30 + R16(bytes, local + 26) + R16(bytes, local + 28);
    if (static_cast<uint64_t>(dataAt) + csize > cdAt) {
      error = "entry '" + name + "' out of bounds";
      return std::nullopt;
    }
    std::string data = bytes.substr(dataAt, csize);
    if (deflated) {
      std::string inflated;
      if (!Inflate(data, usize, inflated)) {
        error = "entry '" + name + "' could not be decompressed";
        return std::nullopt;
      }
      data = std::move(inflated);
    }
    if (hash::Crc32(data) != crc) {
      error = "CRC mismatch in '" + name + "'";
      return std::nullopt;
    }
    if (!files.emplace(name, std::move(data)).second) {
      error = "duplicate entry '" + name + "'";
      return std::nullopt;
    }
  }
  return files;
}

}  // namespace

}  // namespace vtr::zip
