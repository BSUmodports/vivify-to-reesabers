#pragma once
// Dev builds: automatic debug log of everything VTR does and converts, in the
// spirit of Vivify-Quest's global log. Off (and invisible) in standard builds.
//
//   Mods/VTR/logs/vtr-debug.txt (+ -p2, -p3 ... parts, capped in size)
//   Mods/VTR/logs/conversions/<time>-<map>/  one folder per conversion:
//     summary.txt (everything read from the bundle and every report line),
//     saber_source.json, quest.json and the .reesaber presets produced.

#include <string>
#include <string_view>

#include "vtr/Converter.hpp"
#include "vtr/MapIndex.hpp"
#include "vtr/SaberSource.hpp"

namespace VTR::DebugLog {

bool IsDevBuild();
bool Enabled();
std::string Directory();

// One timestamped line; thread-safe; no-op when disabled.
void Line(std::string_view category, std::string const& text);

// Writes the conversion folder described above (when enabled).
void Conversion(vtr::index::MapEntry const& map, vtr::SaberSource const& source, vtr::ConversionResult const& result);
// The same for a note conversion (0.2.0).
void Notes(vtr::index::MapEntry const& map, vtr::NotesSource const& source, vtr::ConversionResult const& result);

}  // namespace VTR::DebugLog
