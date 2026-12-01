#pragma once
// Structured, honest reporting: every property VTR touches is recorded as
// converted, approximated, skipped or unsupported, and every problem as a
// blocking error or a non-blocking warning.

#include <string>
#include <vector>

#include "vtr/Json.hpp"

namespace vtr {

enum class Severity { Info, Warning, Error };
enum class PropertyStatus { Converted, Approximated, Skipped, Unsupported };

char const* ToString(Severity s);
char const* ToString(PropertyStatus s);

struct Diagnostic {
  Severity severity = Severity::Info;
  std::string code;     // stable machine id, e.g. "mesh.unreadable"
  std::string subject;  // map / asset / operation the message is about
  std::string message;  // actionable text for the menu
};

struct PropertyRecord {
  std::string feature;   // "model", "trail"
  std::string property;  // "trailDuration"
  PropertyStatus status = PropertyStatus::Converted;
  std::string detail;
};

struct Report {
  std::vector<Diagnostic> diagnostics;
  std::vector<PropertyRecord> properties;

  void Add(Severity s, std::string code, std::string subject, std::string message);
  void Info(std::string code, std::string subject, std::string message) {
    Add(Severity::Info, std::move(code), std::move(subject), std::move(message));
  }
  void Warn(std::string code, std::string subject, std::string message) {
    Add(Severity::Warning, std::move(code), std::move(subject), std::move(message));
  }
  void Error(std::string code, std::string subject, std::string message) {
    Add(Severity::Error, std::move(code), std::move(subject), std::move(message));
  }
  void Property(std::string feature, std::string property, PropertyStatus status, std::string detail);

  bool HasErrors() const;
  size_t Count(Severity s) const;
  size_t Count(PropertyStatus s) const;
  void Append(Report const& other);
  json::Value ToJson() const;
};

}  // namespace vtr
