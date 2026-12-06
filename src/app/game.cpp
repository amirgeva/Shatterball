#include "app/game.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "gfx/art.h"
#include "gfx/canvas.h"
#include "gfx/font.h"

#ifndef SHATTER_VERSION
#define SHATTER_VERSION "DEV"
#endif

namespace shatter {
namespace {

constexpr float kPi = 3.14159265f;
constexpr int kLogoCell = 5;       // menu logo: screen pixels per font pixel
constexpr int kSmallLogoCell = 2;  // side panel logo
constexpr int kLeftX = 53;         // centre of the left panel
constexpr int kRightX = 546;       // left edge of the right panel's content

SDL_Color rgba(Uint8 r, Uint8 g, Uint8 b, Uint8 a = 255) { return SDL_Color{r, g, b, a}; }

SDL_Color toColor(RGBA c) {
    return rgba(Uint8(std::lround(clamp01(c.r) * 255.f)), Uint8(std::lround(clamp01(c.g) * 255.f)),
                Uint8(std::lround(clamp01(c.b) * 255.f)), Uint8(std::lround(clamp01(c.a) * 255.f)));
}

SDL_Color withAlpha(SDL_Color c, float a) {
    c.a = Uint8(std::lround(clamp01(a) * float(c.a)));
    return c;
}

const SDL_Color kLabel = rgba(118, 132, 172);
const SDL_Color kValue = rgba(240, 244, 255);
const SDL_Color kAccent = rgba(255, 214, 90);
const SDL_Color kDim = rgba(84, 94, 128);

SDL_Color brickColor(int code) {
    if (code >= 0 && code < kColorCount) return toColor(art::glassColor(code));
    if (code == kSilverColor) return toColor(art::silverColor());
    return rgba(110, 120, 134);
}

bool isConfirm(SDL_Keycode k) { return k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE; }

uint64_t freshSeed() {
    return (uint64_t(SDL_GetPerformanceCounter()) * 0x9E3779B97F4A7C15ull) ^ (uint64_t(SDL_GetTicks()) << 32);
}

std::string padded(int value, int digits) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%0*d", digits, std::max(0, value));
    return buf;
}

bool inside(const SDL_Rect& r, float x, float y) {
    return x >= float(r.x) && x < float(r.x + r.w) && y >= float(r.y) && y < float(r.y + r.h);
}

}  // namespace

Game::~Game() { shutdown(); }

// ---------------------------------------------------------------- lifecycle

int Game::run(const Options& opt) {
    if (!init(opt)) {
        shutdown();
        return 1;
    }
    if (!opt.screenshot.empty()) {
        const int rc = runScreenshot(opt);
        shutdown();
        return rc;
    }
    const double freq = double(SDL_GetPerformanceFrequency());
    Uint64 last = SDL_GetPerformanceCounter();
    while (running_) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) handleEvent(e);
        const Uint64 now = SDL_GetPerformanceCounter();
        const float dt = std::min(0.05f, float(double(now - last) / freq));
        last = now;
        update(dt);
        renderFrame();
        present();
        if (!vsync_) {
            const double spent = double(SDL_GetPerformanceCounter() - now) / freq;
            if (spent < 1.0 / 120.0) SDL_Delay(Uint32((1.0 / 120.0 - spent) * 1000.0));
        }
    }
    if (world_ && !finished_) finishGame();
    persist();
    shutdown();
    return 0;
}

bool Game::init(const Options& opt) {
    const bool offscreen = !opt.screenshot.empty();
    persist_ = !offscreen;
    // Window sizes in real pixels, so the 640 x 360 screen scales by whole steps.
    SDL_SetHint("SDL_WINDOWS_DPI_AWARENESS", "permonitorv2");
    // Relative mouse motion follows the desktop pointer speed.
    SDL_SetHint("SDL_MOUSE_RELATIVE_SYSTEM_SCALE", "1");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) != 0) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "SDL_Init failed: %s", SDL_GetError());
        return false;
    }
    sdlReady_ = true;
    settings_ = offscreen ? Settings{} : loadSettings();

    int scale = opt.scale;
    if (scale <= 0) {
        SDL_Rect usable{0, 0, 1280, 720};
        SDL_GetDisplayUsableBounds(0, &usable);
        scale = std::min((usable.w - 32) / kScreenW, (usable.h - 64) / kScreenH);
    }
    scale = std::clamp(scale, 1, 8);
    Uint32 flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI;
    if (offscreen) flags |= SDL_WINDOW_HIDDEN;
    else if (settings_.fullscreen) flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
    window_ = SDL_CreateWindow("Shatterball", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, kScreenW * scale,
                               kScreenH * scale, flags);
    if (!window_) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Could not create window: %s", SDL_GetError());
        return false;
    }
    SDL_SetWindowMinimumSize(window_, kScreenW, kScreenH);

    renderer_ = SDL_CreateRenderer(window_, -1,
                                   SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC | SDL_RENDERER_TARGETTEXTURE);
    if (!renderer_) renderer_ = SDL_CreateRenderer(window_, -1, SDL_RENDERER_SOFTWARE | SDL_RENDERER_TARGETTEXTURE);
    if (!renderer_) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Could not create renderer: %s", SDL_GetError());
        return false;
    }
    SDL_RendererInfo info;
    if (SDL_GetRendererInfo(renderer_, &info) == 0) vsync_ = (info.flags & SDL_RENDERER_PRESENTVSYNC) != 0;
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);

    setWindowIcon();
    createAssets();
    if (!screen_) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Render target unavailable: %s", SDL_GetError());
        return false;
    }
    if (!offscreen) audio_.init();
    audio_.setMuted(settings_.muted);

    newDemo(opt.seed ? opt.seed : freshSeed());
    scene_ = Scene::Menu;
    return true;
}

void Game::shutdown() {
    audio_.shutdown();
    destroyAssets();
    if (renderer_) SDL_DestroyRenderer(renderer_);
    renderer_ = nullptr;
    if (window_) SDL_DestroyWindow(window_);
    window_ = nullptr;
    if (sdlReady_) SDL_Quit();
    sdlReady_ = false;
}

void Game::persist() {
    if (persist_) storeSettings(settings_);
}

// Plays offscreen with the autopilot up to the requested moment and saves one
// frame as a .bmp. Used for README screenshots and as an end-to-end smoke test.
int Game::runScreenshot(const Options& opt) {
    const uint64_t seed = opt.seed ? opt.seed : 1u;
    const float step = 1.f / 60.f;
    const std::string& s = opt.scene;
    if (s == "menu") {
        newDemo(seed);
        const float secs = opt.seconds >= 0.f ? opt.seconds : 8.f;
        for (int i = 0; i < int(secs * 60.f); ++i) update(step);
    } else {
        const int last = levelCount() - 1;
        settings_.bestLevel = last;
        settings_.startLevel = s == "victory" ? last : std::clamp(opt.level - 1, 0, last);
        startGame(seed);
        Autopilot pilot(seed + 1, 900.f);
        auto play = [&](float seconds) {
            for (int i = 0; i < int(seconds * 60.f); ++i) {
                pilot.drive(*world_, step);
                world_->update(step);
                consumeEvents(*world_, false);
                updateEffects(world_.get(), step);
                time_ += step;
            }
        };
        const float secs = opt.seconds >= 0.f ? opt.seconds : (s == "play" || s == "pause" ? 14.f : 8.f);
        play(secs);
        if (s == "powers") {
            world_->applyPower(Power::Wide);
            world_->applyPower(Power::Catch);
            world_->applyPower(Power::Slow);
            world_->applyPower(Power::Triple);
            world_->spawnCapsule(Power::Fast, 90.f, 236.f);
            world_->spawnCapsule(Power::Triple, 300.f, 205.f);
            play(0.7f);
        } else if (s == "clear") {
            world_->forceClear();
            play(0.6f);
        } else if (s == "over") {
            world_->setLives(1);
            world_->dropAllBalls();
            play(3.2f);
        } else if (s == "victory") {
            world_->forceClear();
            play(4.2f);
        }
        if (s == "pause") paused_ = true;
        SDL_Log("screenshot: level %d phase %d score %d", world_->level() + 1, int(world_->phase()), world_->score());
    }
    time_ = 0.25f;  // blinking prompts are visible
    renderFrame();  // leaves screen_ as the render target
    std::vector<uint32_t> px(size_t(kScreenW) * size_t(kScreenH));
    const int read = SDL_RenderReadPixels(renderer_, nullptr, SDL_PIXELFORMAT_ARGB8888, px.data(), kScreenW * 4);
    SDL_SetRenderTarget(renderer_, nullptr);
    if (read != 0) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Could not read pixels: %s", SDL_GetError());
        return 1;
    }
    const int k = std::clamp(opt.shotScale, 1, 8), w = kScreenW * k, h = kScreenH * k;
    std::vector<uint32_t> big(size_t(w) * size_t(h));
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) big[size_t(y) * size_t(w) + size_t(x)] = px[size_t(y / k) * kScreenW + size_t(x / k)];
    SDL_Surface* surf = SDL_CreateRGBSurfaceWithFormatFrom(big.data(), w, h, 32, w * 4, SDL_PIXELFORMAT_ARGB8888);
    const int saved = surf ? SDL_SaveBMP(surf, opt.screenshot.c_str()) : -1;
    if (surf) SDL_FreeSurface(surf);
    if (saved != 0) SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Could not save screenshot: %s", SDL_GetError());
    return saved == 0 ? 0 : 1;
}

// ---------------------------------------------------------------- assets

SDL_Texture* Game::makeTexture(const Canvas& canvas) {
    const std::vector<uint8_t> px = canvas.toRGBA8();
    SDL_Texture* t =
        SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, canvas.width(), canvas.height());
    if (!t) return nullptr;
    SDL_UpdateTexture(t, nullptr, px.data(), canvas.width() * 4);
    SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
    return t;
}

void Game::setWindowIcon() {
    Canvas c(64, 64);
    art::icon(Pen(c), true);
    std::vector<uint8_t> px = c.toRGBA8();
    SDL_Surface* s = SDL_CreateRGBSurfaceWithFormatFrom(px.data(), 64, 64, 32, 64 * 4, SDL_PIXELFORMAT_RGBA32);
    if (s) {
        SDL_SetWindowIcon(window_, s);
        SDL_FreeSurface(s);
    }
}

void Game::createAssets() {
    // Everything is drawn at its final size on the 640 x 360 screen, and the
    // screen is scaled up with nearest-neighbour filtering.
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
    screen_ = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, kScreenW, kScreenH);

    {  // Font atlas: one 6x7 cell per ASCII code, white pixels.
        const int w = 128 * font::kAdvance, h = font::kGlyphH;
        std::vector<uint32_t> px(size_t(w) * size_t(h), 0);
        for (int ch = 0; ch < 128; ++ch) {
            const char* const* rows = font::glyph(char(ch));
            if (!rows) continue;
            for (int y = 0; y < font::kGlyphH; ++y)
                for (int x = 0; x < font::kGlyphW; ++x)
                    if (rows[y][x] == '#') px[size_t(y * w + ch * font::kAdvance + x)] = 0xFFFFFFFFu;
        }
        font_ = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, w, h);
        if (font_) {
            SDL_UpdateTexture(font_, nullptr, px.data(), w * 4);
            SDL_SetTextureBlendMode(font_, SDL_BLENDMODE_BLEND);
        }
    }

    auto bake = [&](int w, int h, auto draw) {
        Canvas c(w, h);
        draw(c);
        return makeTexture(c);
    };
    chrome_ = bake(kScreenW, kScreenH, [](Canvas& c) {
        art::chrome(Pen(c, 0.f, 0.f, 1.f), kFieldX, kFieldY, int(kFieldW), int(kFieldH));
    });
    for (int i = 0; i < kColorCount; ++i)
        glass_[i] = bake(32, 12, [i](Canvas& c) { art::glassBrick(Pen(c, 0.f, 0.f, 1.f), art::glassColor(i)); });
    for (int d = 0; d < 3; ++d) silver_[d] = bake(32, 12, [d](Canvas& c) { art::silverBrick(Pen(c, 0.f, 0.f, 1.f), d); });
    steel_ = bake(32, 12, [](Canvas& c) { art::steelBrick(Pen(c, 0.f, 0.f, 1.f)); });
    mask_ = bake(32, 12, [](Canvas& c) { art::brickMask(Pen(c, 0.f, 0.f, 1.f)); });
    paddle_ = bake(96, 8, [](Canvas& c) { art::paddle(Pen(c, 0.f, 0.f, 1.f), 96.f, 8.f); });
    lifeIcon_ = bake(16, 5, [](Canvas& c) { art::paddle(Pen(c, 0.f, 0.f, 1.f), 16.f, 5.f); });
    ball_ = bake(8, 8, [](Canvas& c) { art::ball(Pen(c)); });
    panel_ = bake(24, 24, [](Canvas& c) { art::panel(Pen(c, 0.f, 0.f, 1.f)); });
    for (int p = 0; p < kPowerCount; ++p)
        for (int f = 0; f < kCapsuleFrames; ++f)
            capsule_[p][f] = bake(int(kCapsuleW), int(kCapsuleH), [p, f](Canvas& c) {
                art::capsule(Pen(c, 0.f, 0.f, 1.f), art::powerColor(p), float(f) / float(kCapsuleFrames));
            });
    logo_ = bake(11 * font::kAdvance * kLogoCell, 8 * kLogoCell, [](Canvas& c) {
        art::logo(Pen(c, 0.f, 0.f, float(kLogoCell)), "SHATTERBALL", 0.f, 0.82f);
    });
    smallLogo_ = bake(7 * font::kAdvance * kSmallLogoCell, 17 * kSmallLogoCell, [](Canvas& c) {
        const Pen p(c, 0.f, 0.f, float(kSmallLogoCell));
        art::logo(p, "SHATTER", 0.f, 0.55f);
        art::logo(p.sub(float(3 * font::kAdvance) * 0.5f, 9.f, 1.f), "BALL", 0.5f, 0.82f);  // centred under it
    });
    // The glow is scaled to many sizes: smooth filtering suits it.
    glow_ = bake(32, 32, [](Canvas& c) { art::glow(Pen(c)); });
    if (glow_) {
        SDL_SetTextureBlendMode(glow_, SDL_BLENDMODE_ADD);
        SDL_SetTextureScaleMode(glow_, SDL_ScaleModeLinear);
    }
    backdropTheme_ = -1;
}

void Game::destroyAssets() {
    auto kill = [](SDL_Texture*& t) {
        if (t) SDL_DestroyTexture(t);
        t = nullptr;
    };
    kill(screen_);
    kill(font_);
    kill(chrome_);
    kill(backdrop_);
    for (auto& t : glass_) kill(t);
    for (auto& t : silver_) kill(t);
    kill(steel_);
    kill(mask_);
    kill(paddle_);
    kill(lifeIcon_);
    kill(ball_);
    kill(glow_);
    kill(panel_);
    kill(logo_);
    kill(smallLogo_);
    for (auto& frames : capsule_)
        for (auto& t : frames) kill(t);
    backdropTheme_ = -1;
}

void Game::ensureBackdrop(int theme) {
    if (backdrop_ && backdropTheme_ == theme) return;
    const int w = int(kFieldW), h = int(kFieldH);
    if (!backdrop_) backdrop_ = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, w, h);
    if (!backdrop_) return;
    std::vector<uint32_t> px(size_t(w) * size_t(h));
    art::backdrop(px.data(), w, h, theme);
    SDL_UpdateTexture(backdrop_, nullptr, px.data(), w * 4);
    backdropTheme_ = theme;
}

// ---------------------------------------------------------------- flow

void Game::startGame(uint64_t seed) {
    world_ = std::make_unique<World>(seed);
    world_->newGame(settings_.startLevel);
    paddleGoal_ = kFieldW * 0.5f;
    scene_ = Scene::Play;
    paused_ = false;
    newHigh_ = false;
    finished_ = false;
    showTitle_ = true;
    clearEffects();
    audio_.play(Sfx::Select, 0.8f);
    updateMouseMode();
}

void Game::goToMenu() {
    if (world_ && !finished_) finishGame();  // quitting still records the score
    scene_ = Scene::Menu;
    paused_ = false;
    world_.reset();
    clearEffects();
    newDemo(freshSeed());
    updateMouseMode();
}

// The attract mode: the autopilot plays one of the first levels.
void Game::newDemo(uint64_t seed) {
    demo_ = std::make_unique<World>(seed);
    demo_->newGame(int(seed % uint64_t(std::min(levelCount(), 8))));
    demoPilot_ = Autopilot(seed ^ 0x5BD1E995u, 700.f);
}

void Game::finishGame() {
    if (!world_ || finished_) return;
    finished_ = true;
    newHigh_ = world_->score() > settings_.hiscore;
    if (newHigh_) settings_.hiscore = world_->score();
    settings_.bestLevel = std::max(settings_.bestLevel, world_->level());
    persist();
}

bool Game::inPlay() const {
    if (scene_ != Scene::Play || !world_ || paused_) return false;
    const Phase ph = world_->phase();
    return ph == Phase::Play || ph == Phase::Lost || ph == Phase::Clear;
}

void Game::setPaused(bool paused) {
    if (paused_ == paused) return;
    paused_ = paused;
    pauseSel_ = 0;
    audio_.play(Sfx::Tick);
    updateMouseMode();
}

// While playing, the mouse is captured and steers the paddle with relative
// motion; otherwise it is a normal pointer for the menus.
void Game::updateMouseMode() {
    const bool want = focused_ && inPlay();
    if (want == captured_) return;
    captured_ = want;
    if (want) {
        relative_ = SDL_SetRelativeMouseMode(SDL_TRUE) == 0;
        SDL_ShowCursor(SDL_DISABLE);
    } else {
        if (relative_) SDL_SetRelativeMouseMode(SDL_FALSE);
        relative_ = false;
        SDL_ShowCursor(SDL_ENABLE);
    }
}

void Game::toggleFullscreen() {
    settings_.fullscreen = !settings_.fullscreen;
    SDL_SetWindowFullscreen(window_, settings_.fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
}

void Game::toggleMute() {
    settings_.muted = !settings_.muted;
    audio_.setMuted(settings_.muted);
    audio_.play(Sfx::Tick);
}

// ---------------------------------------------------------------- input

void Game::handleEvent(const SDL_Event& e) {
    switch (e.type) {
        case SDL_QUIT:
            running_ = false;
            break;
        case SDL_KEYDOWN:
            onKey(e.key.keysym.sym, e.key.repeat != 0);
            break;
        case SDL_MOUSEMOTION:
            onMouseMove(e.motion);
            break;
        case SDL_MOUSEBUTTONDOWN:
            onMouseDown(e.button);
            break;
        case SDL_WINDOWEVENT:
            if (e.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
                focused_ = false;
                if (inPlay()) setPaused(true);
                updateMouseMode();
            } else if (e.window.event == SDL_WINDOWEVENT_FOCUS_GAINED) {
                focused_ = true;
            }
            break;
        case SDL_RENDER_DEVICE_RESET:
            destroyAssets();
            createAssets();
            break;
        default:
            break;
    }
}

void Game::onKey(SDL_Keycode key, bool repeat) {
    const bool alt = (SDL_GetModState() & KMOD_ALT) != 0;
    if (key == SDLK_F11 || (alt && (key == SDLK_RETURN || key == SDLK_KP_ENTER))) {
        if (!repeat) toggleFullscreen();
        return;
    }
    if (key == SDLK_m) {
        if (!repeat) toggleMute();
        return;
    }
    if (scene_ == Scene::Menu) {
        menuKey(key);
        return;
    }
    if (!world_) return;
    if (paused_) {
        if (!repeat) pauseKey(key);
        return;
    }
    const Phase ph = world_->phase();
    if (ph == Phase::GameOver || ph == Phase::Victory) {
        if (!repeat && (isConfirm(key) || key == SDLK_ESCAPE) && world_->phaseTime() > 1.2f) goToMenu();
        return;
    }
    if (key == SDLK_ESCAPE || key == SDLK_p) {
        if (!repeat) setPaused(true);
        return;
    }
    if (isConfirm(key) || key == SDLK_UP || key == SDLK_w) world_->launch();
}

void Game::menuKey(SDL_Keycode key) {
    const int count = int(Item::Count);
    const Item item = Item(menuSel_);
    const bool valued = item != Item::Play && item != Item::Quit;
    switch (key) {
        case SDLK_UP:
        case SDLK_w:
            menuSel_ = (menuSel_ + count - 1) % count;
            audio_.play(Sfx::Tick);
            break;
        case SDLK_DOWN:
        case SDLK_s:
            menuSel_ = (menuSel_ + 1) % count;
            audio_.play(Sfx::Tick);
            break;
        case SDLK_LEFT:
        case SDLK_a:
            if (valued) activate(item, -1);
            break;
        case SDLK_RIGHT:
        case SDLK_d:
            if (valued) activate(item, 1);
            break;
        case SDLK_ESCAPE:
            running_ = false;
            break;
        default:
            if (isConfirm(key)) activate(item, 1);
            break;
    }
}

void Game::pauseKey(SDL_Keycode key) {
    if (key == SDLK_UP || key == SDLK_DOWN || key == SDLK_w || key == SDLK_s) {
        pauseSel_ ^= 1;
        audio_.play(Sfx::Tick);
    } else if (key == SDLK_ESCAPE || key == SDLK_p) {
        setPaused(false);
    } else if (isConfirm(key)) {
        if (pauseSel_ == 0) setPaused(false);
        else goToMenu();
    }
}

void Game::activate(Item item, int dir) {
    switch (item) {
        case Item::Play:
            startGame(freshSeed());
            return;
        case Item::Level: {
            const int n = settings_.bestLevel + 1;
            settings_.startLevel = (settings_.startLevel + dir + n) % n;
            break;
        }
        case Item::Mouse:
            settings_.mouse = std::clamp(settings_.mouse + dir, 0, kMouseSpeedCount - 1);
            break;
        case Item::Sound:
            toggleMute();
            return;
        case Item::Screen:
            toggleFullscreen();
            break;
        case Item::Quit:
            running_ = false;
            return;
        case Item::Count:
            return;
    }
    audio_.play(Sfx::Tick);
}

void Game::onMouseMove(const SDL_MouseMotionEvent& m) {
    if (inPlay()) {
        if (relative_) {
            paddleGoal_ += float(m.xrel) * mouseGain();
        } else {
            float sx = 0.f, sy = 0.f;
            toScreen(m.x, m.y, sx, sy);
            paddleGoal_ = sx - float(kFieldX);
        }
        return;
    }
    float sx = 0.f, sy = 0.f;
    if (!toScreen(m.x, m.y, sx, sy)) return;
    if (scene_ == Scene::Menu) {
        for (int i = 0; i < int(Item::Count); ++i)
            if (inside(itemRect(i), sx, sy) && menuSel_ != i) {
                menuSel_ = i;
                audio_.play(Sfx::Tick);
            }
    } else if (paused_) {
        for (int i = 0; i < 2; ++i)
            if (inside(pauseRect(i), sx, sy) && pauseSel_ != i) {
                pauseSel_ = i;
                audio_.play(Sfx::Tick);
            }
    }
}

void Game::onMouseDown(const SDL_MouseButtonEvent& b) {
    if (b.button != SDL_BUTTON_LEFT && b.button != SDL_BUTTON_RIGHT) return;
    if (scene_ == Scene::Play && world_) {
        if (paused_) {
            float sx = 0.f, sy = 0.f;
            if (!toScreen(b.x, b.y, sx, sy)) return;
            if (inside(pauseRect(0), sx, sy)) setPaused(false);
            else if (inside(pauseRect(1), sx, sy)) goToMenu();
            return;
        }
        const Phase ph = world_->phase();
        if (ph == Phase::GameOver || ph == Phase::Victory) {
            if (world_->phaseTime() > 1.2f) goToMenu();
            return;
        }
        world_->launch();
        return;
    }
    float sx = 0.f, sy = 0.f;
    if (!toScreen(b.x, b.y, sx, sy)) return;
    for (int i = 0; i < int(Item::Count); ++i) {
        const SDL_Rect r = itemRect(i);
        if (!inside(r, sx, sy)) continue;
        menuSel_ = i;
        // Values step back with the right button or on the left half of the line.
        const bool back = b.button == SDL_BUTTON_RIGHT || sx < float(r.x + r.w / 2);
        activate(Item(i), back ? -1 : 1);
        return;
    }
}

// ---------------------------------------------------------------- simulation

void Game::update(float dt) {
    time_ += dt;
    wallSoundT_ = std::max(0.f, wallSoundT_ - dt);
    if (scene_ == Scene::Menu) {
        if (demo_) {
            demo_->setLives(std::max(demo_->lives(), 3));  // the demo never ends with a game over
            demoPilot_.drive(*demo_, dt);
            demo_->update(dt);
            consumeEvents(*demo_, false);
            if (demo_->phase() == Phase::Victory && demo_->phaseTime() > 2.f) newDemo(freshSeed());
        }
        updateEffects(demo_.get(), dt);
        updateMouseMode();
        return;
    }
    updateMouseMode();
    if (paused_ || !world_) return;
    // The keyboard steers too.
    const Uint8* keys = SDL_GetKeyboardState(nullptr);
    const int dir = int(keys[SDL_SCANCODE_RIGHT] || keys[SDL_SCANCODE_D]) - int(keys[SDL_SCANCODE_LEFT] || keys[SDL_SCANCODE_A]);
    paddleGoal_ += float(dir) * 460.f * dt;
    const float half = world_->paddleW() * 0.5f;
    paddleGoal_ = std::clamp(paddleGoal_, half, kFieldW - half);
    world_->setPaddleTarget(paddleGoal_);
    world_->update(dt);
    consumeEvents(*world_, true);
    updateEffects(world_.get(), dt);
}

void Game::consumeEvents(World& w, bool live) {
    for (const Event& e : w.takeEvents()) {
        switch (e.type) {
            case Ev::BrickBreak:
                shatter(e.x, e.y, brickColor(e.a), e.a == kSilverColor ? 12 : 9, 1.f);
                if (live) {
                    if (e.a == kSilverColor) audio_.play(Sfx::Crunch, 0.8f);
                    else audio_.play(Sfx(int(Sfx::Glass0) + std::min(e.b, kGlassPitches - 1)), 0.7f);
                }
                break;
            case Ev::BrickHit:
                sparks(e.x, e.y, rgba(230, 236, 248), 6, 80.f);
                if (live) audio_.play(Sfx::Dent, 0.7f);
                break;
            case Ev::SteelHit:
                sparks(e.x, e.y, rgba(255, 214, 150), 5, 90.f);
                if (live) audio_.play(Sfx::Steel, 0.6f);
                break;
            case Ev::Paddle:
                sparks(e.x, e.y, rgba(125, 235, 255), 4, 60.f);
                if (live) audio_.play(Sfx::Paddle, 0.8f);
                break;
            case Ev::Wall:
                if (live && wallSoundT_ <= 0.f) {
                    audio_.play(Sfx::Wall, 0.6f);
                    wallSoundT_ = 0.05f;
                }
                break;
            case Ev::Launch:
                showTitle_ = false;
                if (live) audio_.play(Sfx::Launch, 0.6f);
                break;
            case Ev::Caught:
                sparks(e.x, e.y, rgba(120, 255, 170), 5, 40.f);
                if (live) audio_.play(Sfx::Catch, 0.8f);
                break;
            case Ev::CapsuleGet: {
                const Power p = Power(e.a);
                const SDL_Color c = toColor(art::powerColor(e.a));
                floatText(e.x, e.y - 12.f, powerName(p), c);
                sparks(e.x, e.y, c, 12, 90.f);
                if (live) {
                    audio_.play(powerIsGood(p) ? Sfx::PowerUp : Sfx::PowerDown, 0.8f);
                    if (p == Power::Triple) audio_.play(Sfx::Split, 0.7f);
                }
                break;
            }
            case Ev::LifeLost: {
                // The paddle bursts into metal and fire.
                const float half = w.paddleW() * 0.5f;
                const SDL_Color colors[3] = {rgba(200, 212, 232), rgba(255, 150, 80), rgba(125, 235, 255)};
                for (int i = 0; i < 26; ++i) {
                    const float x = e.x + frand(-half, half);
                    shatter(x, e.y, colors[i % 3], 1, 1.6f);
                }
                sparks(e.x, e.y, rgba(255, 190, 110), 24, 160.f);
                if (live) {
                    shake_ = 0.7f;
                    audio_.play(Sfx::LifeLost, 0.9f);
                }
                break;
            }
            case Ev::ExtraLife:
                floatText(e.x, e.y - 24.f, "EXTRA PADDLE", rgba(120, 255, 150));
                if (live) audio_.play(Sfx::ExtraLife, 0.8f);
                break;
            case Ev::LevelStart:
                showTitle_ = true;
                trails_.clear();
                if (live) settings_.bestLevel = std::max(settings_.bestLevel, e.a);
                break;
            case Ev::LevelClear:
            case Ev::Victory:
                // A shower of glass from the top of the field.
                for (int i = 0; i < 60; ++i) {
                    const int c = i % kColorCount;
                    shatter(frand(10.f, kFieldW - 10.f), frand(-10.f, 60.f), toColor(art::glassColor(c)), 1, 0.6f);
                }
                if (live) {
                    audio_.play(e.type == Ev::Victory ? Sfx::Victory : Sfx::LevelClear, 0.8f);
                    if (e.type == Ev::Victory) finishGame();
                }
                break;
            case Ev::GameOver:
                if (live) {
                    audio_.play(Sfx::GameOver, 0.8f);
                    finishGame();
                }
                break;
            default:
                break;
        }
    }
}

float Game::frand() {
    rngState_ = rngState_ * 1664525u + 1013904223u;
    return float(rngState_ >> 8) / float(1u << 24);
}

void Game::shatter(float x, float y, SDL_Color c, int count, float power) {
    for (int i = 0; i < count; ++i) {
        Shard s;
        s.x = x + frand(-12.f, 12.f) * (count > 1 ? 1.f : 0.f);
        s.y = y + frand(-4.f, 4.f) * (count > 1 ? 1.f : 0.f);
        const float a = frand(0.f, 2.f * kPi);
        const float v = frand(30.f, 110.f) * power;
        s.vx = std::cos(a) * v;
        s.vy = std::sin(a) * v - 50.f * power;
        s.rot = frand(0.f, 2.f * kPi);
        s.spin = frand(-12.f, 12.f);
        s.size = frand(1.6f, 3.6f);
        s.maxLife = s.life = frand(0.5f, 1.1f);
        // Vary the shade a little so the shards glint.
        const float k = frand(0.8f, 1.25f);
        s.color = rgba(Uint8(std::min(255.f, float(c.r) * k)), Uint8(std::min(255.f, float(c.g) * k)),
                       Uint8(std::min(255.f, float(c.b) * k)), 235);
        shards_.push_back(s);
    }
}

void Game::sparks(float x, float y, SDL_Color c, int count, float speed) {
    for (int i = 0; i < count; ++i) {
        Spark s;
        s.x = x;
        s.y = y;
        const float a = frand(0.f, 2.f * kPi), v = frand(0.3f, 1.f) * speed;
        s.vx = std::cos(a) * v;
        s.vy = std::sin(a) * v;
        s.maxLife = s.life = frand(0.2f, 0.45f);
        s.size = frand(4.f, 7.f);
        s.color = c;
        sparks_.push_back(s);
    }
}

void Game::floatText(float x, float y, const std::string& s, SDL_Color c) {
    const float half = float(textWidth(s, 1)) * 0.5f;
    floaters_.push_back(Floater{std::clamp(x, half + 2.f, kFieldW - half - 2.f), y, 0.f, s, c});
}

void Game::clearEffects() {
    shards_.clear();
    sparks_.clear();
    floaters_.clear();
    trails_.clear();
    shake_ = shakeX_ = shakeY_ = 0.f;
}

void Game::updateEffects(const World* w, float dt) {
    for (size_t i = 0; i < shards_.size();) {
        Shard& s = shards_[i];
        s.vy += 380.f * dt;
        s.x += s.vx * dt;
        s.y += s.vy * dt;
        s.rot += s.spin * dt;
        s.life -= dt;
        if (s.life <= 0.f || s.y > kFieldH + 10.f) {
            s = shards_.back();
            shards_.pop_back();
        } else {
            ++i;
        }
    }
    for (size_t i = 0; i < sparks_.size();) {
        Spark& s = sparks_[i];
        const float drag = std::max(0.f, 1.f - 4.f * dt);
        s.vx *= drag;
        s.vy = s.vy * drag + 140.f * dt;
        s.x += s.vx * dt;
        s.y += s.vy * dt;
        s.life -= dt;
        if (s.life <= 0.f) {
            s = sparks_.back();
            sparks_.pop_back();
        } else {
            ++i;
        }
    }
    for (size_t i = 0; i < floaters_.size();) {
        Floater& f = floaters_[i];
        f.t += dt;
        f.y -= 20.f * dt;
        if (f.t > 1.3f) floaters_.erase(floaters_.begin() + std::ptrdiff_t(i));
        else ++i;
    }
    shake_ = std::max(0.f, shake_ - dt * 1.6f);
    shakeX_ = (frand() - 0.5f) * shake_ * 9.f;
    shakeY_ = (frand() - 0.5f) * shake_ * 9.f;

    // Ball trails: the last few positions of every free ball.
    for (Trail& t : trails_) t.seen = false;
    if (w && w->phase() == Phase::Play) {
        for (const Ball& b : w->balls()) {
            auto it = std::find_if(trails_.begin(), trails_.end(), [&](const Trail& t) { return t.id == b.id; });
            if (it == trails_.end()) {
                trails_.push_back(Trail{});
                it = trails_.end() - 1;
                it->id = b.id;
            }
            it->seen = true;
            if (b.held) {
                it->count = 0;
                continue;
            }
            for (int k = std::min(it->count, int(it->pts.size()) - 1); k > 0; --k) it->pts[size_t(k)] = it->pts[size_t(k - 1)];
            it->pts[0] = SDL_FPoint{b.x, b.y};
            it->count = std::min(it->count + 1, int(it->pts.size()));
        }
        trails_.erase(std::remove_if(trails_.begin(), trails_.end(), [](const Trail& t) { return !t.seen; }),
                      trails_.end());
    }
}

// ---------------------------------------------------------------- window mapping

SDL_Rect Game::screenRect() const {
    int ow = kScreenW, oh = kScreenH;
    SDL_GetRendererOutputSize(renderer_, &ow, &oh);
    const float fit = std::min(float(ow) / float(kScreenW), float(oh) / float(kScreenH));
    // Whole-pixel scaling keeps the pixels square, unless that wastes much of the window.
    const float s = fit >= 1.f && std::floor(fit) >= fit * 0.85f ? std::floor(fit) : fit;
    const int w = int(float(kScreenW) * s), h = int(float(kScreenH) * s);
    return SDL_Rect{(ow - w) / 2, (oh - h) / 2, w, h};
}

bool Game::toScreen(int wx, int wy, float& sx, float& sy) const {
    int ww = 1, wh = 1, ow = 1, oh = 1;
    SDL_GetWindowSize(window_, &ww, &wh);
    SDL_GetRendererOutputSize(renderer_, &ow, &oh);
    const float px = float(wx) * float(ow) / float(std::max(1, ww));
    const float py = float(wy) * float(oh) / float(std::max(1, wh));
    const SDL_Rect r = screenRect();
    sx = (px - float(r.x)) * float(kScreenW) / float(std::max(1, r.w));
    sy = (py - float(r.y)) * float(kScreenH) / float(std::max(1, r.h));
    return sx >= 0.f && sy >= 0.f && sx < float(kScreenW) && sy < float(kScreenH);
}

// With the default speed the paddle moves as far as the pointer would have.
float Game::mouseGain() const {
    int ww = 1, wh = 1, ow = 1, oh = 1;
    SDL_GetWindowSize(window_, &ww, &wh);
    SDL_GetRendererOutputSize(renderer_, &ow, &oh);
    const float windowPerScreen = float(screenRect().w) / float(kScreenW) * float(ww) / float(std::max(1, ow));
    return kMouseSpeeds[settings_.mouse] / std::max(0.01f, windowPerScreen);
}

SDL_Rect Game::itemRect(int index) const { return SDL_Rect{kScreenW / 2 - 120, 116 + index * 24, 240, 22}; }

SDL_Rect Game::pauseRect(int index) const { return SDL_Rect{kScreenW / 2 - 90, 178 + index * 26, 180, 22}; }

std::string Game::itemText(Item item) const {
    switch (item) {
        case Item::Play: return "PLAY";
        case Item::Level: return "LEVEL  < " + std::to_string(settings_.startLevel + 1) + " >";
        case Item::Mouse:
            return "MOUSE  < " + std::to_string(int(std::lround(kMouseSpeeds[settings_.mouse] * 100.f))) + "% >";
        case Item::Sound: return std::string("SOUND  < ") + (settings_.muted ? "OFF" : "ON") + " >";
        case Item::Screen: return std::string("SCREEN < ") + (settings_.fullscreen ? "FULL" : "WINDOW") + " >";
        case Item::Quit: return "QUIT";
        case Item::Count: break;
    }
    return {};
}

// ---------------------------------------------------------------- text

int Game::textWidth(const std::string& s, int scale) const {
    return s.empty() ? 0 : int(s.size()) * font::kAdvance * scale - scale;
}

void Game::drawText(const std::string& s, int x, int y, int scale, SDL_Color color, int align, bool shadow) {
    const int w = textWidth(s, scale);
    if (align == 0) x -= w / 2;
    else if (align > 0) x -= w;
    if (shadow) drawTextRaw(s, x + std::max(1, scale / 2), y + std::max(1, scale / 2), scale, rgba(4, 5, 12, Uint8(float(color.a) * 0.8f)));
    drawTextRaw(s, x, y, scale, color);
}

void Game::drawTextRaw(const std::string& s, int x, int y, int scale, SDL_Color color) {
    if (!font_) return;
    SDL_SetTextureColorMod(font_, color.r, color.g, color.b);
    SDL_SetTextureAlphaMod(font_, color.a);
    for (size_t i = 0; i < s.size(); ++i) {
        unsigned char ch = static_cast<unsigned char>(s[i]);
        if (ch >= 'a' && ch <= 'z') ch = static_cast<unsigned char>(ch - 'a' + 'A');
        if (ch >= 128 || ch == ' ') continue;
        const SDL_Rect src{int(ch) * font::kAdvance, 0, font::kGlyphW, font::kGlyphH};
        const SDL_Rect dst{x + int(i) * font::kAdvance * scale, y, font::kGlyphW * scale, font::kGlyphH * scale};
        SDL_RenderCopy(renderer_, font_, &src, &dst);
    }
}

void Game::fillRect(float x, float y, float w, float h, SDL_Color c) {
    SDL_SetRenderDrawColor(renderer_, c.r, c.g, c.b, c.a);
    const SDL_FRect r{x, y, w, h};
    SDL_RenderFillRectF(renderer_, &r);
}

// ---------------------------------------------------------------- rendering

void Game::renderFrame() {
    SDL_SetRenderTarget(renderer_, screen_);
    SDL_SetRenderDrawColor(renderer_, 8, 9, 16, 255);
    SDL_RenderClear(renderer_);
    const World* w = scene_ == Scene::Menu ? demo_.get() : world_.get();
    if (w) ensureBackdrop(w->level() % art::kThemeCount);
    const SDL_Rect field{kFieldX, kFieldY, int(kFieldW), int(kFieldH)};
    if (backdrop_) SDL_RenderCopy(renderer_, backdrop_, nullptr, &field);
    if (chrome_) SDL_RenderCopy(renderer_, chrome_, nullptr, nullptr);

    SDL_RenderSetClipRect(renderer_, &field);
    if (w) renderWorld(*w);
    renderEffects();
    SDL_RenderSetClipRect(renderer_, nullptr);

    renderHud(w);
    renderPowers(w);
    if (scene_ == Scene::Menu) {
        renderMenu();
    } else if (world_) {
        renderBanner(*world_);
        if (paused_) renderPause();
    }
}

void Game::present() {
    SDL_SetRenderTarget(renderer_, nullptr);
    SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 255);
    SDL_RenderClear(renderer_);
    const SDL_Rect dst = screenRect();
    SDL_RenderCopy(renderer_, screen_, nullptr, &dst);
    SDL_RenderPresent(renderer_);
}

void Game::renderWorld(const World& w) {
    const float ox = float(kFieldX) + shakeX_, oy = float(kFieldY) + shakeY_;

    // Bricks: all the shadows first, so they only fall on the background.
    if (mask_) {
        SDL_SetTextureBlendMode(mask_, SDL_BLENDMODE_BLEND);
        SDL_SetTextureColorMod(mask_, 0, 0, 0);
        SDL_SetTextureAlphaMod(mask_, 110);
    }
    for (int r = 0; r < kRows; ++r)
        for (int c = 0; c < kCols; ++c) {
            if (w.brick(c, r).kind == BrickKind::None) continue;
            const SDL_FRect d{ox + float(c) * kBrickW + 4.f, oy + float(r) * kBrickH + 4.f, kBrickW, kBrickH};
            SDL_RenderCopyF(renderer_, mask_, nullptr, &d);
        }
    for (int r = 0; r < kRows; ++r)
        for (int c = 0; c < kCols; ++c) {
            const Brick& b = w.brick(c, r);
            SDL_Texture* t = nullptr;
            switch (b.kind) {
                case BrickKind::Glass: t = glass_[b.color % kColorCount]; break;
                case BrickKind::Silver: t = silver_[std::clamp(int(b.maxHits) - int(b.hits), 0, 2)]; break;
                case BrickKind::Steel: t = steel_; break;
                case BrickKind::None: continue;
            }
            const SDL_FRect d{ox + float(c) * kBrickW, oy + float(r) * kBrickH, kBrickW, kBrickH};
            SDL_RenderCopyF(renderer_, t, nullptr, &d);
        }
    // Hit flashes, added on top.
    if (mask_) {
        SDL_SetTextureBlendMode(mask_, SDL_BLENDMODE_ADD);
        SDL_SetTextureColorMod(mask_, 255, 255, 255);
        for (int r = 0; r < kRows; ++r)
            for (int c = 0; c < kCols; ++c) {
                const Brick& b = w.brick(c, r);
                if (b.kind == BrickKind::None || b.flash <= 0.f) continue;
                SDL_SetTextureAlphaMod(mask_, Uint8(b.flash * 200.f));
                const SDL_FRect d{ox + float(c) * kBrickW, oy + float(r) * kBrickH, kBrickW, kBrickH};
                SDL_RenderCopyF(renderer_, mask_, nullptr, &d);
            }
        SDL_SetTextureBlendMode(mask_, SDL_BLENDMODE_BLEND);
    }

    // Capsules, with shadows.
    for (const Capsule& c : w.capsules()) {
        const float x = ox + c.x - kCapsuleW * 0.5f, y = oy + c.y - kCapsuleH * 0.5f;
        SDL_Texture* t = capsule_[int(c.kind)][0];
        if (t) {
            SDL_SetTextureColorMod(t, 0, 0, 0);
            SDL_SetTextureAlphaMod(t, 110);
            const SDL_FRect d{x + 3.f, y + 3.f, kCapsuleW, kCapsuleH};
            SDL_RenderCopyF(renderer_, t, nullptr, &d);
            SDL_SetTextureColorMod(t, 255, 255, 255);
        }
        drawCapsule(int(c.kind), x, y, c.t * 1.6f + float(c.id) * 0.37f, 255);
    }

    // The paddle (gone while it is blown up).
    const Phase ph = w.phase();
    if (ph == Phase::Play || ph == Phase::Clear || ph == Phase::Victory) {
        const float px = ox + w.paddleX() - w.paddleW() * 0.5f, py = oy + kPaddleY;
        fillRect(px + 3.f, py + 4.f, w.paddleW(), kPaddleH, rgba(0, 0, 0, 90));
        drawPaddle(px, py, w.paddleW(), 255);
        if (w.catchTime() > 0.f) {
            // Sticky green goo along the top; it blinks when about to wear off.
            const bool on = w.catchTime() > 3.f || std::fmod(time_, 0.3f) < 0.18f;
            if (on) {
                const float pulse = 0.65f + 0.35f * std::sin(time_ * 7.f);
                fillRect(px + 3.f, py - 1.f, w.paddleW() - 6.f, 2.f, rgba(110, 255, 160, Uint8(200.f * pulse)));
            }
        }
    }

    // Balls: trail, glow, ball.
    const bool frozen = ph != Phase::Play;
    for (const Ball& b : w.balls()) {
        SDL_Color tint = rgba(170, 215, 255);
        if (w.slowTime() > 0.f) tint = rgba(90, 160, 255);
        else if (w.fastTime() > 0.f) tint = rgba(255, 130, 60);
        auto it = std::find_if(trails_.begin(), trails_.end(), [&](const Trail& t) { return t.id == b.id; });
        if (it != trails_.end() && ball_ && !frozen) {
            SDL_SetTextureColorMod(ball_, tint.r, tint.g, tint.b);
            for (int k = it->count - 1; k >= 1; --k) {
                const float f = 1.f - float(k) / float(it->count + 1);
                const float s = 8.f * (0.45f + 0.5f * f);
                SDL_SetTextureAlphaMod(ball_, Uint8(120.f * f));
                const SDL_FRect d{ox + it->pts[size_t(k)].x - s * 0.5f, oy + it->pts[size_t(k)].y - s * 0.5f, s, s};
                SDL_RenderCopyF(renderer_, ball_, nullptr, &d);
            }
            SDL_SetTextureColorMod(ball_, 255, 255, 255);
            SDL_SetTextureAlphaMod(ball_, 255);
        }
        const float bx = ox + b.x, by = oy + b.y;
        if (glow_) {
            SDL_SetTextureColorMod(glow_, tint.r, tint.g, tint.b);
            SDL_SetTextureAlphaMod(glow_, 150);
            const SDL_FRect g{bx - 11.f, by - 11.f, 22.f, 22.f};
            SDL_RenderCopyF(renderer_, glow_, nullptr, &g);
        }
        const SDL_FRect d{std::round(bx) - 4.f, std::round(by) - 4.f, 8.f, 8.f};
        SDL_RenderCopyF(renderer_, ball_, nullptr, &d);
    }
}

void Game::drawPaddle(float x, float y, float w, Uint8 alpha) {
    if (!paddle_) return;
    // Three slices: the glowing caps keep their size, the middle stretches.
    const float cap = 10.f;
    SDL_SetTextureAlphaMod(paddle_, alpha);
    const SDL_Rect sl{0, 0, 10, 8}, sm{10, 0, 76, 8}, sr{86, 0, 10, 8};
    const float x0 = std::round(x), x1 = std::round(x + w);
    const SDL_FRect dl{x0, y, cap, kPaddleH}, dm{x0 + cap, y, x1 - x0 - 2.f * cap, kPaddleH}, dr{x1 - cap, y, cap, kPaddleH};
    SDL_RenderCopyF(renderer_, paddle_, &sl, &dl);
    SDL_RenderCopyF(renderer_, paddle_, &sm, &dm);
    SDL_RenderCopyF(renderer_, paddle_, &sr, &dr);
}

void Game::drawCapsule(int power, float x, float y, float phase, Uint8 alpha) {
    const int frame = int(std::floor(phase * float(kCapsuleFrames))) % kCapsuleFrames;
    SDL_Texture* t = capsule_[std::clamp(power, 0, kPowerCount - 1)][std::max(0, frame)];
    if (!t) return;
    const int ix = int(std::lround(x)), iy = int(std::lround(y));
    SDL_SetTextureAlphaMod(t, alpha);
    const SDL_Rect d{ix, iy, int(kCapsuleW), int(kCapsuleH)};
    SDL_RenderCopy(renderer_, t, nullptr, &d);
    SDL_SetTextureAlphaMod(t, 255);
    const char letter[2] = {powerLetter(Power(power)), 0};
    const SDL_Color dark = rgba(10, 12, 22, alpha);
    for (int k = 0; k < 4; ++k) drawTextRaw(letter, ix + 8 + (k == 0) - (k == 1), iy + 2 + (k == 2) - (k == 3), 1, dark);
    drawTextRaw(letter, ix + 8, iy + 2, 1, rgba(255, 255, 255, alpha));
}

void Game::renderEffects() {
    const float ox = float(kFieldX) + shakeX_, oy = float(kFieldY) + shakeY_;
    if (!shards_.empty()) {
        std::vector<SDL_Vertex> v;
        v.reserve(shards_.size() * 3);
        for (const Shard& s : shards_) {
            SDL_Color c = withAlpha(s.color, std::min(1.f, s.life / (s.maxLife * 0.4f)));
            for (int k = 0; k < 3; ++k) {
                const float a = s.rot + float(k) * 2.2f + (k == 2 ? 0.4f : 0.f);
                const float r = s.size * (k == 1 ? 0.65f : 1.f);
                v.push_back(SDL_Vertex{SDL_FPoint{ox + s.x + std::cos(a) * r, oy + s.y + std::sin(a) * r}, c,
                                       SDL_FPoint{0.f, 0.f}});
            }
        }
        SDL_RenderGeometry(renderer_, nullptr, v.data(), int(v.size()), nullptr, 0);
    }
    if (glow_) {
        for (const Spark& s : sparks_) {
            SDL_SetTextureColorMod(glow_, s.color.r, s.color.g, s.color.b);
            SDL_SetTextureAlphaMod(glow_, Uint8(255.f * clamp01(s.life / s.maxLife)));
            const SDL_FRect d{ox + s.x - s.size * 0.5f, oy + s.y - s.size * 0.5f, s.size, s.size};
            SDL_RenderCopyF(renderer_, glow_, nullptr, &d);
        }
    }
    for (const Floater& f : floaters_) {
        const float a = f.t < 0.9f ? 1.f : 1.f - (f.t - 0.9f) / 0.4f;
        drawText(f.text, int(std::lround(ox + f.x)), int(std::lround(oy + f.y)), 1, withAlpha(f.color, a), 0);
    }
}

void Game::drawPanel(int x, int y, int w, int h) {
    if (!panel_) return;
    const int s = 8, S = 24;
    const int corner = std::min(s, std::min(w, h) / 2);
    const int sx[4] = {0, s, S - s, S}, dx[4] = {x, x + corner, x + w - corner, x + w};
    const int sy[4] = {0, s, S - s, S}, dy[4] = {y, y + corner, y + h - corner, y + h};
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) {
            const SDL_Rect src{sx[i], sy[j], sx[i + 1] - sx[i], sy[j + 1] - sy[j]};
            const SDL_Rect dst{dx[i], dy[j], dx[i + 1] - dx[i], dy[j + 1] - dy[j]};
            SDL_RenderCopy(renderer_, panel_, &src, &dst);
        }
}

void Game::dimField(Uint8 alpha) { fillRect(float(kFieldX), float(kFieldY), kFieldW, kFieldH, rgba(6, 8, 18, alpha)); }

void Game::renderHud(const World* w) {
    if (smallLogo_) {
        int lw = 0, lh = 0;
        SDL_QueryTexture(smallLogo_, nullptr, nullptr, &lw, &lh);
        const SDL_Rect d{kLeftX - lw / 2 + 1, 24, lw, lh};
        SDL_RenderCopy(renderer_, smallLogo_, nullptr, &d);
    }
    if (scene_ == Scene::Play && w) {
        drawText("SCORE", kLeftX, 78, 1, kLabel, 0);
        drawText(padded(w->score(), 7), kLeftX, 88, 2, kValue, 0);
        drawText("HIGH", kLeftX, 112, 1, kLabel, 0);
        drawText(padded(std::max(settings_.hiscore, w->score()), 7), kLeftX, 122, 2, kValue, 0);
        drawText("LEVEL", kLeftX, 146, 1, kLabel, 0);
        drawText(std::to_string(w->level() + 1) + "/" + std::to_string(levelCount()), kLeftX, 156, 2, kValue, 0);
        drawText(levelDef(w->level()).name, kLeftX, 174, 1, kAccent, 0);
        drawText("PADDLES", kLeftX, 196, 1, kLabel, 0);
        const int lives = std::clamp(w->lives(), 0, 9), perRow = 4;
        for (int i = 0; i < lives; ++i) {
            const int row = i / perRow, inRow = std::min(perRow, lives - row * perRow);
            const int x = kLeftX - (inRow * 20 - 4) / 2 + (i % perRow) * 20, y = 208 + row * 9;
            const SDL_Rect d{x, y, 16, 5};
            SDL_RenderCopy(renderer_, lifeIcon_, nullptr, &d);
        }
    } else {
        drawText("HIGH SCORE", kLeftX, 86, 1, kLabel, 0);
        drawText(padded(settings_.hiscore, 7), kLeftX, 96, 2, kValue, 0);
        drawText("BEST LEVEL", kLeftX, 124, 1, kLabel, 0);
        drawText(std::to_string(settings_.bestLevel + 1) + "/" + std::to_string(levelCount()), kLeftX, 134, 2, kValue,
                 0);
        drawText(levelDef(settings_.bestLevel).name, kLeftX, 152, 1, kAccent, 0);
    }
    const char* const hints[5] = {"MOUSE  STEER", "CLICK  LAUNCH", "ESC    PAUSE", "M      SOUND", "F11    SCREEN"};
    for (int i = 0; i < 5; ++i) drawText(hints[i], 14, 288 + i * 11, 1, kDim, -1, false);
}

// The right panel: every power-up with what it does, or, while one is
// active, its timer or effect.
void Game::renderPowers(const World* w) {
    drawText("POWER-UPS", kRightX + 41, 17, 1, kLabel, 0);
    const Phase ph = w ? w->phase() : Phase::GameOver;
    const bool live = scene_ == Scene::Play && (ph == Phase::Play || ph == Phase::Lost || ph == Phase::Clear);
    for (int p = 0; p < kPowerCount; ++p) {
        const int y = 32 + p * 34;
        bool active = false;
        float frac = -1.f;
        std::string status;
        if (live) {
            switch (Power(p)) {
                case Power::Wide:
                    active = w->paddleSize() > 0;
                    status = "SIZE +" + std::to_string(std::max(0, w->paddleSize()));
                    break;
                case Power::Narrow:
                    active = w->paddleSize() < 0;
                    status = "SIZE -1";
                    break;
                case Power::Triple:
                    active = w->balls().size() > 1;
                    status = "BALLS " + std::to_string(w->balls().size());
                    break;
                case Power::Slow:
                    active = w->slowTime() > 0.f;
                    frac = w->slowTime() / kSlowTime;
                    break;
                case Power::Fast:
                    active = w->fastTime() > 0.f;
                    frac = w->fastTime() / kFastTime;
                    break;
                case Power::Catch:
                    active = w->catchTime() > 0.f;
                    frac = w->catchTime() / kCatchTime;
                    break;
                case Power::Count:
                    break;
            }
        }
        const bool lit = !live || active;
        const SDL_Color color = toColor(art::powerColor(p));
        drawCapsule(p, float(kRightX), float(y), lit ? time_ * 1.2f + float(p) * 0.3f : 0.f, lit ? 255 : 120);
        drawText(powerName(Power(p)), kRightX + 26, y + 2, 1, active ? color : (lit ? kValue : kDim));
        if (active && frac >= 0.f) {
            fillRect(float(kRightX), float(y + 16), 84.f, 4.f, rgba(30, 36, 60));
            fillRect(float(kRightX), float(y + 16), 84.f * clamp01(frac), 4.f, color);
        } else if (active) {
            drawText(status, kRightX, y + 15, 1, kValue);
        } else {
            drawText(powerDescription(Power(p)), kRightX, y + 15, 1, lit ? kLabel : kDim, -1, false);
        }
    }
    if (live && ph != Phase::Lost) {
        drawText("BALL SPEED", kRightX + 41, 246, 1, kLabel, 0);
        const int pct = int(std::lround(100.f * w->ballSpeed() / std::max(1.f, w->baseSpeed())));
        drawText(std::to_string(pct) + "%", kRightX + 41, 256, 2, kValue, 0);
    }
    drawText("V" SHATTER_VERSION, kRightX + 41, 338, 1, kDim, 0, false);
}

void Game::renderBanner(const World& w) {
    const int cx = kFieldX + int(kFieldW) / 2;
    const bool blink = std::fmod(time_, 1.f) < 0.65f;
    switch (w.phase()) {
        case Phase::Play: {
            bool serving = false, caught = false;
            for (const Ball& b : w.balls()) {
                serving = serving || (b.held && b.serve);
                caught = caught || (b.held && !b.serve);
            }
            if (serving) {
                if (showTitle_) {
                    drawText("LEVEL " + std::to_string(w.level() + 1), cx, 196, 3, kValue, 0);
                    drawText(levelDef(w.level()).name, cx, 224, 1, kAccent, 0);
                }
                if (blink) drawText("CLICK TO LAUNCH", cx, 252, 1, kValue, 0);
            } else if (caught && blink) {
                drawText("CLICK TO RELEASE", cx, 284, 1, rgba(140, 255, 180), 0);
            }
            break;
        }
        case Phase::Lost:
            if (w.lives() > 0 && w.phaseTime() > 0.4f) {
                const std::string s = w.lives() == 1 ? "LAST PADDLE!" : std::to_string(w.lives()) + " PADDLES LEFT";
                drawText(s, cx, 224, 2, w.lives() == 1 ? rgba(255, 120, 110) : kValue, 0);
            }
            break;
        case Phase::Clear:
            drawText("LEVEL CLEAR", cx, 196, 3, kAccent, 0);
            drawText("BONUS +2000", cx, 226, 1, kValue, 0);
            break;
        case Phase::GameOver:
        case Phase::Victory: {
            const bool won = w.phase() == Phase::Victory;
            dimField(150);
            drawPanel(cx - 150, 112, 300, 138);
            drawText(won ? "ALL CLEAR!" : "GAME OVER", cx, 128, 4, won ? kAccent : rgba(255, 96, 96), 0);
            if (won) drawText("YOU BROKE THROUGH ALL " + std::to_string(levelCount()) + " LEVELS", cx, 166, 1, kValue, 0);
            else drawText("REACHED LEVEL " + std::to_string(w.level() + 1), cx, 166, 1, kLabel, 0);
            drawText("SCORE " + padded(w.score(), 7), cx, 184, 2, kValue, 0);
            if (newHigh_ && blink) drawText("NEW HIGH SCORE!", cx, 206, 1, kAccent, 0);
            if (w.phaseTime() > 1.2f) drawText("CLICK TO CONTINUE", cx, 228, 1, kLabel, 0);
            break;
        }
    }
}

void Game::renderMenu() {
    dimField(185);
    const int cx = kScreenW / 2;
    if (logo_) {
        int lw = 0, lh = 0;
        SDL_QueryTexture(logo_, nullptr, nullptr, &lw, &lh);
        const SDL_Rect d{cx - lw / 2 + 2, 42, lw, lh};
        SDL_RenderCopy(renderer_, logo_, nullptr, &d);
    }
    drawText("BOUNCE  -  BREAK  -  SHATTER", cx, 90, 1, kLabel, 0);
    for (int i = 0; i < int(Item::Count); ++i) {
        const SDL_Rect r = itemRect(i);
        const bool sel = i == menuSel_;
        if (sel) drawPanel(r.x, r.y, r.w, r.h);
        drawText(itemText(Item(i)), cx, r.y + 4, 2, sel ? kAccent : kValue, 0);
    }
    drawText("MOVE THE MOUSE TO STEER, CLICK TO LAUNCH", cx, 280, 1, kLabel, 0);
    drawText("CATCH THE FALLING CAPSULES", cx, 292, 1, kLabel, 0);
    if (settings_.bestLevel > 0) drawText("START AT ANY LEVEL YOU HAVE REACHED", cx, 316, 1, kDim, 0, false);
}

void Game::renderPause() {
    const int cx = kScreenW / 2;
    dimField(160);
    drawText("PAUSED", cx, 140, 3, kValue, 0);
    const char* const labels[2] = {"RESUME", "QUIT TO MENU"};
    for (int i = 0; i < 2; ++i) {
        const SDL_Rect r = pauseRect(i);
        if (i == pauseSel_) drawPanel(r.x, r.y, r.w, r.h);
        drawText(labels[i], cx, r.y + 4, 2, i == pauseSel_ ? kAccent : kValue, 0);
    }
    drawText("ESC TO RESUME", cx, 244, 1, kLabel, 0);
}

}  // namespace shatter
