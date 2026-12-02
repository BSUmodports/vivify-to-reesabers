#include "vtr/Animation.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace vtr::animation {

namespace {

using Q = std::array<float, 4>;  // x, y, z, w
constexpr double kRadToDeg = 57.29577951308232;

Q Conj(Q q) { return {-q[0], -q[1], -q[2], q[3]}; }
Q Mul(Q a, Q b) {
  return {a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1], a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
          a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3], a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]};
}

// Axis (unit) and angle in degrees, angle in [0, 180].
void AxisAngle(Q q, double axis[3], double& angle) {
  if (q[3] < 0) q = {-q[0], -q[1], -q[2], -q[3]};
  double s = std::sqrt(double(q[0]) * q[0] + double(q[1]) * q[1] + double(q[2]) * q[2]);
  angle = 2.0 * std::atan2(s, double(q[3])) * kRadToDeg;
  if (s < 1e-9) {
    axis[0] = axis[1] = axis[2] = 0;
    return;
  }
  for (int i = 0; i < 3; i++) axis[i] = q[i] / s;
}

std::string Fmt(double f) {
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%.3g", f);
  return buf;
}

std::string NodeName(HandSource const& h, int node) {
  if (node < 0 || node >= static_cast<int>(h.nodes.size())) return "node " + std::to_string(node);
  return h.nodes[node].path.empty() ? std::string("(root)") : h.nodes[node].path;
}

template <size_t N>
bool Constant(std::vector<std::array<float, N>> const& v, float eps) {
  for (auto const& a : v)
    for (size_t i = 0; i < N; i++)
      if (std::fabs(a[i] - v.front()[i]) > eps) return false;
  return true;
}

// Fits a constant angular velocity to sampled rotations. Returns false when
// the motion is not a steady spin about one axis.
bool FitSpin(std::vector<float> const& times, std::vector<Q> const& rot, double omega[3], float& maxErr) {
  if (rot.size() < 3 || rot.size() != times.size()) return false;
  double axisSum[3] = {0, 0, 0}, total = 0, duration = times.back() - times.front();
  if (duration <= 0) return false;
  std::vector<double> rates;
  double ref[3] = {0, 0, 0};
  bool haveRef = false;
  for (size_t i = 1; i < rot.size(); i++) {
    double dt = times[i] - times[i - 1];
    if (dt <= 0) return false;
    double axis[3], angle;
    AxisAngle(Mul(rot[i], Conj(rot[i - 1])), axis, angle);  // world-space step
    if (angle < 1e-4) {
      rates.push_back(0);
      continue;
    }
    if (!haveRef) {
      std::copy(axis, axis + 3, ref);
      haveRef = true;
    }
    double dot = axis[0] * ref[0] + axis[1] * ref[1] + axis[2] * ref[2];
    if (std::fabs(dot) < 0.995) return false;  // axis wanders: not a single-axis spin
    double signedAngle = dot < 0 ? -angle : angle;
    rates.push_back(signedAngle / dt);
    total += signedAngle;
  }
  if (!haveRef) return false;
  double rate = total / duration;  // deg/s about ref
  if (std::fabs(rate) < 1e-3) return false;
  maxErr = 0;
  for (size_t i = 0; i < rates.size(); i++) {
    double dt = times[i + 1] - times[i];
    maxErr = std::max(maxErr, static_cast<float>(std::fabs(rates[i] - rate) * dt));
  }
  if (maxErr > 2.0f) return false;  // speed changes by more than 2 degrees per sample
  for (int k = 0; k < 3; k++) omega[k] = ref[k] * rate;
  (void)axisSum;
  return true;
}

bool Varies(std::vector<Vec4> const& v, float eps) {
  for (auto const& a : v)
    for (int i = 0; i < 4; i++)
      if (std::fabs(a[i] - v.front()[i]) > eps) return true;
  return false;
}

// Up to 16 evenly spaced control points over one loop.
std::vector<CurvePoint> Resample(std::vector<float> const& times, std::vector<Vec4> const& values, float period) {
  std::vector<CurvePoint> out;
  size_t n = values.size();
  size_t step = std::max<size_t>(1, n / 16);
  for (size_t i = 0; i < n; i += step) out.push_back({period > 0 ? times[i] / period : 0, values[i]});
  if (out.back().time < 1.0f && n > 1) out.push_back({1.0f, values.back()});
  return out;
}

}  // namespace

Spin const* Plan::SpinFor(HandSource const& hand, int node) const {
  Spin const* best = nullptr;
  int bestDepth = -1;
  for (auto const& s : spins) {
    if (!hand.IsUnder(node, s.node)) continue;
    int depth = 0;
    for (int n = s.node; n >= 0 && n < static_cast<int>(hand.nodes.size()) && depth < 256; n = hand.nodes[n].parent) depth++;
    if (depth > bestDepth) {
      best = &s;
      bestDepth = depth;
    }
  }
  return best;
}

Plan Analyze(HandSource const& hand, Report& report, std::string const& subject) {
  Plan plan;
  char const* feature = "animation";
  for (auto const& clip : hand.clips) {
    plan.clips++;
    std::string const where = subject + " clip '" + clip.name + "'";
    if (clip.times.size() < 2 || clip.length <= 0) {
      report.Property(feature, where, PropertyStatus::Skipped, "no samples (empty or zero-length clip)");
      continue;
    }
    std::string const loopNote = clip.looping ? "" : " (the map plays it once; ReeSabers loops it)";

    for (auto const& t : clip.nodes) {
      plan.tracks++;
      std::string const node = NodeName(hand, t.node);
      bool moves = t.position.size() == clip.times.size() && !Constant(t.position, 1e-4f);
      bool turns = t.rotation.size() == clip.times.size() && !Constant(t.rotation, 1e-4f);
      bool scales = t.scale.size() == clip.times.size() && !Constant(t.scale, 1e-4f);

      if (turns) {
        double omega[3];
        float err = 0;
        if (!moves && FitSpin(clip.times, t.rotation, omega, err)) {
          Spin s;
          s.node = t.node;
          s.clip = clip.name;
          s.pivot = {t.position.front()[0], t.position.front()[1], t.position.front()[2]};
          s.degreesPerSec = {static_cast<float>(omega[0]), static_cast<float>(omega[1]), static_cast<float>(omega[2])};
          s.maxErrorDeg = err;
          s.looping = clip.looping;
          plan.spins.push_back(s);
          plan.converted++;
          report.Property(feature, where + " rotation of " + node, PropertyStatus::Approximated,
                          "steady spin " + Fmt(s.degreesPerSec.x) + ", " + Fmt(s.degreesPerSec.y) + ", " +
                              Fmt(s.degreesPerSec.z) + " deg/s -> group RotationSpeed (fit within " + Fmt(err) +
                              " deg)" + loopNote);
        } else {
          plan.unsupported++;
          report.Property(feature, where + " rotation of " + node, PropertyStatus::Unsupported,
                          moves ? "rotation combined with movement has no ReeSabers equivalent"
                                : "rotation is not a steady spin about one axis; ReeSabers only has constant spins");
        }
      }
      if (moves && !turns) {
        plan.unsupported++;
        report.Property(feature, where + " position of " + node, PropertyStatus::Unsupported,
                        "ReeSabers has no keyframed movement");
      } else if (moves) {
        // already reported with the rotation
      }
      if (scales) {
        bool uniform = true;
        for (auto const& sc : t.scale)
          if (std::fabs(sc[0] - sc[1]) > 1e-3f * std::max(1.0f, std::fabs(sc[0])) ||
              std::fabs(sc[0] - sc[2]) > 1e-3f * std::max(1.0f, std::fabs(sc[0])))
            uniform = false;
        float rest = t.scale.front()[0];
        if (std::fabs(rest) < 1e-6f) rest = 1.0f;
        std::vector<Vec4> values;
        for (auto const& sc : t.scale) values.push_back({(sc[0] + sc[1] + sc[2]) / 3.0f / rest, 0, 0, 0});
        Loop l;
        l.kind = Loop::Kind::Scale;
        l.node = t.node;
        l.clip = clip.name;
        l.property = "scale";
        l.period = clip.length;
        l.curve = Resample(clip.times, values, clip.length);
        plan.loops.push_back(std::move(l));
        plan.converted++;
        report.Property(feature, where + " scale of " + node, PropertyStatus::Approximated,
                        std::string(uniform ? "uniform" : "non-uniform (averaged)") +
                            " scale loop -> Time-loop driver scale curve over " + Fmt(clip.length) + " s" + loopNote);
      }
    }

    for (auto const& m : clip.materials) {
      plan.tracks++;
      std::string const what = where + " " + m.property + " on " + NodeName(hand, m.node);
      if (m.values.size() != clip.times.size() || !Varies(m.values, 1e-4f)) continue;
      if (m.property.size() > 3 && m.property.compare(m.property.size() - 3, 3, "_ST") == 0) {
        // Texture scale/offset: a linear offset change is a UV scroll.
        auto const& a = m.values.front();
        auto const& b = m.values.back();
        float dt = clip.times.back() - clip.times.front();
        bool scaleChanges = std::fabs(a[0] - b[0]) > 1e-4f || std::fabs(a[1] - b[1]) > 1e-4f;
        bool linear = true;
        for (size_t i = 0; i < m.values.size(); i++) {
          float f = dt > 0 ? (clip.times[i] - clip.times.front()) / dt : 0;
          for (int k = 2; k < 4; k++)
            if (std::fabs(a[k] + (b[k] - a[k]) * f - m.values[i][k]) > 1e-3f) linear = false;
        }
        if (!scaleChanges && linear && dt > 0) {
          UvScroll s{m.node, clip.name, (b[2] - a[2]) / dt, (b[3] - a[3]) / dt};
          plan.scrolls.push_back(s);
          plan.converted++;
          report.Property(feature, what, PropertyStatus::Approximated,
                          "linear texture offset -> uvScroll " + Fmt(s.u) + ", " + Fmt(s.v) + " per second" + loopNote);
        } else {
          plan.unsupported++;
          report.Property(feature, what, PropertyStatus::Unsupported, "texture tiling animation is not a steady scroll");
        }
      } else if (m.property.find("Color") != std::string::npos || m.property.find("Tint") != std::string::npos) {
        Loop l;
        l.kind = Loop::Kind::Color;
        l.node = m.node;
        l.clip = clip.name;
        l.property = m.property;
        l.period = clip.length;
        l.curve = Resample(clip.times, m.values, clip.length);
        plan.loops.push_back(std::move(l));
        plan.converted++;
        report.Property(feature, what, PropertyStatus::Approximated,
                        "colour loop -> Time-loop driver colour/alpha curve over " + Fmt(clip.length) + " s" + loopNote);
      } else {
        plan.unsupported++;
        report.Property(feature, what, PropertyStatus::Unsupported, "no ReeSabers equivalent for this material value");
      }
    }
  }
  if (plan.clips > 0 && plan.tracks == 0)
    report.Property(feature, subject, PropertyStatus::Skipped, "clips found but nothing in them moved when sampled");
  return plan;
}

}  // namespace vtr::animation
