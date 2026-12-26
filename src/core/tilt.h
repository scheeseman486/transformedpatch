#pragma once
// How a player holds and flicks a controller, from its motion sensors. Shared with nothing of the game's, so it can be tested.
// The controller lies face up: X to the right, Y away from the player, Z up through its face.

namespace tl::tilt {

// The angles at which it's held.
class Pose {
public:
    // `pull` in g: what the sensors feel, 1 upwards at rest. `turn` in degrees a second around each axis.
    void follow(const float (&pull)[3], const float (&turn)[3], float seconds);
    bool known() const { return known_; }

    float roll = 0, pitch = 0;           // degrees: left side down, and far side up
    float rollSpeed = 0, pitchSpeed = 0; // degrees a second, from turning alone

private:
    bool known_ = false;
    float up_[3] = {};
};

enum class Flick { None, RollLeft, RollRight, FlipForward, FlipBack };

// Finds quick flicks. The way back from one, and a wobble at its end, are no flicks.
class Flicks {
public:
    Flick next(const Pose& pose, float seconds);

private:
    float fast_ = 0;  // seconds at speed
    float quiet_ = 0; // seconds until the next one may come
    Flick towards_ = Flick::None;
    bool settling_ = false;
};

} // namespace tl::tilt
