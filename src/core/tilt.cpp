#include "core/tilt.h"

#include <algorithm>
#include <cmath>

namespace tl::tilt {

namespace {
constexpr float kDegrees = 180 / 3.14159265f;

// Steering by tilt stays under 200 degrees a second, even in a hurry; a flick of the wrists passes 400.
constexpr float kFast = 300, kSlow = 120; // degrees a second
constexpr float kLong = 0.012f;           // seconds at speed: a knock is shorter
constexpr float kPause = 0.35f;           // seconds: covers the way back
} // namespace

// The turning speed says how the controller moved, without the shaking that the pull has. The pull says where down is in the
// long run.
void Pose::follow(const float (&pull)[3], const float (&turn)[3], float seconds) {
    const float a = std::sqrt(pull[0] * pull[0] + pull[1] * pull[1] + pull[2] * pull[2]);
    if (a < 0.1f)
        return;
    if (!known_)
        for (int i = 0; i < 3; ++i)
            up_[i] = pull[i] / a;
    known_ = true;
    const float k = seconds / kDegrees, x = turn[0] * k, y = turn[1] * k, z = turn[2] * k;
    const float u[3] = {up_[0], up_[1], up_[2]};
    rollSpeed = (turn[2] * u[1] - turn[1] * u[2]) / std::sqrt(std::max(0.05f, 1 - u[0] * u[0]));
    pitchSpeed = turn[0];
    up_[0] -= y * u[2] - z * u[1];
    up_[1] -= z * u[0] - x * u[2];
    up_[2] -= x * u[1] - y * u[0];
    const float trust = a > 0.6f && a < 1.4f ? std::min(1.0f, seconds / 0.4f) : 0;  // none while it's jerked about
    float n = 0;
    for (int i = 0; i < 3; ++i) {
        up_[i] += (pull[i] / a - up_[i]) * trust;
        n += up_[i] * up_[i];
    }
    n = std::sqrt(n);
    for (float& v : up_)
        v /= n;
    roll = std::asin(std::clamp(up_[0], -1.0f, 1.0f)) * kDegrees;
    if (up_[1] * up_[1] + up_[2] * up_[2] > 0.05f)  // not on its side
        pitch = std::atan2(up_[1], up_[2]) * kDegrees;
}

Flick Flicks::next(const Pose& pose, float seconds) {
    const float roll = std::fabs(pose.rollSpeed), pitch = std::fabs(pose.pitchSpeed), speed = std::max(roll, pitch);
    quiet_ = std::max(0.0f, quiet_ - seconds);
    if (settling_ && !quiet_ && speed < kSlow)
        settling_ = false;
    Flick now = Flick::None;
    if (!settling_ && speed >= kFast)
        now = roll >= pitch ? (pose.rollSpeed > 0 ? Flick::RollLeft : Flick::RollRight)
                            : (pose.pitchSpeed > 0 ? Flick::FlipBack : Flick::FlipForward);
    fast_ = now != Flick::None && now == towards_ ? fast_ + seconds : 0;
    towards_ = now;
    if (now == Flick::None || fast_ < kLong)
        return Flick::None;
    settling_ = true;
    quiet_ = kPause;
    fast_ = 0;
    towards_ = Flick::None;
    return now;
}

} // namespace tl::tilt
