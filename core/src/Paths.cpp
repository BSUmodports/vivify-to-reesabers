#include "vtr/Paths.hpp"

#include <fstream>
#include <random>
#include <system_error>

namespace fs = std::filesystem;

namespace vtr::paths {

std::optional<std::string> NormalizeRelative(std::string_view path, size_t maxLength) {
  if (path.empty() || path.size() > maxLength) return std::nullopt;
  std::string p(path);
  for (char& c : p) {
    if (c == '\\') c = '/';
    if (static_cast<unsigned char>(c) < 0x20) return std::nullopt;
  }
  if (p.front() == '/') return std::nullopt;
  if (p.size() >= 2 && p[1] == ':') return std::nullopt;  // drive letter
  std::string out;
  size_t start = 0;
  while (start <= p.size()) {
    size_t end = p.find('/', start);
    if (end == std::string::npos) end = p.size();
    std::string_view seg(p.data() + start, end - start);
    if (seg.empty() || seg == "." || seg == "..") return std::nullopt;
    if (!out.empty()) out.push_back('/');
    out.append(seg);
    start = end + 1;
  }
  return out;
}

bool IsWithin(fs::path const& root, fs::path const& candidate) {
  std::error_code ec;
  fs::path r = fs::weakly_canonical(root, ec);
  if (ec) return false;
  fs::path c = fs::weakly_canonical(candidate, ec);
  if (ec) return false;
  auto ri = r.begin(), ci = c.begin();
  for (; ri != r.end(); ++ri, ++ci) {
    if (ri->empty()) continue;  // trailing separator
    if (ci == c.end() || *ri != *ci) return false;
  }
  return true;
}

std::optional<fs::path> SafeJoin(fs::path const& root, std::string_view relative) {
  auto norm = NormalizeRelative(relative);
  if (!norm) return std::nullopt;
  fs::path joined = root / fs::path(*norm);
  if (!IsWithin(root, joined)) return std::nullopt;
  return joined;
}

std::string Slug(std::string_view text, size_t maxLength, std::string_view fallback) {
  std::string out;
  bool lastUnderscore = false;
  for (unsigned char c : text) {
    bool ok = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '-';
    if (ok) {
      out.push_back(static_cast<char>(c));
      lastUnderscore = false;
    } else if (!lastUnderscore && !out.empty()) {
      out.push_back('_');
      lastUnderscore = true;
    }
    if (out.size() >= maxLength) break;
  }
  while (!out.empty() && (out.back() == '_' || out.back() == '-')) out.pop_back();
  if (out.empty()) out = fallback;
  return out;
}

std::optional<std::string> ReadFileBounded(fs::path const& file, uint64_t maxBytes, std::string& error) {
  std::error_code ec;
  auto status = fs::symlink_status(file, ec);
  if (ec || !fs::is_regular_file(status)) {
    error = "not a regular file: " + file.filename().string();
    return std::nullopt;
  }
  auto size = fs::file_size(file, ec);
  if (ec) {
    error = "cannot stat " + file.filename().string();
    return std::nullopt;
  }
  if (size > maxBytes) {
    error = file.filename().string() + " is larger than the " + std::to_string(maxBytes / (1024 * 1024)) + " MB limit";
    return std::nullopt;
  }
  std::ifstream in(file, std::ios::binary);
  if (!in) {
    error = "cannot open " + file.filename().string();
    return std::nullopt;
  }
  std::string data(static_cast<size_t>(size), '\0');
  in.read(data.data(), static_cast<std::streamsize>(size));
  if (static_cast<uint64_t>(in.gcount()) != size) {
    error = "short read on " + file.filename().string();
    return std::nullopt;
  }
  return data;
}

bool WriteFileAtomic(fs::path const& file, std::string_view bytes, std::string& error) {
  std::error_code ec;
  fs::create_directories(file.parent_path(), ec);
  if (ec) {
    error = "cannot create " + file.parent_path().string() + ": " + ec.message();
    return false;
  }
  std::random_device rd;
  fs::path tmp = file;
  tmp += ".vtrtmp" + std::to_string(rd() & 0xFFFFFF);
  {
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    if (!out) {
      error = "cannot write " + tmp.string();
      return false;
    }
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    out.flush();
    if (!out) {
      error = "write failed for " + tmp.string();
      out.close();
      fs::remove(tmp, ec);
      return false;
    }
  }
  fs::rename(tmp, file, ec);
  if (ec) {
    error = "cannot move into place " + file.string() + ": " + ec.message();
    fs::remove(tmp, ec);
    return false;
  }
  return true;
}

}  // namespace vtr::paths
