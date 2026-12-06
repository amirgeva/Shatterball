#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "core/levels.h"
#include "core/rng.h"

// The game rules: bricks, balls, the paddle, falling power-ups, lives and
// score. It runs in fixed ticks with its own seeded random generator and
// does not use SDL, so the tests can play whole levels headlessly.
namespace shatter {

// Field geometry in field pixels: (0, 0) is the top-left corner inside the
// walls and y grows downwards. Balls that fall past kFieldH are lost.
constexpr float kBrickW = 32.f;
constexpr float kBrickH = 12.f;
constexpr float kFieldW = kCols * kBrickW;  // 416
constexpr float kFieldH = 344.f;
constexpr float kPaddleY = 318.f;  // top edge of the paddle
constexpr float kPaddleH = 8.f;
constexpr float kBallR = 3.f;
constexpr float kCapsuleW = 21.f;
constexpr float kCapsuleH = 11.f;
constexpr float kCapsuleFall = 72.f;       // px/s
constexpr float kMaxBounce = 1.0471976f;   // steepest paddle rebound: 60 degrees from vertical
constexpr float kTick = 1.f / 240.f;
constexpr int kMaxBalls = 16;
constexpr int kStartLives = 3;
constexpr int kExtraLifeEvery = 20000;
constexpr float kSlowTime = 15.f;
constexpr float kFastTime = 12.f;
constexpr float kCatchTime = 20.f;
constexpr float kCatchHold = 3.f;  // a caught ball launches itself after this long
constexpr float kServeHold = 8.f;  // ... and so does a new ball waiting on the paddle
constexpr int kMinSize = -1;       // paddle sizes: -1 narrow, 0 normal, 1 and 2 wide
constexpr int kMaxSize = 2;

// Brick colour codes used in events: glass colours, then these two.
constexpr int kSilverColor = kColorCount;
constexpr int kSteelColor = kColorCount + 1;

float paddleWidth(int size);
int glassPoints(int color);

enum class BrickKind : uint8_t { None, Glass, Silver, Steel };

struct Brick {
    BrickKind kind = BrickKind::None;
    uint8_t color = 0;    // Glass: palette index
    uint8_t hits = 0;     // Silver: hits left
    uint8_t maxHits = 0;  // Silver: hits it started with
    float flash = 0.f;    // hit flash, fades from 1 to 0
};

enum class Power : uint8_t { Wide, Narrow, Triple, Slow, Fast, Catch, Count };
constexpr int kPowerCount = int(Power::Count);
const char* powerName(Power p);         // "WIDE", "NARROW", ...
const char* powerDescription(Power p);  // "WIDER PADDLE", ...
char powerLetter(Power p);              // the letter on the capsule
bool powerIsGood(Power p);

struct Ball {
    int id = 0;
    float x = 0.f, y = 0.f;    // centre
    float vx = 0.f, vy = 0.f;  // velocity, px/s
    bool held = false;         // resting on the paddle
    bool serve = false;        // held because a new life or level started (not caught)
    float holdX = 0.f;         // offset from the paddle centre while held
    float holdT = 0.f;         // seconds held
};

struct Capsule {
    int id = 0;
    Power kind = Power::Wide;
    float x = 0.f, y = 0.f;  // centre
    float t = 0.f;           // age in seconds
};

enum class Phase {
    Play,      // normal play (a ball may be waiting on the paddle)
    Lost,      // the last ball fell; the paddle has blown up
    Clear,     // every breakable brick is gone; the next level follows
    GameOver,  // no lives left
    Victory,   // the last level was cleared
};

enum class Ev {
    Launch,       // a held ball left the paddle
    Paddle,       // ball bounced off the paddle (a = hit offset * 100)
    Wall,         // ball bounced off a wall
    BrickHit,     // silver brick dented (a = colour code, b = combo)
    BrickBreak,   // brick destroyed (a = colour code, b = combo)
    SteelHit,     // ball bounced off steel
    Caught,       // catch power held the ball
    CapsuleDrop,  // a = power
    CapsuleGet,   // a = power
    CapsuleMiss,  // a = power
    BallLost,
    LifeLost,
    ExtraLife,
    LevelStart,   // a = level index
    LevelClear,   // a = bonus points
    GameOver,
    Victory,
};

struct Event {
    Ev type;
    float x, y;  // field position
    int a, b;
};

class World {
public:
    explicit World(uint64_t seed = 1);

    void newGame(int startLevel);
    void loadLevel(int index);

    // Input.
    void setPaddleTarget(float x);  // desired paddle centre; the paddle stays inside the walls
    void launch();                  // release every ball held on the paddle

    // Advances the simulation by dt seconds in whole ticks; leftover time is carried over.
    void update(float dt);
    void tick();

    // State.
    Phase phase() const { return phase_; }
    float phaseTime() const { return phaseT_; }
    int level() const { return level_; }
    float levelTime() const { return levelT_; }
    int score() const { return score_; }
    int lives() const { return lives_; }
    int bricksLeft() const { return breakable_; }
    const Brick& brick(int c, int r) const { return bricks_[size_t(r * kCols + c)]; }
    const std::vector<Ball>& balls() const { return balls_; }
    const std::vector<Capsule>& capsules() const { return capsules_; }
    float paddleX() const { return paddleX_; }
    float paddleW() const { return paddleW_; }
    int paddleSize() const { return size_; }
    float slowTime() const { return slowT_; }
    float fastTime() const { return fastT_; }
    float catchTime() const { return catchT_; }
    float ballSpeed() const { return speed_; }
    float baseSpeed() const;  // this level's speed before the ramp and power-ups
    std::vector<Event> takeEvents();

    // For tests, screenshots and the demo.
    void applyPower(Power p);
    void spawnCapsule(Power p, float x, float y);
    void setLives(int lives) { lives_ = lives; }
    void setBrick(int c, int r, const Brick& b);
    void clearBricks();
    void placeBall(float x, float y, float vx, float vy);  // replaces all balls with one free ball
    void dropAllBalls() { balls_.clear(); }
    void forceClear();

private:
    void emit(Ev type, float x = 0.f, float y = 0.f, int a = 0, int b = 0);
    void resetLife();
    void endPowers();
    void loseLife();
    void clearLevel();
    void movePaddle(float dt);
    void moveBalls(float dt);
    void moveCapsules(float dt);
    void collideWalls(Ball& b);
    void collideBricks(Ball& b);
    void collidePaddle(Ball& b);
    void hitBrick(int c, int r);
    void afterBounce(Ball& b);
    void rebound(Ball& b, float offset);
    void release(Ball& b);
    void split();
    void maybeDrop(float x, float y);
    void addScore(int points);
    float targetSpeed() const;
    bool solid(int c, int r) const;
    Brick& brickAt(int c, int r) { return bricks_[size_t(r * kCols + c)]; }

    Rng rng_;
    std::array<Brick, kCols * kRows> bricks_{};
    std::vector<Ball> balls_;
    std::vector<Capsule> capsules_;
    std::vector<Event> events_;

    Phase phase_ = Phase::Play;
    float phaseT_ = 0.f;
    float levelT_ = 0.f;
    float lifeT_ = 0.f;  // seconds since the current ball was served (drives the speed ramp)
    float acc_ = 0.f;
    int level_ = 0;
    int score_ = 0;
    int lives_ = kStartLives;
    int nextExtra_ = kExtraLifeEvery;
    int breakable_ = 0;

    float paddleX_ = kFieldW * 0.5f;
    float target_ = kFieldW * 0.5f;
    float paddleW_ = 52.f;
    int size_ = 0;
    float speed_ = 200.f;
    float slowT_ = 0.f, fastT_ = 0.f, catchT_ = 0.f;

    int combo_ = 0;              // bricks hit since the ball last touched the paddle
    int sinceDrop_ = 0;          // bricks broken since the last capsule
    float sinceProgress_ = 0.f;  // seconds since a paddle touch or a broken brick
    int nextId_ = 1;
};

}  // namespace shatter
