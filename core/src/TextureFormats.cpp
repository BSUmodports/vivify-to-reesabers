#include <cmath>
#include <cstring>

#include "vtr/TextureDecode.hpp"

// MIT: texture2ddecoder by K0lb3 (AssetStudio's Texture2DDecoder);
// crn_decomp.h is zlib-licensed. See core/third_party/texture2ddecoder.
#include "../third_party/texture2ddecoder/astc.h"
#include "../third_party/texture2ddecoder/etc.h"
#include "../third_party/texture2ddecoder/unitycrunch.h"

namespace vtr::texdecode {

namespace {

float Half(uint16_t h) {
  int s = (h >> 15) & 1, e = (h >> 10) & 31, m = h & 1023;
  float v = e == 0 ? std::ldexp(static_cast<float>(m), -24)
                   : e == 31 ? 65504.0f : std::ldexp(static_cast<float>(m | 1024), e - 25);
  return s ? -v : v;
}

uint8_t Unit(float f) {
  if (!(f > 0)) return 0;
  if (f >= 1) return 255;
  return static_cast<uint8_t>(f * 255.0f + 0.5f);
}

uint16_t U16(uint8_t const* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
float F32(uint8_t const* p) {
  float f;
  std::memcpy(&f, p, 4);
  return f;
}

// texture2ddecoder writes 0xAARRGGBB words (B, G, R, A bytes); VTR wants RGBA.
void BgraToRgba(std::vector<uint32_t> const& in, std::vector<uint8_t>& out) {
  out.resize(in.size() * 4);
  for (size_t i = 0; i < in.size(); i++) {
    uint32_t c = in[i];
    out[i * 4] = static_cast<uint8_t>(c >> 16);
    out[i * 4 + 1] = static_cast<uint8_t>(c >> 8);
    out[i * 4 + 2] = static_cast<uint8_t>(c);
    out[i * 4 + 3] = static_cast<uint8_t>(c >> 24);
  }
}

size_t Blocks(int w, int h, int bw, int bh) {
  return static_cast<size_t>((w + bw - 1) / bw) * static_cast<size_t>((h + bh - 1) / bh);
}

bool Etc(int32_t format, uint8_t const* data, size_t size, int w, int h, std::vector<uint8_t>& rgba, std::string& error) {
  size_t blockBytes = (format == 47 || format == 43 || format == 44) ? 16 : 8;
  if (size < Blocks(w, h, 4, 4) * blockBytes) {
    error = "texture data is shorter than its size needs";
    return false;
  }
  std::vector<uint32_t> img(static_cast<size_t>(w) * h);
  int ok = 0;
  switch (format) {
    case 34: ok = decode_etc1(data, w, h, img.data()); break;
    case 45: ok = decode_etc2(data, w, h, img.data()); break;
    case 46: ok = decode_etc2a1(data, w, h, img.data()); break;
    case 47: ok = decode_etc2a8(data, w, h, img.data()); break;
    case 41: ok = decode_eacr(data, w, h, img.data()); break;
    case 42: ok = decode_eacr_signed(data, w, h, img.data()); break;
    case 43: ok = decode_eacrg(data, w, h, img.data()); break;
    case 44: ok = decode_eacrg_signed(data, w, h, img.data()); break;
    default: break;
  }
  if (!ok) {
    error = "ETC data could not be decoded";
    return false;
  }
  BgraToRgba(img, rgba);
  return true;
}

int AstcBlock(int32_t format) {
  static constexpr int kSizes[] = {4, 5, 6, 8, 10, 12};
  if (format >= 48 && format <= 53) return kSizes[format - 48];
  if (format >= 54 && format <= 59) return kSizes[format - 54];
  if (format >= 66 && format <= 71) return kSizes[format - 66];
  return 0;
}

bool Uncompressed(int32_t format, uint8_t const* d, size_t size, int w, int h, std::vector<uint8_t>& rgba,
                  std::string& error) {
  int bpp = 0;
  switch (format) {
    case 1: case 63: bpp = 1; break;                     // Alpha8, R8
    case 2: case 7: case 9: case 13: case 15: case 62: bpp = 2; break;
    case 3: bpp = 3; break;                              // RGB24
    case 4: case 5: case 14: case 16: case 18: case 72: bpp = 4; break;
    case 73: bpp = 6; break;                             // RGB48
    case 17: case 19: case 74: bpp = 8; break;           // RGBAHalf, RGFloat, RGBA64
    case 20: bpp = 16; break;                            // RGBAFloat
    default: return false;
  }
  size_t n = static_cast<size_t>(w) * h;
  if (size < n * bpp) {
    error = "texture data is shorter than its size needs";
    return false;
  }
  rgba.assign(n * 4, 255);
  for (size_t i = 0; i < n; i++) {
    uint8_t const* p = d + i * bpp;
    uint8_t* o = rgba.data() + i * 4;
    switch (format) {
      case 1: o[0] = o[1] = o[2] = 255; o[3] = p[0]; break;
      case 63: o[0] = p[0]; o[1] = o[2] = 0; break;
      case 2: {  // ARGB4444
        uint16_t v = U16(p);
        o[3] = static_cast<uint8_t>(((v >> 12) & 15) * 17);
        o[0] = static_cast<uint8_t>(((v >> 8) & 15) * 17);
        o[1] = static_cast<uint8_t>(((v >> 4) & 15) * 17);
        o[2] = static_cast<uint8_t>((v & 15) * 17);
        break;
      }
      case 13: {  // RGBA4444
        uint16_t v = U16(p);
        o[0] = static_cast<uint8_t>(((v >> 12) & 15) * 17);
        o[1] = static_cast<uint8_t>(((v >> 8) & 15) * 17);
        o[2] = static_cast<uint8_t>(((v >> 4) & 15) * 17);
        o[3] = static_cast<uint8_t>((v & 15) * 17);
        break;
      }
      case 7: {  // RGB565
        uint16_t v = U16(p);
        o[0] = static_cast<uint8_t>(((v >> 11) & 31) * 255 / 31);
        o[1] = static_cast<uint8_t>(((v >> 5) & 63) * 255 / 63);
        o[2] = static_cast<uint8_t>((v & 31) * 255 / 31);
        break;
      }
      case 9: o[0] = o[1] = o[2] = static_cast<uint8_t>(U16(p) >> 8); break;  // R16 as grey
      case 15: o[0] = Unit(Half(U16(p))); o[1] = o[2] = 0; break;
      case 62: o[0] = p[0]; o[1] = p[1]; o[2] = 0; break;
      case 3: o[0] = p[0]; o[1] = p[1]; o[2] = p[2]; break;
      case 4: std::memcpy(o, p, 4); break;
      case 5: o[0] = p[1]; o[1] = p[2]; o[2] = p[3]; o[3] = p[0]; break;  // ARGB32
      case 14: o[0] = p[2]; o[1] = p[1]; o[2] = p[0]; o[3] = p[3]; break;  // BGRA32
      case 16: o[0] = Unit(Half(U16(p))); o[1] = Unit(Half(U16(p + 2))); o[2] = 0; break;
      case 18: o[0] = Unit(F32(p)); o[1] = o[2] = 0; break;
      case 72: o[0] = p[1]; o[1] = p[3]; o[2] = 0; break;  // RG32: high bytes
      case 73: o[0] = p[1]; o[1] = p[3]; o[2] = p[5]; break;
      case 17:
        for (int c = 0; c < 4; c++) o[c] = Unit(Half(U16(p + 2 * c)));
        break;
      case 19: o[0] = Unit(F32(p)); o[1] = Unit(F32(p + 4)); o[2] = 0; break;
      case 74: o[0] = p[1]; o[1] = p[3]; o[2] = p[5]; o[3] = p[7]; break;
      case 20:
        for (int c = 0; c < 4; c++) o[c] = Unit(F32(p + 4 * c));
        break;
      default: break;
    }
  }
  return true;
}

}  // namespace

std::string UnityTextureFormatName(int32_t f) {
  switch (f) {
    case 1: return "Alpha8";
    case 3: return "RGB24";
    case 4: return "RGBA32";
    case 5: return "ARGB32";
    case 10: return "DXT1";
    case 12: return "DXT5";
    case 25: return "BC7";
    case 28: return "DXT1 crunched";
    case 29: return "DXT5 crunched";
    case 34: return "ETC1";
    case 45: return "ETC2 RGB";
    case 47: return "ETC2 RGBA";
    case 64: return "ETC1 crunched";
    case 65: return "ETC2 RGBA crunched";
    default:
      if (AstcBlock(f)) return "ASTC " + std::to_string(AstcBlock(f)) + "x" + std::to_string(AstcBlock(f));
      return "texture format " + std::to_string(f);
  }
}

bool DecodeUnityTexture(int32_t format, uint8_t const* data, size_t size, int w, int h, std::vector<uint8_t>& rgba,
                        std::string& error) {
  if (w <= 0 || h <= 0 || w > 16384 || h > 16384 || data == nullptr) {
    error = "texture size is out of range";
    return false;
  }
  if (Uncompressed(format, data, size, w, h, rgba, error)) return true;
  if (!error.empty()) return false;
  if (Format bc = FromUnityTextureFormat(format); bc != Format::Unsupported) {
    if (size < CompressedSize(bc, w, h)) {
      error = "texture data is shorter than its size needs";
      return false;
    }
    if (!DecodeToRgba32(bc, data, size, w, h, 1, rgba)) {
      error = std::string(FormatName(bc)) + " data could not be decoded";
      return false;
    }
    return true;
  }
  if (format == 34 || (format >= 41 && format <= 47)) return Etc(format, data, size, w, h, rgba, error);
  if (int b = AstcBlock(format)) {
    if (size < Blocks(w, h, b, b) * 16) {
      error = "texture data is shorter than its size needs";
      return false;
    }
    std::vector<uint32_t> img(static_cast<size_t>(w) * h);
    if (!decode_astc(data, w, h, b, b, img.data())) {
      error = "ASTC data could not be decoded";
      return false;
    }
    BgraToRgba(img, rgba);
    return true;
  }
  if (format == 28 || format == 29 || format == 64 || format == 65) {
    void* out = nullptr;
    uint32_t outSize = 0;
    if (size > 0xFFFFFFFFu || !unity_crunch_unpack_level(data, static_cast<uint32_t>(size), 0, &out, &outSize)) {
      if (out) delete[] static_cast<uint8_t*>(out);
      error = "crunched texture data could not be unpacked";
      return false;
    }
    std::vector<uint8_t> blocks(static_cast<uint8_t*>(out), static_cast<uint8_t*>(out) + outSize);
    delete[] static_cast<uint8_t*>(out);
    int32_t inner = format == 28 ? 10 : format == 29 ? 12 : format == 64 ? 34 : 47;
    return DecodeUnityTexture(inner, blocks.data(), blocks.size(), w, h, rgba, error);
  }
  error = UnityTextureFormatName(format) + " is not supported";
  return false;
}

}  // namespace vtr::texdecode
