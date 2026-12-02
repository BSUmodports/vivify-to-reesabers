#pragma once
// Crash trail for conversions. Each risky step is written to disk (fsync)
// before it runs, so after a native crash the next launch can tell which step
// died, report it, and switch that step off.

#include <optional>
#include <string>

namespace VTR::Trace {

void Begin(std::string const& job);
void Step(std::string const& step);
void End();

// The last step of a trail that never reached End(), i.e. a crash.
std::optional<std::string> UnfinishedStep();
// Marks a reported crash as handled so it is not reported again.
void Acknowledge();

}  // namespace VTR::Trace
