#pragma once

#include <fstream>  // paper2_scotland2's backtrace.hpp uses std::ifstream without including it
#include <string>

#include "paper2_scotland2/shared/logger.hpp"

namespace VTR {

inline constexpr auto Log = Paper::ConstLoggerContext("VTR");

// VTR-owned storage. Never inside a song folder or another mod's folder,
// except the ReeSabers preset folder, where VTR only writes files it owns.
inline constexpr char const* kDataDir = "/sdcard/ModData/com.beatgames.beatsaber/Mods/VTR";
inline constexpr char const* kVivifyConvertedDir =
    "/sdcard/ModData/com.beatgames.beatsaber/Mods/Vivify/ConvertedBundles";
inline constexpr char const* kRepo = "trail-b1az3r/vivify-to-reesabers";

inline std::string Version() { return VERSION; }

}  // namespace VTR
