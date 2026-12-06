#pragma once

#include <cstdint>

#include "gfx/canvas.h"

// Procedural art. Nothing here touches SDL; everything is drawn into a
// Canvas (through a Pen) or straight into an ARGB pixel buffer.
namespace shatter::art {

constexpr int kThemeCount = 6;  // field backdrops, one per level in turn

RGBA glassColor(int index);  // the nine brick colours, in level-code order "wcgyormpb"
RGBA silverColor();
RGBA powerColor(int power);  // capsule colour by Power: cool colours help, warm ones hurt

// Pens below use pixels as units unless noted.
void glassBrick(const Pen& p, RGBA color);   // 32 x 12
void silverBrick(const Pen& p, int damage);  // 32 x 12; damage 0..2 adds cracks
void steelBrick(const Pen& p);               // 32 x 12
void brickMask(const Pen& p);                // 32 x 12 white silhouette (hit flash, shadow)
void paddle(const Pen& p, float w, float h);
void capsule(const Pen& p, RGBA color, float phase);  // 21 x 11; phase 0..1 rolls the stripes round
void ball(const Pen& p);                     // unit square
void glow(const Pen& p);                     // unit square: soft white light
void panel(const Pen& p);                    // 24 x 24 box for nine-slice scaling

// Everything around the field on a 640 x 360 screen: the side panels and the
// metal walls. Transparent where the field shows through.
void chrome(const Pen& p, int fieldX, int fieldY, int fieldW, int fieldH);

// The field's background, w*h opaque ARGB pixels.
void backdrop(uint32_t* px, int w, int h, int theme);

// Text in gem cells, one per font pixel, shaded along a rainbow from hue0 to
// hue1. Units are font pixels; the text fills (length * 6) x 8 units with its shadow.
void logo(const Pen& p, const char* text, float hue0, float hue1);

void icon(const Pen& p, bool background);  // unit square

}  // namespace shatter::art
