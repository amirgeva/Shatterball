// Headless checks of the levels, ball physics, power-ups and game flow.
//
// Usage: shatter_tests

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#include "core/autopilot.h"
#include "core/levels.h"
#include "core/world.h"

using namespace shatter;

namespace {

int g_failures = 0;

#define CHECK(cond, ...)                                                   \
    do {                                                                   \
        if (!(cond)) {                                                     \
            ++g_failures;                                                  \
            std::printf("  FAIL %s:%d: %s  ", __FILE__, __LINE__, #cond); \
            std::printf(__VA_ARGS__);                                      \
            std::printf("\n");                                             \
        }                                                                  \
    } while (0)

bool near(float a, float b, float tol) { return std::fabs(a - b) <= tol; }

void run(World& w, float seconds) {
    const int ticks = int(std::lround(seconds / kTick));
    for (int i = 0; i < ticks; ++i) w.tick();
}

// Runs with the paddle kept under the first free ball, so it is never lost.
void runTracking(World& w, float seconds) {
    const int ticks = int(std::lround(seconds / kTick));
    for (int i = 0; i < ticks; ++i) {
        for (const Ball& b : w.balls())
            if (!b.held) {
                w.setPaddleTarget(b.x);
                break;
            }
        w.tick();
    }
}

const Brick kGlass{BrickKind::Glass, 8, 0, 0, 0.f};
const Brick kSteel{BrickKind::Steel, 0, 0, 0, 0.f};

// An unreachable glass brick in the top-left corner, walled in by steel, so
// the level never ends.
void keepAlive(World& w) {
    w.setBrick(0, 0, kGlass);
    w.setBrick(1, 0, kSteel);
    w.setBrick(0, 1, kSteel);
    w.setBrick(1, 1, kSteel);
}

int countEvents(const std::vector<Event>& ev, Ev type) {
    int n = 0;
    for (const Event& e : ev) n += e.type == type;
    return n;
}

// Every ball is inside the field and its centre is not inside any brick.
bool ballsValid(const World& w, const char* where) {
    for (const Ball& b : w.balls()) {
        if (!std::isfinite(b.x) || !std::isfinite(b.y) || !std::isfinite(b.vx) || !std::isfinite(b.vy)) {
            std::printf("    %s: ball %d is not finite\n", where, b.id);
            return false;
        }
        if (b.x < kBallR - 0.01f || b.x > kFieldW - kBallR + 0.01f || b.y < kBallR - 0.01f) {
            std::printf("    %s: ball %d outside the field at (%.2f, %.2f)\n", where, b.id, b.x, b.y);
            return false;
        }
        const int c = int(std::floor(b.x / kBrickW)), r = int(std::floor(b.y / kBrickH));
        if (c >= 0 && c < kCols && r >= 0 && r < kRows && w.brick(c, r).kind != BrickKind::None) {
            std::printf("    %s: ball %d centre (%.2f, %.2f) inside brick %d,%d\n", where, b.id, b.x, b.y, c, r);
            return false;
        }
    }
    return true;
}

void testLevels() {
    std::printf("level layouts\n");
    CHECK(levelCount() >= 10, "only %d levels", levelCount());
    for (int i = 0; i < levelCount(); ++i) {
        const LevelDef& d = levelDef(i);
        CHECK(d.name && std::strlen(d.name) <= 16, "level %d name", i + 1);
        int breakable = 0, lastRow = -1;
        for (int r = 0; r < kRows && d.rows[r]; ++r) {
            CHECK(std::strlen(d.rows[r]) == size_t(kCols), "level %d row %d has %d columns", i + 1, r,
                  int(std::strlen(d.rows[r])));
            for (int c = 0; d.rows[r][c]; ++c) {
                const char ch = d.rows[r][c];
                const bool known = ch == '.' || ch == 'S' || ch == '#' || glassIndex(ch) >= 0;
                CHECK(known, "level %d row %d: unknown brick code '%c'", i + 1, r, ch);
                if (ch == 'S' || glassIndex(ch) >= 0) ++breakable;
                if (ch != '.') lastRow = r;
            }
        }
        CHECK(breakable > 0, "level %d has nothing to break", i + 1);
        CHECK(float(lastRow + 1) * kBrickH < kPaddleY - 100.f, "level %d reaches too far down", i + 1);
        World w(1);
        w.loadLevel(i);
        CHECK(w.bricksLeft() == breakable, "level %d: world counts %d breakable, layout has %d", i + 1, w.bricksLeft(),
              breakable);
    }
}

// A served ball goes up, comes back and bounces off the paddle; its speed holds.
void testServeAndBounce() {
    std::printf("serve and paddle bounce\n");
    World w(3);
    w.newGame(0);
    w.clearBricks();
    keepAlive(w);
    CHECK(w.balls().size() == 1 && w.balls()[0].held, "a new life starts with a ball on the paddle");
    run(w, 0.5f);
    CHECK(w.balls()[0].held, "the ball waits for a click");
    w.launch();
    w.tick();
    CHECK(!w.balls()[0].held && w.balls()[0].vy < 0.f, "launch sends the ball up");
    bool ok = true;
    int paddleHits = 0;
    for (int i = 0; i < int(20.f / kTick) && ok; ++i) {
        if (!w.balls().empty()) w.setPaddleTarget(w.balls()[0].x);
        w.tick();
        for (const Event& e : w.takeEvents()) paddleHits += e.type == Ev::Paddle;
        ok = ballsValid(w, "bounce");
    }
    CHECK(ok, "ball left the field");
    CHECK(paddleHits >= 5, "only %d paddle bounces in 20 s", paddleHits);
    CHECK(w.lives() == kStartLives, "a perfectly tracked ball must not be lost");
    CHECK(!w.balls().empty() && near(std::hypot(w.balls()[0].vx, w.balls()[0].vy), w.ballSpeed(), 0.5f),
          "ball speed drifted");
}

// Fast balls fired at every angle into the full first level never end up
// inside a brick, and break bricks as they go.
void testNoTunnelling() {
    std::printf("collision: no tunnelling at high speed\n");
    int broken = 0;
    bool ok = true;
    for (int i = 0; i < 48 && ok; ++i) {
        World w(100 + uint64_t(i));
        w.newGame(0);
        w.applyPower(Power::Fast);
        run(w, 1.f);  // let the speed rise
        const float a = -1.2f + 2.4f * float(i) / 47.f;
        w.placeBall(30.f + 7.4f * float(i), 250.f, std::sin(a) * w.ballSpeed(), -std::cos(a) * w.ballSpeed());
        for (int t = 0; t < int(4.f / kTick) && ok; ++t) {
            if (!w.balls().empty()) w.setPaddleTarget(w.balls()[0].x);
            w.tick();
            ok = ballsValid(w, "tunnel");
        }
        broken += countEvents(w.takeEvents(), Ev::BrickBreak);
    }
    CHECK(ok, "a ball got inside a brick");
    CHECK(broken > 100, "only %d bricks broken", broken);
}

// A ball in a low steel corridor with one gap keeps bouncing without getting into the steel.
void testSteelCorridor() {
    std::printf("collision: steel corridor\n");
    World w(5);
    w.newGame(0);
    w.clearBricks();
    keepAlive(w);
    for (int c = 2; c < kCols; ++c) w.setBrick(c, 4, kSteel);
    for (int c = 0; c < kCols; ++c)
        if (c != 6) w.setBrick(c, 8, kSteel);
    w.placeBall(100.f, 78.f, 220.f, -120.f);
    bool ok = true;
    int steelHits = 0;
    for (int t = 0; t < int(15.f / kTick) && ok; ++t) {
        if (!w.balls().empty()) w.setPaddleTarget(w.balls()[0].x);
        w.tick();
        steelHits += countEvents(w.takeEvents(), Ev::SteelHit);
        ok = ballsValid(w, "steel");
    }
    CHECK(ok, "ball got into steel");
    CHECK(steelHits > 10, "only %d steel bounces", steelHits);
}

void testPowers() {
    std::printf("power-ups\n");
    {  // Wide and Narrow step the paddle size and animate the width.
        World w(7);
        w.newGame(0);
        CHECK(near(w.paddleW(), paddleWidth(0), 0.01f), "starting width %.1f", w.paddleW());
        w.applyPower(Power::Wide);
        run(w, 1.f);
        CHECK(w.paddleSize() == 1 && near(w.paddleW(), paddleWidth(1), 0.01f), "wide: %.1f", w.paddleW());
        w.applyPower(Power::Wide);
        w.applyPower(Power::Wide);
        run(w, 1.f);
        CHECK(w.paddleSize() == kMaxSize && near(w.paddleW(), paddleWidth(kMaxSize), 0.01f), "widest: %.1f",
              w.paddleW());
        for (int i = 0; i < 5; ++i) w.applyPower(Power::Narrow);
        run(w, 1.f);
        CHECK(w.paddleSize() == kMinSize && near(w.paddleW(), paddleWidth(kMinSize), 0.01f), "narrowest: %.1f",
              w.paddleW());
        CHECK(paddleWidth(kMinSize) < paddleWidth(0) && paddleWidth(0) < paddleWidth(kMaxSize), "size order");
    }
    {  // Triple: a free ball becomes three with the same speed and different directions.
        World w(8);
        w.newGame(0);
        w.placeBall(200.f, 250.f, 60.f, -190.f);
        w.applyPower(Power::Triple);
        CHECK(w.balls().size() == 3, "triple made %d balls", int(w.balls().size()));
        bool distinct = true;
        for (size_t i = 0; i < w.balls().size(); ++i)
            for (size_t j = i + 1; j < w.balls().size(); ++j)
                distinct = distinct && std::fabs(w.balls()[i].vx - w.balls()[j].vx) > 1.f;
        CHECK(distinct, "split balls share a direction");
        w.applyPower(Power::Triple);
        CHECK(w.balls().size() == 9, "second triple made %d balls", int(w.balls().size()));
        for (int i = 0; i < 3; ++i) w.applyPower(Power::Triple);
        CHECK(int(w.balls().size()) == kMaxBalls, "ball cap: %d", int(w.balls().size()));
    }
    {  // Triple while the ball waits on the paddle: it stays, two go up.
        World w(9);
        w.newGame(0);
        w.applyPower(Power::Triple);
        int held = 0, rising = 0;
        for (const Ball& b : w.balls()) held += b.held, rising += !b.held && b.vy < 0.f;
        CHECK(held == 1 && rising == 2, "held %d rising %d", held, rising);
    }
    {  // Slow and Fast scale the ball speed and cancel each other.
        World w(10);
        w.newGame(0);
        w.clearBricks();
        keepAlive(w);
        w.placeBall(200.f, 250.f, 0.f, -200.f);
        runTracking(w, 0.2f);
        const float normal = w.ballSpeed();
        w.applyPower(Power::Slow);
        runTracking(w, 2.f);
        CHECK(w.ballSpeed() < normal * 0.7f, "slow: %.0f vs %.0f", w.ballSpeed(), normal);
        w.applyPower(Power::Fast);
        CHECK(w.slowTime() == 0.f && w.fastTime() > 0.f, "fast must cancel slow");
        runTracking(w, 2.f);
        CHECK(w.ballSpeed() > normal * 1.3f, "fast: %.0f vs %.0f", w.ballSpeed(), normal);
        runTracking(w, kFastTime);
        CHECK(w.fastTime() == 0.f && w.ballSpeed() < normal * 1.15f, "fast should wear off: %.0f", w.ballSpeed());
    }
    {  // Catch holds a ball that lands on the paddle until launched (or for kCatchHold seconds).
        World w(11);
        w.newGame(0);
        w.applyPower(Power::Catch);
        w.setPaddleTarget(150.f);
        w.placeBall(160.f, 250.f, 0.f, 200.f);
        bool caught = false;
        for (int t = 0; t < int(2.f / kTick) && !caught; ++t) {
            w.tick();
            caught = countEvents(w.takeEvents(), Ev::Caught) > 0;
        }
        CHECK(caught && w.balls()[0].held, "catch did not hold the ball");
        const float offset = w.balls()[0].x - w.paddleX();
        w.setPaddleTarget(250.f);
        run(w, 0.5f);
        CHECK(w.balls()[0].held && near(w.balls()[0].x - w.paddleX(), offset, 0.01f), "held ball rides the paddle");
        w.launch();
        w.tick();
        CHECK(!w.balls()[0].held && w.balls()[0].vy < 0.f, "launch releases a caught ball");
        // Auto release.
        w.placeBall(w.paddleX(), 250.f, 0.f, 200.f);
        run(w, 1.f);
        CHECK(w.balls()[0].held, "caught again");
        run(w, kCatchHold + 0.1f);
        CHECK(!w.balls()[0].held, "caught ball should launch itself");
    }
    {  // Capsules fall onto the paddle and apply their power; missed ones vanish.
        World w(12);
        w.newGame(0);
        w.setPaddleTarget(200.f);
        run(w, 0.1f);
        w.spawnCapsule(Power::Wide, 200.f, kPaddleY - 60.f);
        w.spawnCapsule(Power::Fast, 40.f, kPaddleY - 60.f);
        run(w, 2.f);
        const std::vector<Event> ev = w.takeEvents();
        CHECK(countEvents(ev, Ev::CapsuleGet) == 1 && w.paddleSize() == 1, "capsule not collected");
        CHECK(countEvents(ev, Ev::CapsuleMiss) == 1 && w.fastTime() == 0.f, "far capsule should miss");
        CHECK(w.capsules().empty(), "capsules left over");
        CHECK(w.score() == 100, "capsule points: %d", w.score());
    }
    for (int p = 0; p < kPowerCount; ++p) {
        CHECK(std::strlen(powerName(Power(p))) <= 6 && std::strlen(powerDescription(Power(p))) <= 13,
              "power %d text too long for the HUD", p);
    }
}

void testLivesAndLevels() {
    std::printf("lives, level progression, game over\n");
    World w(13);
    w.newGame(0);
    w.applyPower(Power::Wide);
    w.dropAllBalls();
    w.tick();
    CHECK(w.phase() == Phase::Lost && w.lives() == kStartLives - 1, "losing the ball costs a life");
    run(w, 2.f);
    CHECK(w.phase() == Phase::Play && w.balls().size() == 1 && w.balls()[0].held, "respawn with a held ball");
    CHECK(w.paddleSize() == 0, "power-ups end with the life");

    w.forceClear();
    w.tick();
    CHECK(w.phase() == Phase::Clear, "no bricks left: level clear");
    const int score = w.score();
    w.takeEvents();
    run(w, 3.f);
    CHECK(w.phase() == Phase::Play && w.level() == 1, "next level loads (level %d)", w.level());
    CHECK(countEvents(w.takeEvents(), Ev::LevelStart) == 1, "LevelStart event");
    CHECK(score >= 2000, "clear bonus");

    w.loadLevel(levelCount() - 1);
    w.forceClear();
    run(w, 3.f);
    CHECK(w.phase() == Phase::Victory, "clearing the last level wins");

    World g(14);
    g.newGame(0);
    for (int i = 0; i < kStartLives; ++i) {
        g.dropAllBalls();
        run(g, 2.f);
    }
    CHECK(g.phase() == Phase::GameOver && g.lives() == 0, "game over after %d lives", kStartLives);

    World x(15);
    x.newGame(0);
    x.clearBricks();
    keepAlive(x);
    const int before = x.lives();
    // 20000 points from capsules alone, before the waiting ball launches itself.
    for (int i = 0; i < kExtraLifeEvery / 100; ++i) {
        x.spawnCapsule(Power::Slow, x.paddleX(), kPaddleY - 2.f);
        run(x, 0.02f);
    }
    CHECK(x.score() >= kExtraLifeEvery && x.lives() == before + 1, "extra life at %d points (score %d, lives %d)",
          kExtraLifeEvery, x.score(), x.lives());
}

// The autopilot can finish every level, which proves no brick is unreachable
// and nothing gets stuck. Also checks the ball never leaves the field.
void testAutopilotClearsLevels() {
    std::printf("autopilot clears every level\n");
    for (int i = 0; i < levelCount(); ++i) {
        World w(1000 + uint64_t(i));
        Autopilot ap(77 + uint64_t(i), 1400.f);
        w.newGame(i);
        int lost = 0, drops = 0, breaks = 0;
        bool ok = true;
        float t = 0.f;
        const float limit = 900.f;
        while (t < limit && w.phase() != Phase::Clear && ok) {
            w.setLives(9);
            ap.drive(w, kTick);
            w.tick();
            t += kTick;
            for (const Event& e : w.takeEvents()) {
                lost += e.type == Ev::LifeLost;
                drops += e.type == Ev::CapsuleDrop;
                breaks += e.type == Ev::BrickBreak;
            }
            ok = ballsValid(w, levelDef(i).name);
        }
        std::printf("  %2d %-12s %s in %5.1f s, %2d lives lost, %3d bricks, %2d capsules\n", i + 1, levelDef(i).name,
                    w.phase() == Phase::Clear ? "cleared" : "NOT cleared", t, lost, breaks, drops);
        CHECK(ok, "invalid ball state on level %d", i + 1);
        CHECK(w.phase() == Phase::Clear, "level %d not cleared in %.0f s", i + 1, limit);
        CHECK(drops >= breaks / 12, "level %d: only %d capsules for %d bricks", i + 1, drops, breaks);
    }
}

void testDeterminism() {
    std::printf("determinism\n");
    auto play = [](uint64_t seed) {
        World w(seed);
        Autopilot ap(seed);
        w.newGame(2);
        for (int i = 0; i < int(60.f / kTick); ++i) {
            ap.drive(w, kTick);
            w.tick();
        }
        return std::make_pair(w.score(), w.bricksLeft());
    };
    CHECK(play(42) == play(42), "same seed, different game");
}

}  // namespace

int main() {
    const auto start = std::chrono::steady_clock::now();
    testLevels();
    testServeAndBounce();
    testNoTunnelling();
    testSteelCorridor();
    testPowers();
    testLivesAndLevels();
    testAutopilotClearsLevels();
    testDeterminism();
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    if (g_failures) {
        std::printf("%d check(s) failed (%.1f s)\n", g_failures, secs);
        return 1;
    }
    std::printf("all tests passed (%.1f s)\n", secs);
    return 0;
}
