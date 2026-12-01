#include "vtr/Diagnostics.hpp"

namespace vtr {

char const* ToString(Severity s) {
  switch (s) {
    case Severity::Info: return "info";
    case Severity::Warning: return "warning";
    case Severity::Error: return "error";
  }
  return "?";
}

char const* ToString(PropertyStatus s) {
  switch (s) {
    case PropertyStatus::Converted: return "converted";
    case PropertyStatus::Approximated: return "approximated";
    case PropertyStatus::Skipped: return "skipped";
    case PropertyStatus::Unsupported: return "unsupported";
  }
  return "?";
}

void Report::Add(Severity s, std::string code, std::string subject, std::string message) {
  diagnostics.push_back({s, std::move(code), std::move(subject), std::move(message)});
}

void Report::Property(std::string feature, std::string property, PropertyStatus status, std::string detail) {
  properties.push_back({std::move(feature), std::move(property), status, std::move(detail)});
}

bool Report::HasErrors() const { return Count(Severity::Error) > 0; }

size_t Report::Count(Severity s) const {
  size_t n = 0;
  for (auto const& d : diagnostics) n += d.severity == s;
  return n;
}

size_t Report::Count(PropertyStatus s) const {
  size_t n = 0;
  for (auto const& p : properties) n += p.status == s;
  return n;
}

void Report::Append(Report const& other) {
  diagnostics.insert(diagnostics.end(), other.diagnostics.begin(), other.diagnostics.end());
  properties.insert(properties.end(), other.properties.begin(), other.properties.end());
}

json::Value Report::ToJson() const {
  json::Value out = json::Value::MakeObject();
  json::Value diags = json::Value::MakeArray();
  for (auto const& d : diagnostics) {
    json::Value o = json::Value::MakeObject();
    o.Set("severity", ToString(d.severity));
    o.Set("code", d.code);
    o.Set("subject", d.subject);
    o.Set("message", d.message);
    diags.Push(std::move(o));
  }
  json::Value props = json::Value::MakeArray();
  for (auto const& p : properties) {
    json::Value o = json::Value::MakeObject();
    o.Set("feature", p.feature);
    o.Set("property", p.property);
    o.Set("status", ToString(p.status));
    o.Set("detail", p.detail);
    props.Push(std::move(o));
  }
  out.Set("diagnostics", std::move(diags));
  out.Set("properties", std::move(props));
  return out;
}

}  // namespace vtr
