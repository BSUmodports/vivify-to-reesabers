#include "vtr/Json.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace vtr::json {

namespace {
std::string const kEmptyString;
Array const kEmptyArray;
Object const kEmptyObject;
}  // namespace

std::string const& Value::AsString() const { return IsString() ? *str_ : kEmptyString; }
Array const& Value::AsArray() const { return IsArray() ? *arr_ : kEmptyArray; }
Object const& Value::AsObject() const { return IsObject() ? *obj_ : kEmptyObject; }

void Value::Detach() {
  if (str_ && str_.use_count() > 1) str_ = std::make_shared<std::string>(*str_);
  if (arr_ && arr_.use_count() > 1) arr_ = std::make_shared<Array>(*arr_);
  if (obj_ && obj_.use_count() > 1) obj_ = std::make_shared<Object>(*obj_);
}

Array& Value::MutArray() {
  if (!IsArray()) *this = Value(Array{});
  Detach();
  return *arr_;
}

Object& Value::MutObject() {
  if (!IsObject()) *this = Value(Object{});
  Detach();
  return *obj_;
}

Value const* Value::Find(std::string_view key) const {
  if (!IsObject()) return nullptr;
  for (auto const& [k, v] : *obj_)
    if (k == key) return &v;
  return nullptr;
}

Value* Value::FindMut(std::string_view key) {
  if (!IsObject()) return nullptr;
  for (auto& [k, v] : MutObject())
    if (k == key) return &v;
  return nullptr;
}

Value& Value::Set(std::string_view key, Value v) {
  auto& obj = MutObject();
  for (auto& [k, existing] : obj) {
    if (k == key) {
      existing = std::move(v);
      return existing;
    }
  }
  obj.emplace_back(std::string(key), std::move(v));
  return obj.back().second;
}

Value& Value::Push(Value v) {
  auto& arr = MutArray();
  arr.push_back(std::move(v));
  return arr.back();
}

std::optional<std::string> Value::GetString(std::string_view key) const {
  auto const* v = Find(key);
  if (v == nullptr || !v->IsString()) return std::nullopt;
  return v->AsString();
}

std::optional<double> Value::GetNumber(std::string_view key) const {
  auto const* v = Find(key);
  if (v == nullptr || !v->IsNumber()) return std::nullopt;
  return v->AsNumber();
}

Value Value::Clone() const {
  switch (type_) {
    case Type::Array: {
      Array out;
      out.reserve(arr_->size());
      for (auto const& v : *arr_) out.push_back(v.Clone());
      return Value(std::move(out));
    }
    case Type::Object: {
      Object out;
      out.reserve(obj_->size());
      for (auto const& [k, v] : *obj_) out.emplace_back(k, v.Clone());
      return Value(std::move(out));
    }
    case Type::String:
      return Value(*str_);
    default:
      return *this;
  }
}

bool Value::operator==(Value const& other) const {
  if (type_ != other.type_) return false;
  switch (type_) {
    case Type::Null: return true;
    case Type::Bool: return bool_ == other.bool_;
    case Type::Number: return num_ == other.num_;
    case Type::String: return *str_ == *other.str_;
    case Type::Array: return *arr_ == *other.arr_;
    case Type::Object: {
      if (obj_->size() != other.obj_->size()) return false;
      for (auto const& [k, v] : *obj_) {
        auto const* o = other.Find(k);
        if (o == nullptr || *o != v) return false;
      }
      return true;
    }
  }
  return false;
}

// ---------------------------------------------------------------------------
// Parser
// ---------------------------------------------------------------------------
namespace {

class Parser {
 public:
  Parser(std::string_view s, ParseLimits const& l) : s_(s), limits_(l) {}

  ParseResult Run() {
    ParseResult r;
    if (s_.size() > limits_.maxBytes) {
      r.error = "JSON exceeds size limit";
      return r;
    }
    // Skip UTF-8 BOM, which some map editors write.
    if (s_.size() >= 3 && static_cast<unsigned char>(s_[0]) == 0xEF && static_cast<unsigned char>(s_[1]) == 0xBB &&
        static_cast<unsigned char>(s_[2]) == 0xBF)
      pos_ = 3;
    Value v;
    if (!ParseValue(v, 0)) {
      r.error = error_ + " at offset " + std::to_string(pos_);
      return r;
    }
    SkipWs();
    if (pos_ != s_.size()) {
      r.error = "trailing characters at offset " + std::to_string(pos_);
      return r;
    }
    r.value = std::move(v);
    return r;
  }

 private:
  bool Fail(char const* msg) {
    if (error_.empty()) error_ = msg;
    return false;
  }

  void SkipWs() {
    while (pos_ < s_.size()) {
      char c = s_[pos_];
      if (c == ' ' || c == '\t' || c == '\n' || c == '\r') pos_++;
      else break;
    }
  }

  bool ParseValue(Value& out, int depth) {
    if (depth > limits_.maxDepth) return Fail("nesting too deep");
    SkipWs();
    if (pos_ >= s_.size()) return Fail("unexpected end");
    char c = s_[pos_];
    if (c == '{') return ParseObject(out, depth);
    if (c == '[') return ParseArray(out, depth);
    if (c == '"') {
      std::string str;
      if (!ParseString(str)) return false;
      out = Value(std::move(str));
      return true;
    }
    if (c == 't') return Literal("true", Value(true), out);
    if (c == 'f') return Literal("false", Value(false), out);
    if (c == 'n') return Literal("null", Value(), out);
    return ParseNumber(out);
  }

  bool Literal(char const* lit, Value v, Value& out) {
    size_t n = std::strlen(lit);
    if (s_.substr(pos_, n) != lit) return Fail("invalid literal");
    pos_ += n;
    out = std::move(v);
    return true;
  }

  bool ParseNumber(Value& out) {
    size_t start = pos_;
    if (pos_ < s_.size() && (s_[pos_] == '-' || s_[pos_] == '+')) pos_++;
    bool digits = false;
    while (pos_ < s_.size()) {
      char c = s_[pos_];
      if ((c >= '0' && c <= '9')) {
        digits = true;
        pos_++;
      } else if (c == '.' || c == 'e' || c == 'E' || c == '-' || c == '+') {
        pos_++;
      } else {
        break;
      }
    }
    if (!digits) return Fail("invalid number");
    std::string tmp(s_.substr(start, pos_ - start));
    char* end = nullptr;
    double d = std::strtod(tmp.c_str(), &end);
    if (end == nullptr || *end != '\0' || !std::isfinite(d)) return Fail("invalid number");
    out = Value(d);
    return true;
  }

  static void AppendUtf8(std::string& s, uint32_t cp) {
    if (cp < 0x80) {
      s.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
      s.push_back(static_cast<char>(0xC0 | (cp >> 6)));
      s.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
      s.push_back(static_cast<char>(0xE0 | (cp >> 12)));
      s.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
      s.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
      s.push_back(static_cast<char>(0xF0 | (cp >> 18)));
      s.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
      s.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
      s.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
  }

  bool Hex4(uint32_t& out) {
    if (pos_ + 4 > s_.size()) return Fail("bad unicode escape");
    out = 0;
    for (int i = 0; i < 4; i++) {
      char c = s_[pos_++];
      out <<= 4;
      if (c >= '0' && c <= '9') out |= static_cast<uint32_t>(c - '0');
      else if (c >= 'a' && c <= 'f') out |= static_cast<uint32_t>(c - 'a' + 10);
      else if (c >= 'A' && c <= 'F') out |= static_cast<uint32_t>(c - 'A' + 10);
      else return Fail("bad unicode escape");
    }
    return true;
  }

  bool ParseString(std::string& out) {
    pos_++;  // opening quote
    while (pos_ < s_.size()) {
      char c = s_[pos_++];
      if (c == '"') return true;
      if (c == '\\') {
        if (pos_ >= s_.size()) return Fail("bad escape");
        char e = s_[pos_++];
        switch (e) {
          case '"': out.push_back('"'); break;
          case '\\': out.push_back('\\'); break;
          case '/': out.push_back('/'); break;
          case 'b': out.push_back('\b'); break;
          case 'f': out.push_back('\f'); break;
          case 'n': out.push_back('\n'); break;
          case 'r': out.push_back('\r'); break;
          case 't': out.push_back('\t'); break;
          case 'u': {
            uint32_t cp;
            if (!Hex4(cp)) return false;
            if (cp >= 0xD800 && cp <= 0xDBFF && pos_ + 6 <= s_.size() && s_[pos_] == '\\' && s_[pos_ + 1] == 'u') {
              pos_ += 2;
              uint32_t lo;
              if (!Hex4(lo)) return false;
              if (lo >= 0xDC00 && lo <= 0xDFFF) cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
            }
            AppendUtf8(out, cp);
            break;
          }
          default: return Fail("bad escape");
        }
      } else {
        out.push_back(c);
      }
    }
    return Fail("unterminated string");
  }

  bool ParseArray(Value& out, int depth) {
    pos_++;
    Array arr;
    SkipWs();
    if (pos_ < s_.size() && s_[pos_] == ']') {
      pos_++;
      out = Value(std::move(arr));
      return true;
    }
    while (true) {
      Value v;
      if (!ParseValue(v, depth + 1)) return false;
      arr.push_back(std::move(v));
      SkipWs();
      if (pos_ >= s_.size()) return Fail("unterminated array");
      char c = s_[pos_++];
      if (c == ']') break;
      if (c != ',') return Fail("expected , or ]");
    }
    out = Value(std::move(arr));
    return true;
  }

  bool ParseObject(Value& out, int depth) {
    pos_++;
    Object obj;
    SkipWs();
    if (pos_ < s_.size() && s_[pos_] == '}') {
      pos_++;
      out = Value(std::move(obj));
      return true;
    }
    while (true) {
      SkipWs();
      if (pos_ >= s_.size() || s_[pos_] != '"') return Fail("expected key");
      std::string key;
      if (!ParseString(key)) return false;
      SkipWs();
      if (pos_ >= s_.size() || s_[pos_] != ':') return Fail("expected :");
      pos_++;
      Value v;
      if (!ParseValue(v, depth + 1)) return false;
      obj.emplace_back(std::move(key), std::move(v));
      SkipWs();
      if (pos_ >= s_.size()) return Fail("unterminated object");
      char c = s_[pos_++];
      if (c == '}') break;
      if (c != ',') return Fail("expected , or }");
    }
    out = Value(std::move(obj));
    return true;
  }

  std::string_view s_;
  ParseLimits limits_;
  size_t pos_ = 0;
  std::string error_;
};

void WriteString(std::string& out, std::string const& s) {
  out.push_back('"');
  for (unsigned char c : s) {
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      case '\b': out += "\\b"; break;
      case '\f': out += "\\f"; break;
      default:
        if (c < 0x20) {
          char buf[8];
          std::snprintf(buf, sizeof(buf), "\\u%04x", c);
          out += buf;
        } else {
          out.push_back(static_cast<char>(c));
        }
    }
  }
  out.push_back('"');
}

void WriteNumber(std::string& out, double d) {
  if (!std::isfinite(d) || d == 0.0) {  // also folds -0 to 0
    out += "0";
    return;
  }
  if (d == std::floor(d) && std::fabs(d) < 1e15) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.0f", d);
    out += buf;
    return;
  }
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%.9g", d);
  out += buf;
}

void WriteValue(std::string& out, Value const& v, bool pretty, int indent) {
  auto newline = [&](int level) {
    if (!pretty) return;
    out.push_back('\n');
    out.append(static_cast<size_t>(level) * 2, ' ');
  };
  switch (v.type()) {
    case Type::Null: out += "null"; break;
    case Type::Bool: out += v.AsBool() ? "true" : "false"; break;
    case Type::Number: WriteNumber(out, v.AsNumber()); break;
    case Type::String: WriteString(out, v.AsString()); break;
    case Type::Array: {
      auto const& a = v.AsArray();
      out.push_back('[');
      if (a.empty()) {
        out.push_back(']');
        break;
      }
      for (size_t i = 0; i < a.size(); i++) {
        if (i) out.push_back(',');
        newline(indent + 1);
        WriteValue(out, a[i], pretty, indent + 1);
      }
      newline(indent);
      out.push_back(']');
      break;
    }
    case Type::Object: {
      auto const& o = v.AsObject();
      out.push_back('{');
      if (o.empty()) {
        out.push_back('}');
        break;
      }
      for (size_t i = 0; i < o.size(); i++) {
        if (i) out.push_back(',');
        newline(indent + 1);
        WriteString(out, o[i].first);
        out += pretty ? ": " : ":";
        WriteValue(out, o[i].second, pretty, indent + 1);
      }
      newline(indent);
      out.push_back('}');
      break;
    }
  }
}

}  // namespace

ParseResult Parse(std::string_view text, ParseLimits const& limits) { return Parser(text, limits).Run(); }

std::string Write(Value const& v, bool pretty) {
  std::string out;
  WriteValue(out, v, pretty, 0);
  if (pretty) out.push_back('\n');
  return out;
}

}  // namespace vtr::json
