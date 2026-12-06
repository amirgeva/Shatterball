#include "core/levels.h"

#include <algorithm>
#include <cstring>

namespace shatter {
namespace {

constexpr char kGlassCodes[] = "wcgyormpb";

// clang-format off
const LevelDef kLevels[] = {
    {"FIRST LIGHT", {
        ".............",
        ".............",
        ".............",
        "rrrrrrrrrrrrr",
        "ooooooooooooo",
        "yyyyyyyyyyyyy",
        "ggggggggggggg",
        "ccccccccccccc",
        "bbbbbbbbbbbbb",
    }},
    {"PYRAMID", {
        ".............",
        ".............",
        "......w......",
        ".....www.....",
        "....yyyyy....",
        "...ooooooo...",
        "..rrrrrrrrr..",
        ".mmmmmmmmmmm.",
        "ppppppppppppp",
    }},
    {"CHECKERS", {
        ".............",
        ".............",
        "S.S.S.S.S.S.S",
        ".r.r.r.r.r.r.",
        "o.o.o.o.o.o.o",
        ".y.y.y.y.y.y.",
        "g.g.g.g.g.g.g",
        ".c.c.c.c.c.c.",
        "b.b.b.b.b.b.b",
    }},
    {"DIAMOND", {
        ".............",
        "......S......",
        ".....SrS.....",
        "....SrorS....",
        "...SroyorS...",
        "..SroygyorS..",
        ".SroygcgyorS.",
        "..SroygyorS..",
        "...SroyorS...",
        "....SrorS....",
        ".....SrS.....",
        "......S......",
    }},
    {"COLUMNS", {
        ".............",
        ".............",
        "#.#.#.#.#.#.#",
        "r.o.y.g.c.b.p",
        "r.o.y.g.c.b.p",
        "r.o.y.g.c.b.p",
        "r.o.y.g.c.b.p",
        "r.o.y.g.c.b.p",
        "S.S.S.S.S.S.S",
    }},
    {"BANDS", {
        ".............",
        ".............",
        "SSSSSSSSSSSSS",
        ".............",
        "mmmmmmmmmmmmm",
        "ppppppppppppp",
        ".............",
        "SSSSSSSSSSSSS",
        ".............",
        "ccccccccccccc",
        "bbbbbbbbbbbbb",
    }},
    {"FORTRESS", {
        ".............",
        ".............",
        "cc.#######.cc",
        "cc.#yyyyy#.cc",
        "bb.#yrrry#.bb",
        "bb.#yrSry#.bb",
        "pp.#yrrry#.pp",
        "pp.#yyyyy#.pp",
        "mm.##...##.mm",
    }},
    {"CHEVRON", {
        ".............",
        ".............",
        "r...........r",
        "or.........ro",
        "yor.......roy",
        "gyor..w..royg",
        "cgyor.w.roygc",
        "bcgyorwroygcb",
    }},
    {"WINDOWS", {
        ".............",
        ".............",
        "ggggg###ggggg",
        "gcccg...gcccg",
        "gcbcg...gcbcg",
        "gcccg...gcccg",
        "ggggg###ggggg",
        ".............",
        "..#.......#..",
        "..#mmmmmmm#..",
        "..#########..",
    }},
    {"HEART", {
        ".............",
        "..mmm...mmm..",
        ".mrrrm.mrrrm.",
        "mrrwrrmrrrrrm",
        "mrrrrrrrrrrrm",
        "mrrrrrrrrrrrm",
        ".mrrrrrrrrrm.",
        "..mrrrrrrrm..",
        "...mrrrrrm...",
        "....mrrrm....",
        ".....mrm.....",
        "......m......",
    }},
    {"GRIDLOCK", {
        ".............",
        ".............",
        "#S#S#S#S#S#S#",
        "ccccccccccccc",
        "bbbbbbbbbbbbb",
        ".............",
        "S#S#S#S#S#S#S",
        "ppppppppppppp",
        "mmmmmmmmmmmmm",
    }},
    {"THE CORE", {
        ".............",
        ".............",
        "#SSSSSSSSSSS#",
        "SbbbbbbbbbbbS",
        "SbpppppppppbS",
        "SbpmmmmmmmpbS",
        "SbpmrrrrrmpbS",
        "SbpmmmmmmmpbS",
        "SbpppppppppbS",
        "SbbbbbbbbbbbS",
        "#SSSSSSSSSSS#",
    }},
};
// clang-format on

}  // namespace

int levelCount() { return int(sizeof(kLevels) / sizeof(kLevels[0])); }

const LevelDef& levelDef(int index) { return kLevels[std::clamp(index, 0, levelCount() - 1)]; }

int glassIndex(char code) {
    if (!code) return -1;
    const char* p = std::strchr(kGlassCodes, code);
    return p ? int(p - kGlassCodes) : -1;
}

}  // namespace shatter
