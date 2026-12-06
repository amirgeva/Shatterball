#pragma once

// The hand-made brick layouts.

namespace shatter {

constexpr int kCols = 13;       // bricks per row
constexpr int kRows = 18;       // rows a level may use
constexpr int kColorCount = 9;  // glass colours

struct LevelDef {
    const char* name;
    const char* rows[kRows];  // top row first, kCols characters each; nullptr after the last row
};

// Brick codes used in LevelDef::rows:
//   .                    empty
//   w c g y o r m p b    glass: white, cyan, green, yellow, orange, red, magenta, purple, blue
//   S                    silver: takes several hits
//   #                    steel: cannot be broken
int levelCount();
const LevelDef& levelDef(int index);  // index is clamped to the valid range

// Palette index (0 .. kColorCount-1) of a glass brick code, or -1.
int glassIndex(char code);

}  // namespace shatter
