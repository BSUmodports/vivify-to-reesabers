#include "VTR/Trace.hpp"

#include <fcntl.h>
#include <unistd.h>

#include <filesystem>
#include <mutex>

#include "VTR/Common.hpp"
#include "VTR/DebugLog.hpp"
#include "vtr/Paths.hpp"

namespace VTR::Trace {

namespace {
std::mutex gMutex;
std::filesystem::path File() { return std::filesystem::path(kDataDir) / "convert-trace.txt"; }

void Write(std::string const& line, bool truncate) {
  std::lock_guard lock(gMutex);
  std::error_code ec;
  std::filesystem::create_directories(kDataDir, ec);
  int fd = ::open(File().c_str(), O_WRONLY | O_CREAT | O_CLOEXEC | (truncate ? O_TRUNC : O_APPEND), 0644);
  if (fd < 0) return;
  std::string text = line + "\n";
  ssize_t ignored = ::write(fd, text.data(), text.size());
  (void)ignored;
  ::fsync(fd);
  ::close(fd);
  Log.info("trace: {}", line);
  DebugLog::Line("trace", line);
}
}  // namespace

void Begin(std::string const& job) { Write("begin " + job, true); }
void Step(std::string const& step) { Write(step, false); }
void End() { Write("done", false); }

std::optional<std::string> UnfinishedStep() {
  std::string error;
  auto text = vtr::paths::ReadFileBounded(File(), 256 * 1024, error);
  if (!text || text->empty()) return std::nullopt;
  std::string last;
  size_t start = 0;
  while (start < text->size()) {
    size_t end = text->find('\n', start);
    if (end == std::string::npos) end = text->size();
    if (end > start) last = text->substr(start, end - start);
    start = end + 1;
  }
  if (last == "done" || last == "acknowledged") return std::nullopt;
  return last;
}

void Acknowledge() { Write("acknowledged", false); }

}  // namespace VTR::Trace
