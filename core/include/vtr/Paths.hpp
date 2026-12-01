#pragma once
// Path safety helpers. Every path that comes from a map (asset names, bundle
// names, model ids inside generated packages) is untrusted.

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace vtr::paths {

// Normalises a relative, '/'-separated path. Rejects absolute paths, drive
// letters, empty segments, '.', '..', NUL/control characters, and paths longer
// than maxLength. Backslashes are treated as separators.
std::optional<std::string> NormalizeRelative(std::string_view path, size_t maxLength = 240);

// True when `candidate` (after weakly_canonical) is `root` or below it. Both
// must exist or be creatable paths; symlinks are resolved where they exist.
bool IsWithin(std::filesystem::path const& root, std::filesystem::path const& candidate);

// Joins a validated relative path under root; nullopt when it would escape.
std::optional<std::filesystem::path> SafeJoin(std::filesystem::path const& root, std::string_view relative);

// A filename-safe slug: [A-Za-z0-9_-], other characters become '_', collapsed,
// trimmed, and cut to maxLength. Never empty (returns fallback).
std::string Slug(std::string_view text, size_t maxLength = 48, std::string_view fallback = "saber");

// Reads a whole regular file (not a symlink) when it is no larger than
// maxBytes. Returns nullopt and sets error otherwise.
std::optional<std::string> ReadFileBounded(std::filesystem::path const& file, uint64_t maxBytes, std::string& error);

// Writes bytes to `file` via a temporary sibling and rename. Creates parents.
bool WriteFileAtomic(std::filesystem::path const& file, std::string_view bytes, std::string& error);

}  // namespace vtr::paths
