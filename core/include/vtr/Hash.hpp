#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace vtr::hash {

class Sha256 {
 public:
  Sha256();
  void Update(std::string_view data);
  std::string FinalHex();  // call once

 private:
  std::array<uint32_t, 8> h_;
  unsigned char buf_[64];
  size_t bufLen_ = 0;
  uint64_t total_ = 0;
};

std::string Sha256Hex(std::string_view data);
// Streams a regular file (not a symlink) of at most maxBytes.
std::optional<std::string> Sha256File(std::filesystem::path const& file, uint64_t maxBytes, std::string& error);
uint32_t Crc32(std::string_view data, uint32_t seed = 0);

std::string Base64Encode(std::string_view data);
std::optional<std::string> Base64Decode(std::string_view text);

}  // namespace vtr::hash
