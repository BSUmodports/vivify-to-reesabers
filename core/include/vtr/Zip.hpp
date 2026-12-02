#pragma once
// Stored (uncompressed) ZIP writer and a bounded reader for validating what
// VTR itself wrote. The `.reesaber` package layout (preset.json + geometry/ +
// textures/) is the one ReeSaber Studio exports for ReeSabers 0.4 presets.

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace vtr::zip {

struct Entry {
  std::string name;  // '/'-separated, validated relative path
  std::string data;
};

// Returns the archive bytes. Entry names must already be validated.
std::string WriteStored(std::vector<Entry> const& entries);

struct ReadLimits {
  size_t maxEntries = 256;
  uint64_t maxTotalBytes = 256ull * 1024 * 1024;
};

// Reads a stored-only archive (as written above), checking every name with
// paths::NormalizeRelative, CRCs, sizes, duplicates and limits.
std::optional<std::map<std::string, std::string>> ReadStored(std::string const& bytes, std::string& error,
                                                             ReadLimits const& limits = {});

// Reads any ordinary zip (stored or deflate entries), e.g. a QMOD built by a
// mod manager or `zip`, with the same name, size and CRC checks.
std::optional<std::map<std::string, std::string>> ReadAny(std::string const& bytes, std::string& error,
                                                           ReadLimits const& limits = {});

}  // namespace vtr::zip
