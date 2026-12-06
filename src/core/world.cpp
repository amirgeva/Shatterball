#include "core/world.h"

#include <algorithm>
#include <cmath>

namespace shatter {
namespace {

constexpr float kMinVertical = 0.28f;   // |vy| / speed never drops below this after a bounce
constexpr float kMaxStep = 1.5f;        // collision sub-step length, px
constexpr float kResizeRate = 150.f;    // px/s while the paddle grows or shrinks
constexpr float kDropChance = 0.16f;    // chance that a broken brick releases a capsule
constexpr int kDropPity = 15;           // ... and a capsule is certain after this many without one
constexpr int kMaxCapsules = 3;         // falling at once
constexpr float kLostDelay = 1.6f;
constexpr float kClearDelay = 2.6f;
constexpr float kStuckTime = 10.f;      // no progress for this long: bounces get a random nudge
constexpr int kCapsulePoints = 100;
constexpr int kClearBonus = 2000;
constexpr int kMaxLives = 9;
constexpr float kSplitAngle = 0.42f;    // radians between the balls of a split

constexpr float kPaddleWidths[kMaxSize - kMinSize + 1] = {34.f, 52.f, 72.f, 92.f};
constexpr int kGlassPoints[kColorCount] = {40, 50, 60, 70, 80, 90, 100, 110, 120};

const char* const kPowerNames[kPowerCount] = {"WIDE", "NARROW", "TRIPLE", "SLOW", "FAST", "CATCH"};
const char* const kPowerText[kPowerCount] = {"WIDER PADDLE", "NARROW PADDLE", "SPLIT INTO 3",
                                             "SLOWER BALL",  "FASTER BALL",   "BALL STICKS"};
const char kPowerLetters[kPowerCount] = {'W', 'N', '3', 'S', 'F', 'C'};
const int kPowerWeights[kPowerCount] = {18, 10, 16, 14, 10, 14};

}  // namespace

float paddleWidth(int size) { return kPaddleWidths[std::clamp(size, kMinSize, kMaxSize) - kMinSize]; }
int glassPoints(int color) { return kGlassPoints[std::clamp(color, 0, kColorCount - 1)]; }

const char* powerName(Power p) { return kPowerNames[std::clamp(int(p), 0, kPowerCount - 1)]; }
const char* powerDescription(Power p) { return kPowerText[std::clamp(int(p), 0, kPowerCount - 1)]; }
char powerLetter(Power p) { return kPowerLetters[std::clamp(int(p), 0, kPowerCount - 1)]; }
bool powerIsGood(Power p) { return p != Power::Narrow && p != Power::Fast; }

World::World(uint64_t seed) : rng_(seed) { paddleW_ = paddleWidth(0); }

// ---------------------------------------------------------------- setup

void World::newGame(int startLevel) {
    score_ = 0;
    lives_ = kStartLives;
    nextExtra_ = kExtraLifeEvery;
    paddleX_ = target_ = kFieldW * 0.5f;
    loadLevel(startLevel);
}

void World::loadLevel(int index) {
    level_ = std::clamp(index, 0, levelCount() - 1);
    const LevelDef& def = levelDef(level_);
    const uint8_t silverHits = level_ < 6 ? 2 : 3;
    bricks_.fill(Brick{});
    breakable_ = 0;
    for (int r = 0; r < kRows && def.rows[r]; ++r) {
        for (int c = 0; c < kCols && def.rows[r][c]; ++c) {
            const char code = def.rows[r][c];
            Brick& b = brickAt(c, r);
            if (code == 'S') {
                b.kind = BrickKind::Silver;
                b.hits = b.maxHits = silverHits;
            } else if (code == '#') {
                b.kind = BrickKind::Steel;
            } else if (glassIndex(code) >= 0) {
                b.kind = BrickKind::Glass;
                b.color = uint8_t(glassIndex(code));
            }
            if (b.kind == BrickKind::Glass || b.kind == BrickKind::Silver) ++breakable_;
        }
    }
    phase_ = Phase::Play;
    phaseT_ = 0.f;
    levelT_ = 0.f;
    resetLife();
    emit(Ev::LevelStart, kFieldW * 0.5f, kFieldH * 0.5f, level_);
}

void World::endPowers() {
    size_ = 0;
    slowT_ = fastT_ = catchT_ = 0.f;
}

// A fresh paddle with one ball waiting on it; power-ups are cancelled.
void World::resetLife() {
    balls_.clear();
    capsules_.clear();
    endPowers();
    paddleW_ = paddleWidth(0);
    lifeT_ = 0.f;
    combo_ = 0;
    sinceProgress_ = 0.f;
    speed_ = targetSpeed();
    Ball b;
    b.id = nextId_++;
    b.held = b.serve = true;
    b.x = paddleX_;
    b.y = kPaddleY - kBallR;
    balls_.push_back(b);
}

float World::baseSpeed() const { return 200.f + 7.f * float(std::min(level_, 9)); }

// The ball speeds up the longer a life lasts, up to 22% faster; Slow and Fast scale that.
float World::targetSpeed() const {
    const float ramp = 1.f + 0.22f * (1.f - std::exp(-lifeT_ / 75.f));
    float power = 1.f;
    if (slowT_ > 0.f) power = 0.62f;
    else if (fastT_ > 0.f) power = 1.4f;
    return baseSpeed() * ramp * power;
}

// ---------------------------------------------------------------- input

void World::setPaddleTarget(float x) { target_ = x; }

void World::launch() {
    if (phase_ != Phase::Play) return;
    for (Ball& b : balls_)
        if (b.held) release(b);
}

void World::release(Ball& b) {
    float off;
    if (b.serve) {
        off = rng_.uniform(0.2f, 0.5f) * (rng_.below(2) ? 1.f : -1.f);
    } else {
        off = b.holdX / (paddleW_ * 0.5f);
        if (std::fabs(off) < 0.12f) off = off < 0.f ? -0.12f : 0.12f;
    }
    b.held = b.serve = false;
    b.y = kPaddleY - kBallR - 0.5f;
    rebound(b, std::clamp(off, -0.9f, 0.9f));
    emit(Ev::Launch, b.x, b.y);
}

// ---------------------------------------------------------------- simulation

void World::update(float dt) {
    acc_ += std::clamp(dt, 0.f, 0.1f);
    while (acc_ >= kTick) {
        tick();
        acc_ -= kTick;
    }
}

void World::tick() {
    const float dt = kTick;
    phaseT_ += dt;
    for (Brick& b : bricks_)
        if (b.flash > 0.f) b.flash = std::max(0.f, b.flash - dt * 5.f);

    switch (phase_) {
        case Phase::Play:
            break;
        case Phase::Lost:
            if (phaseT_ >= kLostDelay) {
                if (lives_ <= 0) {
                    phase_ = Phase::GameOver;
                    phaseT_ = 0.f;
                    emit(Ev::GameOver, kFieldW * 0.5f, kFieldH * 0.5f);
                } else {
                    phase_ = Phase::Play;
                    phaseT_ = 0.f;
                    resetLife();
                }
            }
            movePaddle(dt);
            return;
        case Phase::Clear:
            if (phaseT_ >= kClearDelay) {
                if (level_ + 1 < levelCount()) {
                    loadLevel(level_ + 1);
                } else {
                    phase_ = Phase::Victory;
                    phaseT_ = 0.f;
                    balls_.clear();
                    endPowers();
                    emit(Ev::Victory, kFieldW * 0.5f, kFieldH * 0.5f);
                }
            }
            movePaddle(dt);
            return;
        case Phase::GameOver:
        case Phase::Victory:
            return;
    }

    levelT_ += dt;
    lifeT_ += dt;
    sinceProgress_ += dt;
    slowT_ = std::max(0.f, slowT_ - dt);
    fastT_ = std::max(0.f, fastT_ - dt);
    catchT_ = std::max(0.f, catchT_ - dt);
    // Speed changes (Slow, Fast, the ramp) ease in over a fraction of a second.
    speed_ += (targetSpeed() - speed_) * std::min(1.f, dt * 3.f);

    movePaddle(dt);
    moveBalls(dt);
    moveCapsules(dt);

    if (breakable_ <= 0) clearLevel();
    else if (balls_.empty()) loseLife();
}

void World::movePaddle(float dt) {
    const float goal = paddleWidth(size_);
    if (paddleW_ < goal) paddleW_ = std::min(goal, paddleW_ + kResizeRate * dt);
    else if (paddleW_ > goal) paddleW_ = std::max(goal, paddleW_ - kResizeRate * dt);
    const float half = paddleW_ * 0.5f;
    paddleX_ = std::clamp(target_, half, kFieldW - half);
    for (Ball& b : balls_) {
        if (!b.held) continue;
        b.holdX = std::clamp(b.holdX, -half + kBallR, half - kBallR);
        b.x = paddleX_ + b.holdX;
        b.y = kPaddleY - kBallR;
    }
}

void World::moveBalls(float dt) {
    for (size_t i = 0; i < balls_.size();) {
        Ball& b = balls_[i];
        if (b.held) {
            b.holdT += dt;
            if (b.holdT >= (b.serve ? kServeHold : kCatchHold)) release(b);
            ++i;
            continue;
        }
        const float sp = std::hypot(b.vx, b.vy);
        if (sp > 1e-3f) {
            b.vx *= speed_ / sp;
            b.vy *= speed_ / sp;
        } else {
            b.vx = 0.f;
            b.vy = -speed_;
        }
        const int steps = std::max(1, int(std::ceil(speed_ * dt / kMaxStep)));
        const float h = dt / float(steps);
        bool lost = false;
        for (int s = 0; s < steps && !b.held; ++s) {
            b.x += b.vx * h;
            b.y += b.vy * h;
            collideWalls(b);
            collideBricks(b);
            collidePaddle(b);
            if (b.y - kBallR > kFieldH) {
                lost = true;
                break;
            }
        }
        if (lost) {
            emit(Ev::BallLost, b.x, kFieldH);
            balls_.erase(balls_.begin() + std::ptrdiff_t(i));
            continue;
        }
        ++i;
    }
}

void World::collideWalls(Ball& b) {
    bool hit = false;
    if (b.x < kBallR) {
        b.x = kBallR;
        if (b.vx < 0.f) b.vx = -b.vx, hit = true;
    } else if (b.x > kFieldW - kBallR) {
        b.x = kFieldW - kBallR;
        if (b.vx > 0.f) b.vx = -b.vx, hit = true;
    }
    if (b.y < kBallR) {
        b.y = kBallR;
        if (b.vy < 0.f) b.vy = -b.vy, hit = true;
    }
    if (hit) {
        afterBounce(b);
        emit(Ev::Wall, b.x, b.y);
    }
}

bool World::solid(int c, int r) const {
    if (c < 0 || c >= kCols || r < 0 || r >= kRows) return false;
    return brick(c, r).kind != BrickKind::None;
}

// Circle against the brick grid. The normals of every brick the ball
// overlaps are summed, so a ball meeting the seam between two bricks bounces
// off the flat face instead of a corner. A corner that has a neighbouring
// brick beside it is treated as part of that face for the same reason.
void World::collideBricks(Ball& b) {
    const int c0 = std::max(0, int(std::floor((b.x - kBallR) / kBrickW)));
    const int c1 = std::min(kCols - 1, int(std::floor((b.x + kBallR) / kBrickW)));
    const int r0 = std::max(0, int(std::floor((b.y - kBallR) / kBrickH)));
    const int r1 = std::min(kRows - 1, int(std::floor((b.y + kBallR) / kBrickH)));
    if (c0 > c1 || r0 > r1) return;

    float nx = 0.f, ny = 0.f, push = 0.f;
    int hitC[4], hitR[4], hits = 0;
    for (int r = r0; r <= r1; ++r) {
        for (int c = c0; c <= c1; ++c) {
            if (!solid(c, r)) continue;
            const float x0 = float(c) * kBrickW, x1 = x0 + kBrickW;
            const float y0 = float(r) * kBrickH, y1 = y0 + kBrickH;
            const float px = std::clamp(b.x, x0, x1), py = std::clamp(b.y, y0, y1);
            const float dx = b.x - px, dy = b.y - py;
            const float d2 = dx * dx + dy * dy;
            if (d2 >= kBallR * kBallR) continue;
            float mx, my, pen;
            if (d2 < 1e-8f) {
                // Centre inside the brick (only possible after a pathological step):
                // leave through the nearest face.
                const float dl = b.x - x0, dr = x1 - b.x, dt = b.y - y0, db = y1 - b.y;
                const float m = std::min(std::min(dl, dr), std::min(dt, db));
                mx = m == dl ? -1.f : (m == dr ? 1.f : 0.f);
                my = mx != 0.f ? 0.f : (m == dt ? -1.f : 1.f);
                pen = m + kBallR;
            } else {
                const float d = std::sqrt(d2);
                mx = dx / d;
                my = dy / d;
                pen = kBallR - d;
                if (dx != 0.f && dy != 0.f) {
                    const int sx = dx > 0.f ? 1 : -1, sy = dy > 0.f ? 1 : -1;
                    if (solid(c + sx, r)) {
                        mx = 0.f;
                        my = float(sy);
                        pen = kBallR - std::fabs(dy);
                    } else if (solid(c, r + sy)) {
                        mx = float(sx);
                        my = 0.f;
                        pen = kBallR - std::fabs(dx);
                    }
                }
            }
            nx += mx;
            ny += my;
            push = std::max(push, pen);
            if (hits < 4) {
                hitC[hits] = c;
                hitR[hits] = r;
                ++hits;
            }
        }
    }
    if (!hits) return;

    const float nl = std::hypot(nx, ny);
    if (nl < 1e-4f) {
        // Opposing faces at once: turn around.
        b.vx = -b.vx;
        b.vy = -b.vy;
    } else {
        nx /= nl;
        ny /= nl;
        b.x += nx * push;
        b.y += ny * push;
        const float vn = b.vx * nx + b.vy * ny;
        if (vn >= 0.f) return;  // already moving away: separated, no new hit
        b.vx -= 2.f * vn * nx;
        b.vy -= 2.f * vn * ny;
    }
    afterBounce(b);
    for (int i = 0; i < hits; ++i) hitBrick(hitC[i], hitR[i]);
}

void World::hitBrick(int c, int r) {
    Brick& k = brickAt(c, r);
    const float cx = (float(c) + 0.5f) * kBrickW, cy = (float(r) + 0.5f) * kBrickH;
    k.flash = 1.f;
    bool destroyed = false;
    switch (k.kind) {
        case BrickKind::Glass:
            addScore(glassPoints(k.color));
            emit(Ev::BrickBreak, cx, cy, k.color, combo_);
            destroyed = true;
            break;
        case BrickKind::Silver:
            if (k.hits > 0) --k.hits;
            if (k.hits == 0) {
                addScore(50 + 25 * (level_ + 1));
                emit(Ev::BrickBreak, cx, cy, kSilverColor, combo_);
                destroyed = true;
            } else {
                emit(Ev::BrickHit, cx, cy, kSilverColor, combo_);
                sinceProgress_ = 0.f;
            }
            break;
        case BrickKind::Steel:
            emit(Ev::SteelHit, cx, cy, kSteelColor, combo_);
            return;
        case BrickKind::None:
            return;
    }
    ++combo_;
    if (destroyed) {
        k = Brick{};
        --breakable_;
        sinceProgress_ = 0.f;
        if (breakable_ > 0) maybeDrop(cx, cy);
    }
}

void World::collidePaddle(Ball& b) {
    if (b.vy <= 0.f || b.held) return;
    const float half = paddleW_ * 0.5f;
    const float x0 = paddleX_ - half, x1 = paddleX_ + half;
    const float y0 = kPaddleY, y1 = kPaddleY + kPaddleH;
    const float px = std::clamp(b.x, x0, x1), py = std::clamp(b.y, y0, y1);
    const float dx = b.x - px, dy = b.y - py;
    if (dx * dx + dy * dy >= kBallR * kBallR) return;

    if (b.y <= y0 + 1.f) {
        // The top face (corners included): the rebound angle depends only on
        // where the ball lands, from straight up in the middle to 60 degrees at the ends.
        const float off = std::clamp((b.x - paddleX_) / (half + kBallR * 0.5f), -1.f, 1.f);
        b.y = y0 - kBallR;
        combo_ = 0;
        sinceProgress_ = 0.f;
        if (catchT_ > 0.f) {
            b.held = true;
            b.serve = false;
            b.holdT = 0.f;
            b.holdX = std::clamp(b.x - paddleX_, -half + kBallR, half - kBallR);
            b.vx = b.vy = 0.f;
            emit(Ev::Caught, b.x, b.y);
        } else {
            rebound(b, off);
            emit(Ev::Paddle, b.x, y0, int(std::lround(off * 100.f)));
        }
    } else {
        // The side of the paddle (it moved into the ball): bat it sideways.
        const float s = b.x < paddleX_ ? -1.f : 1.f;
        b.x = std::clamp(paddleX_ + s * (half + kBallR), kBallR, kFieldW - kBallR);
        if (b.vx * s <= 0.f) b.vx = s * std::max(std::fabs(b.vx), speed_ * 0.4f);
        emit(Ev::Paddle, b.x, b.y, int(s * 100.f));
    }
}

void World::rebound(Ball& b, float offset) {
    const float a = offset * kMaxBounce;
    b.vx = speed_ * std::sin(a);
    b.vy = -speed_ * std::cos(a);
}

// Keeps the ball from settling into a flat, near-horizontal path, and nudges
// it when nothing has happened for a while (a ball circling between steel).
void World::afterBounce(Ball& b) {
    const float sp = std::hypot(b.vx, b.vy);
    if (sp < 1e-3f) {
        b.vx = 0.f;
        b.vy = speed_;
        return;
    }
    float dx = b.vx / sp, dy = b.vy / sp;
    if (sinceProgress_ > kStuckTime) {
        const float a = rng_.uniform(0.08f, 0.2f) * (rng_.below(2) ? 1.f : -1.f);
        const float c = std::cos(a), s = std::sin(a);
        const float tx = dx * c - dy * s;
        dy = dx * s + dy * c;
        dx = tx;
    }
    if (std::fabs(dy) < kMinVertical) {
        dy = dy < 0.f ? -kMinVertical : kMinVertical;
        dx = (dx < 0.f ? -1.f : 1.f) * std::sqrt(1.f - dy * dy);
    }
    b.vx = dx * speed_;
    b.vy = dy * speed_;
}

// ---------------------------------------------------------------- power-ups

void World::maybeDrop(float x, float y) {
    ++sinceDrop_;
    if (int(capsules_.size()) >= kMaxCapsules) return;
    if (sinceDrop_ < kDropPity && rng_.uniform() >= kDropChance) return;
    int weights[kPowerCount];
    int total = 0;
    for (int i = 0; i < kPowerCount; ++i) {
        weights[i] = kPowerWeights[i];
        if (i == int(Power::Triple) && balls_.size() >= 8) weights[i] = 0;
        if (i == int(Power::Narrow) && size_ <= kMinSize) weights[i] = 0;
        if (i == int(Power::Wide) && size_ >= kMaxSize) weights[i] /= 3;
        total += weights[i];
    }
    int pick = int(rng_.below(uint32_t(total)));
    int kind = 0;
    while (pick >= weights[kind]) pick -= weights[kind++];
    spawnCapsule(Power(kind), x, y);
    sinceDrop_ = 0;
}

void World::spawnCapsule(Power p, float x, float y) {
    Capsule c;
    c.id = nextId_++;
    c.kind = p;
    c.x = std::clamp(x, kCapsuleW * 0.5f, kFieldW - kCapsuleW * 0.5f);
    c.y = y;
    capsules_.push_back(c);
    emit(Ev::CapsuleDrop, c.x, c.y, int(p));
}

void World::moveCapsules(float dt) {
    const float half = paddleW_ * 0.5f;
    for (size_t i = 0; i < capsules_.size();) {
        Capsule& c = capsules_[i];
        c.y += kCapsuleFall * dt;
        c.t += dt;
        const bool caught = c.x + kCapsuleW * 0.5f > paddleX_ - half && c.x - kCapsuleW * 0.5f < paddleX_ + half &&
                            c.y + kCapsuleH * 0.5f > kPaddleY && c.y - kCapsuleH * 0.5f < kPaddleY + kPaddleH;
        if (caught) {
            const Capsule got = c;
            capsules_.erase(capsules_.begin() + std::ptrdiff_t(i));
            addScore(kCapsulePoints);
            applyPower(got.kind);
            emit(Ev::CapsuleGet, got.x, kPaddleY, int(got.kind));
            continue;
        }
        if (c.y - kCapsuleH * 0.5f > kFieldH) {
            emit(Ev::CapsuleMiss, c.x, kFieldH, int(c.kind));
            capsules_.erase(capsules_.begin() + std::ptrdiff_t(i));
            continue;
        }
        ++i;
    }
}

void World::applyPower(Power p) {
    switch (p) {
        case Power::Wide: size_ = std::min(kMaxSize, size_ + 1); break;
        case Power::Narrow: size_ = std::max(kMinSize, size_ - 1); break;
        case Power::Triple: split(); break;
        case Power::Slow:
            slowT_ = kSlowTime;
            fastT_ = 0.f;
            break;
        case Power::Fast:
            fastT_ = kFastTime;
            slowT_ = 0.f;
            break;
        case Power::Catch: catchT_ = kCatchTime; break;
        case Power::Count: break;
    }
}

// Every ball becomes three: the original plus two turned 24 degrees either
// way. A ball held on the paddle stays there and sends two up.
void World::split() {
    std::vector<Ball> extra;
    for (const Ball& b : balls_) {
        float dx = 0.f, dy = -1.f;
        if (!b.held) {
            const float sp = std::hypot(b.vx, b.vy);
            if (sp > 1e-3f) dx = b.vx / sp, dy = b.vy / sp;
        }
        for (float a : {-kSplitAngle, kSplitAngle}) {
            if (balls_.size() + extra.size() >= size_t(kMaxBalls)) break;
            Ball n = b;
            n.id = nextId_++;
            n.held = n.serve = false;
            n.holdT = 0.f;
            if (b.held) n.y = kPaddleY - kBallR - 1.f;
            const float c = std::cos(a), s = std::sin(a);
            n.vx = (dx * c - dy * s) * speed_;
            n.vy = (dx * s + dy * c) * speed_;
            afterBounce(n);
            extra.push_back(n);
        }
    }
    balls_.insert(balls_.end(), extra.begin(), extra.end());
}

// ---------------------------------------------------------------- lives and levels

void World::loseLife() {
    --lives_;
    phase_ = Phase::Lost;
    phaseT_ = 0.f;
    capsules_.clear();
    endPowers();
    emit(Ev::LifeLost, paddleX_, kPaddleY + kPaddleH * 0.5f);
}

void World::clearLevel() {
    phase_ = Phase::Clear;
    phaseT_ = 0.f;
    capsules_.clear();
    for (Ball& b : balls_) b.vx = b.vy = 0.f;
    addScore(kClearBonus);
    emit(Ev::LevelClear, kFieldW * 0.5f, kFieldH * 0.5f, kClearBonus);
}

void World::addScore(int points) {
    score_ += points;
    while (score_ >= nextExtra_) {
        nextExtra_ += kExtraLifeEvery;
        if (lives_ < kMaxLives) {
            ++lives_;
            emit(Ev::ExtraLife, paddleX_, kPaddleY);
        }
    }
}

void World::emit(Ev type, float x, float y, int a, int b) {
    // Nobody may be reading events (tests); keep the queue bounded.
    if (events_.size() > 4096) events_.erase(events_.begin(), events_.begin() + 2048);
    events_.push_back(Event{type, x, y, a, b});
}

std::vector<Event> World::takeEvents() {
    std::vector<Event> out;
    out.swap(events_);
    return out;
}

// ---------------------------------------------------------------- test helpers

void World::setBrick(int c, int r, const Brick& b) {
    if (c < 0 || c >= kCols || r < 0 || r >= kRows) return;
    Brick& k = brickAt(c, r);
    const bool was = k.kind == BrickKind::Glass || k.kind == BrickKind::Silver;
    const bool is = b.kind == BrickKind::Glass || b.kind == BrickKind::Silver;
    k = b;
    breakable_ += int(is) - int(was);
}

void World::clearBricks() {
    bricks_.fill(Brick{});
    breakable_ = 0;
}

void World::placeBall(float x, float y, float vx, float vy) {
    balls_.clear();
    Ball b;
    b.id = nextId_++;
    b.x = x;
    b.y = y;
    b.vx = vx;
    b.vy = vy;
    balls_.push_back(b);
}

void World::forceClear() {
    for (int r = 0; r < kRows; ++r)
        for (int c = 0; c < kCols; ++c)
            if (brick(c, r).kind != BrickKind::Steel) setBrick(c, r, Brick{});
}

}  // namespace shatter
