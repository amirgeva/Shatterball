#include "core/autopilot.h"

#include <algorithm>
#include <cmath>

namespace shatter {
namespace {

// Where a ball travelling freely sideways ends up, with the side walls folded in.
float fold(float x) {
    const float lo = kBallR, span = kFieldW - 2.f * kBallR;
    float u = std::fmod(x - lo, 2.f * span);
    if (u < 0.f) u += 2.f * span;
    return lo + (u <= span ? u : 2.f * span - u);
}

bool breakable(const World& w, int c, int r) {
    if (c < 0 || r < 0) return false;
    const BrickKind k = w.brick(c, r).kind;
    return k == BrickKind::Glass || k == BrickKind::Silver;
}

}  // namespace

// A random breakable brick, favouring low rows (they are easier to reach).
void Autopilot::pickTarget(const World& w) {
    targetC_ = targetR_ = -1;
    float total = 0.f;
    for (int r = 0; r < kRows; ++r)
        for (int c = 0; c < kCols; ++c)
            if (breakable(w, c, r)) total += float(r + 2);
    if (total <= 0.f) return;
    float pick = rng_.uniform() * total;
    for (int r = 0; r < kRows && targetC_ < 0; ++r)
        for (int c = 0; c < kCols; ++c) {
            if (!breakable(w, c, r)) continue;
            pick -= float(r + 2);
            if (pick <= 0.f) {
                targetC_ = c;
                targetR_ = r;
                break;
            }
        }
    retarget_ = rng_.uniform(2.5f, 6.f);
    jitter_ = rng_.uniform(-0.08f, 0.08f);
}

// Follows a straight shot leaving the paddle at x with the given hit offset,
// bouncing off the walls, to the first brick its leading edge meets.
// Returns 2 for the target brick, 1 for another breakable brick, 0 for steel
// or nothing within reach.
int Autopilot::traceShot(const World& w, float x, float offset) const {
    const float a = offset * kMaxBounce;
    float dx = std::sin(a), dy = -std::cos(a);
    float px = x, py = kPaddleY - kBallR;
    for (int i = 0; i < 500; ++i) {
        px += dx * 2.f;
        py += dy * 2.f;
        if (px < kBallR) px = 2.f * kBallR - px, dx = -dx;
        if (px > kFieldW - kBallR) px = 2.f * (kFieldW - kBallR) - px, dx = -dx;
        if (py < kBallR) py = 2.f * kBallR - py, dy = -dy;
        if (py > kPaddleY) return 0;
        const float ex = px + dx * kBallR, ey = py + dy * kBallR;
        const int c = int(std::floor(ex / kBrickW)), r = int(std::floor(ey / kBrickH));
        if (c < 0 || c >= kCols || r < 0 || r >= kRows) continue;
        const BrickKind k = w.brick(c, r).kind;
        if (k == BrickKind::None) continue;
        if (k == BrickKind::Steel) return 0;
        return c == targetC_ && r == targetR_ ? 2 : 1;
    }
    return 0;
}

// The hit offset for a ball about to land at x = land.
float Autopilot::planShot(const World& w, float land) {
    float aim = 0.f;
    if (targetC_ >= 0) {
        const float tx = (float(targetC_) + 0.5f) * kBrickW, ty = (float(targetR_) + 0.5f) * kBrickH;
        aim = std::atan2(tx - land, kPaddleY - ty) / kMaxBounce;
    }
    aim = std::clamp(aim + jitter_, -0.8f, 0.8f);
    float best = aim;
    int score = traceShot(w, land, aim);
    if (score < 2) {
        for (int k = 0; k <= 20; ++k) {
            const float o = -0.8f + 0.08f * float(k);
            const int s = traceShot(w, land, o);
            if (s > score || (s == score && s > 0 && std::fabs(o - aim) < std::fabs(best - aim))) {
                best = o;
                score = s;
            }
        }
    }
    if (score == 0) best = rng_.uniform(-0.7f, 0.7f);  // nothing clear: try something new
    return best;
}

void Autopilot::drive(World& w, float dt) {
    if (w.phase() != Phase::Play) {
        x_ = w.paddleX();
        wait_ = 0.f;
        return;
    }
    const float half = w.paddleW() * 0.5f;
    retarget_ -= dt;
    if (retarget_ <= 0.f || !breakable(w, targetC_, targetR_)) pickTarget(w);

    // The ball that reaches the paddle line first.
    bool incoming = false, held = false;
    float soonest = 1e9f, land = x_;
    const Ball* lowest = nullptr;
    for (const Ball& b : w.balls()) {
        if (b.held) {
            held = true;
            continue;
        }
        if (!lowest || b.y > lowest->y) lowest = &b;
        if (b.vy <= 1e-3f) continue;
        const float t = (kPaddleY - kBallR - b.y) / b.vy;
        if (t < -0.01f) continue;  // already past the paddle
        if (t < soonest) {
            soonest = t;
            land = fold(b.x + b.vx * std::max(0.f, t));
            incoming = true;
        }
    }

    float goal = x_;
    planAge_ += dt;
    if (incoming) {
        // Land the ball off-centre so the rebound heads for a brick. The plan is
        // refreshed as the landing prediction firms up.
        if (planAge_ > 0.12f) {
            plan_ = planShot(w, land);
            planAge_ = 0.f;
        }
        goal = land - plan_ * (half + kBallR * 0.5f);
    } else if (lowest) {
        goal = lowest->x;
    }

    // Fetch a helpful capsule if the paddle can get there and back in time.
    for (const Capsule& c : w.capsules()) {
        if (!powerIsGood(c.kind)) continue;
        const float t = (kPaddleY - (c.y + kCapsuleH * 0.5f)) / kCapsuleFall;
        if (t < 0.f || t > 2.f) continue;
        const float there = std::fabs(c.x - x_) / maxSpeed_;
        const float back = std::fabs(goal - c.x) / maxSpeed_;
        if (there <= t + 0.02f && (!incoming || t + back + 0.05f < soonest)) {
            goal = c.x;
            break;
        }
    }

    if (held) {
        wait_ += dt;
        if (wait_ > 0.5f) {
            w.launch();
            wait_ = 0.f;
        }
    } else {
        wait_ = 0.f;
    }

    const float step = maxSpeed_ * dt;
    x_ += std::clamp(goal - x_, -step, step);
    x_ = std::clamp(x_, half, kFieldW - half);
    w.setPaddleTarget(x_);
}

}  // namespace shatter
