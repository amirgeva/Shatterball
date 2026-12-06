#pragma once

#include <cstdint>

#include "core/rng.h"
#include "core/world.h"

namespace shatter {

// A computer player for the menu's attract mode, screenshots and tests. It
// predicts where the most urgent ball will meet the paddle (walls folded in,
// bricks ignored) and lands it off-centre to send it at a chosen brick. When
// steel is in the way it traces other rebound angles, walls included, for a
// shot whose first contact is a brick it can break. It also fetches helpful
// capsules when there is time.
class Autopilot {
public:
    explicit Autopilot(uint64_t seed = 7, float maxSpeed = 900.f) : rng_(seed), maxSpeed_(maxSpeed) {}

    // Moves the paddle and launches held balls.
    void drive(World& w, float dt);

private:
    void pickTarget(const World& w);
    float planShot(const World& w, float land);
    int traceShot(const World& w, float x, float offset) const;

    Rng rng_;
    float maxSpeed_;  // px/s the paddle may move
    float x_ = kFieldW * 0.5f;
    float wait_ = 0.f;
    float retarget_ = 0.f;
    int targetC_ = -1, targetR_ = -1;
    float jitter_ = 0.f;
    float plan_ = 0.f;      // chosen hit offset, -1 .. 1
    float planAge_ = 1e9f;  // seconds since the shot was planned
};

}  // namespace shatter
