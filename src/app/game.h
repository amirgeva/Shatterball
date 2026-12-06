#pragma once

#include <SDL.h>

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "app/audio.h"
#include "app/save.h"
#include "core/autopilot.h"
#include "core/world.h"

namespace shatter {

class Canvas;

// The game draws a fixed 640 x 360 screen and scales it up to the window.
constexpr int kScreenW = 640;
constexpr int kScreenH = 360;
constexpr int kFieldX = 112;  // screen position of the field's top-left corner
constexpr int kFieldY = 16;

struct Options {
    int scale = 0;               // window size as a multiple of 640 x 360 (0 = as large as fits)
    std::string screenshot;      // render one frame to this .bmp and exit
    std::string scene = "play";  // menu | play | powers | pause | clear | over | victory
    int level = 1;               // screenshot: level to play (1-based)
    float seconds = -1.f;        // screenshot: seconds of autopilot play first (-1 = per scene)
    uint64_t seed = 0;           // 0 = random (screenshots default to 1)
    int shotScale = 2;           // screenshot: pixel scale of the saved image
};

class Game {
public:
    ~Game();
    int run(const Options& opt);

private:
    enum class Scene { Menu, Play };
    enum class Item { Play, Level, Mouse, Sound, Screen, Quit, Count };

    struct Shard {
        float x, y, vx, vy, rot, spin, size, life, maxLife;
        SDL_Color color;
    };
    struct Spark {
        float x, y, vx, vy, life, maxLife, size;
        SDL_Color color;
    };
    struct Floater {
        float x, y, t;
        std::string text;
        SDL_Color color;
    };
    struct Trail {
        int id = 0;
        int count = 0;
        std::array<SDL_FPoint, 6> pts{};
        bool seen = false;
    };

    bool init(const Options& opt);
    void shutdown();
    int runScreenshot(const Options& opt);

    // Assets.
    void createAssets();
    void destroyAssets();
    SDL_Texture* makeTexture(const Canvas& c);
    void ensureBackdrop(int theme);
    void setWindowIcon();

    // Flow and input.
    void startGame(uint64_t seed);
    void goToMenu();
    void newDemo(uint64_t seed);
    void handleEvent(const SDL_Event& e);
    void onKey(SDL_Keycode key, bool repeat);
    void onMouseDown(const SDL_MouseButtonEvent& b);
    void onMouseMove(const SDL_MouseMotionEvent& m);
    void menuKey(SDL_Keycode key);
    void pauseKey(SDL_Keycode key);
    void activate(Item item, int dir);
    void setPaused(bool paused);
    void updateMouseMode();
    void toggleFullscreen();
    void toggleMute();
    void finishGame();
    void persist();
    bool inPlay() const;  // a game is on, not paused and not over

    // Simulation and effects.
    void update(float dt);
    void consumeEvents(World& w, bool live);
    void updateEffects(const World* w, float dt);
    void clearEffects();
    void shatter(float x, float y, SDL_Color c, int count, float power);
    void sparks(float x, float y, SDL_Color c, int count, float speed);
    void floatText(float x, float y, const std::string& s, SDL_Color c);
    float frand();
    float frand(float lo, float hi) { return lo + (hi - lo) * frand(); }

    // Rendering, in screen pixels.
    void renderFrame();
    void present();
    void renderWorld(const World& w);
    void renderEffects();
    void renderHud(const World* w);
    void renderPowers(const World* w);
    void renderBanner(const World& w);
    void renderMenu();
    void renderPause();
    void drawPaddle(float x, float y, float w, Uint8 alpha);
    void drawCapsule(int power, float x, float y, float phase, Uint8 alpha);
    void drawPanel(int x, int y, int w, int h);
    void dimField(Uint8 alpha);

    // Text.
    int textWidth(const std::string& s, int scale) const;
    void drawText(const std::string& s, int x, int y, int scale, SDL_Color color, int align = -1, bool shadow = true);
    void drawTextRaw(const std::string& s, int x, int y, int scale, SDL_Color color);
    void fillRect(float x, float y, float w, float h, SDL_Color c);

    // Window mapping and layout.
    SDL_Rect screenRect() const;  // where the 640 x 360 image lands, in renderer output pixels
    bool toScreen(int wx, int wy, float& sx, float& sy) const;
    float mouseGain() const;  // screen pixels per relative mouse unit
    SDL_Rect itemRect(int index) const;
    SDL_Rect pauseRect(int index) const;
    std::string itemText(Item item) const;

    SDL_Window* window_ = nullptr;
    SDL_Renderer* renderer_ = nullptr;
    bool sdlReady_ = false;
    bool running_ = true;
    bool vsync_ = false;
    bool persist_ = true;
    bool focused_ = true;
    bool captured_ = false;  // the mouse is set up for steering
    bool relative_ = false;  // ... using SDL's relative mode
    float time_ = 0.f;
    uint32_t rngState_ = 0x9E3779B9u;

    Audio audio_;
    Settings settings_;
    Scene scene_ = Scene::Menu;
    std::unique_ptr<World> world_;  // the player's game
    std::unique_ptr<World> demo_;   // the autopilot game behind the menu
    Autopilot demoPilot_;
    float paddleGoal_ = kFieldW * 0.5f;
    bool paused_ = false;
    int pauseSel_ = 0;
    int menuSel_ = 0;
    bool showTitle_ = false;  // level title over the field until the first launch
    bool newHigh_ = false;
    bool finished_ = false;   // game over or victory recorded
    float wallSoundT_ = 0.f;

    // Textures.
    SDL_Texture* screen_ = nullptr;  // the 640 x 360 render target
    SDL_Texture* font_ = nullptr;
    SDL_Texture* chrome_ = nullptr;
    SDL_Texture* backdrop_ = nullptr;
    int backdropTheme_ = -1;
    SDL_Texture* glass_[kColorCount] = {};
    SDL_Texture* silver_[3] = {};
    SDL_Texture* steel_ = nullptr;
    SDL_Texture* mask_ = nullptr;
    SDL_Texture* paddle_ = nullptr;
    SDL_Texture* lifeIcon_ = nullptr;
    SDL_Texture* ball_ = nullptr;
    SDL_Texture* glow_ = nullptr;
    SDL_Texture* panel_ = nullptr;
    SDL_Texture* logo_ = nullptr;
    SDL_Texture* smallLogo_ = nullptr;
    static constexpr int kCapsuleFrames = 8;
    SDL_Texture* capsule_[kPowerCount][kCapsuleFrames] = {};

    // Effects, in field coordinates.
    std::vector<Shard> shards_;
    std::vector<Spark> sparks_;
    std::vector<Floater> floaters_;
    std::vector<Trail> trails_;
    float shake_ = 0.f;
    float shakeX_ = 0.f, shakeY_ = 0.f;
};

}  // namespace shatter
