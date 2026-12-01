#pragma once
// Minimal JSON value, bounded parser and writer shared by the Quest mod and the
// Unix parity test harness. Object members keep insertion order so generated
// presets and parity reports are deterministic.

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vtr::json {

class Value;
using Array = std::vector<Value>;
using Member = std::pair<std::string, Value>;
using Object = std::vector<Member>;

enum class Type { Null, Bool, Number, String, Array, Object };

class Value {
 public:
  Value() = default;
  Value(std::nullptr_t) {}
  Value(bool b) : type_(Type::Bool), bool_(b) {}
  Value(int v) : type_(Type::Number), num_(v) {}
  Value(int64_t v) : type_(Type::Number), num_(static_cast<double>(v)) {}
  Value(uint32_t v) : type_(Type::Number), num_(v) {}
  Value(uint64_t v) : type_(Type::Number), num_(static_cast<double>(v)) {}
  Value(double v) : type_(Type::Number), num_(v) {}
  Value(float v) : type_(Type::Number), num_(v) {}
  Value(char const* s) : type_(Type::String), str_(std::make_shared<std::string>(s)) {}
  Value(std::string s) : type_(Type::String), str_(std::make_shared<std::string>(std::move(s))) {}
  Value(std::string_view s) : type_(Type::String), str_(std::make_shared<std::string>(s)) {}
  Value(Array a) : type_(Type::Array), arr_(std::make_shared<Array>(std::move(a))) {}
  Value(Object o) : type_(Type::Object), obj_(std::make_shared<Object>(std::move(o))) {}

  static Value MakeArray() { return Value(Array{}); }
  static Value MakeObject() { return Value(Object{}); }

  Type type() const { return type_; }
  bool IsNull() const { return type_ == Type::Null; }
  bool IsBool() const { return type_ == Type::Bool; }
  bool IsNumber() const { return type_ == Type::Number; }
  bool IsString() const { return type_ == Type::String; }
  bool IsArray() const { return type_ == Type::Array; }
  bool IsObject() const { return type_ == Type::Object; }

  bool AsBool(bool fallback = false) const { return IsBool() ? bool_ : fallback; }
  double AsNumber(double fallback = 0.0) const { return IsNumber() ? num_ : fallback; }
  std::string const& AsString() const;
  Array const& AsArray() const;
  Object const& AsObject() const;
  Array& MutArray();
  Object& MutObject();

  // Object helpers. Find returns nullptr when absent or when this is not an object.
  Value const* Find(std::string_view key) const;
  Value* FindMut(std::string_view key);
  // Inserts or replaces a member (keeps original position when replacing).
  Value& Set(std::string_view key, Value v);
  // Array helper.
  Value& Push(Value v);

  std::optional<std::string> GetString(std::string_view key) const;
  std::optional<double> GetNumber(std::string_view key) const;

  // Deep copy (values share storage until mutated through Mut*; Clone detaches).
  Value Clone() const;

  bool operator==(Value const& other) const;
  bool operator!=(Value const& other) const { return !(*this == other); }

 private:
  void Detach();
  Type type_ = Type::Null;
  bool bool_ = false;
  double num_ = 0.0;
  std::shared_ptr<std::string> str_;
  std::shared_ptr<Array> arr_;
  std::shared_ptr<Object> obj_;
};

struct ParseLimits {
  size_t maxBytes = 64u * 1024u * 1024u;
  int maxDepth = 128;
};

struct ParseResult {
  std::optional<Value> value;
  std::string error;  // empty on success
};

ParseResult Parse(std::string_view text, ParseLimits const& limits = {});

// pretty: 2-space indentation. Numbers are written with up to 9 significant
// digits (float precision) unless they are integral.
std::string Write(Value const& v, bool pretty = true);

}  // namespace vtr::json
