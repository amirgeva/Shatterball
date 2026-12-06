#include <SDL.h>

#include <cstdio>
#include <cstdlib>
#include <string>

#include "app/game.h"

namespace {

void usage() {
    std::printf(
        "Shatterball - a brick-breaking arcade game.\n\n"
        "  --scale N              window size as a multiple of 640x360 (default: as large as fits)\n"
        "  --screenshot FILE.bmp  play offscreen with the autopilot, save one frame and exit\n"
        "  --scene NAME           what to capture: menu | play | powers | pause | clear | over |\n"
        "                         victory (default play)\n"
        "  --level N              level to play for --screenshot (default 1)\n"
        "  --time S               seconds of autopilot play before the capture\n"
        "  --seed N               random seed (screenshots default to 1)\n"
        "  --shot-scale N         pixel scale of the saved screenshot (default 2)\n");
}

}  // namespace

int main(int argc, char* argv[]) {
    shatter::Options opt;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        const char* next = i + 1 < argc ? argv[i + 1] : nullptr;
        if (a == "--scale" && next) {
            opt.scale = std::atoi(next);
            ++i;
        } else if (a == "--screenshot" && next) {
            opt.screenshot = next;
            ++i;
        } else if (a == "--scene" && next) {
            opt.scene = next;
            ++i;
        } else if (a == "--level" && next) {
            opt.level = std::atoi(next);
            ++i;
        } else if (a == "--time" && next) {
            opt.seconds = float(std::atof(next));
            ++i;
        } else if (a == "--seed" && next) {
            opt.seed = std::strtoull(next, nullptr, 10);
            ++i;
        } else if (a == "--shot-scale" && next) {
            opt.shotScale = std::atoi(next);
            ++i;
        } else if (a == "--help" || a == "-h") {
            usage();
            return 0;
        }
    }
    shatter::Game game;
    return game.run(opt);
}
