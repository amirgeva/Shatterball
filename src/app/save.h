#pragma once

namespace shatter {

constexpr int kMouseSpeedCount = 7;
constexpr float kMouseSpeeds[kMouseSpeedCount] = {0.5f, 0.75f, 1.f, 1.25f, 1.5f, 2.f, 2.5f};

// Kept between sessions in the per-user preferences folder that SDL picks for
// each platform (e.g. %APPDATA%\Shatterball\Shatterball on Windows,
// ~/.local/share/Shatterball/Shatterball on Linux).
struct Settings {
    int hiscore = 0;
    int bestLevel = 0;   // highest level reached (0-based); play can start at any level up to it
    int startLevel = 0;  // the level chosen in the menu
    int mouse = 2;       // index into kMouseSpeeds
    bool muted = false;
    bool fullscreen = false;
};

Settings loadSettings();
void storeSettings(const Settings& s);

}  // namespace shatter
