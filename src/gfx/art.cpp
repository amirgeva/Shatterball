#include "gfx/art.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "gfx/font.h"

namespace shatter::art {
namespace {

constexpr float kPi = 3.14159265f;

RGBA shade(RGBA c, float k) { return RGBA{c.r * k, c.g * k, c.b * k, c.a}; }
RGBA tint(RGBA c, float t) { return mix(c, RGBA{1.f, 1.f, 1.f, c.a}, t); }

RGBA hsv(float h, float s, float v) {
    h -= std::floor(h);
    const float i = std::floor(h * 6.f), f = h * 6.f - i;
    const float p = v * (1.f - s), q = v * (1.f - s * f), t = v * (1.f - s * (1.f - f));
    switch (int(i) % 6) {
        case 0: return {v, t, p, 1.f};
        case 1: return {q, v, p, 1.f};
        case 2: return {p, v, t, 1.f};
        case 3: return {p, q, v, 1.f};
        case 4: return {t, p, v, 1.f};
        default: return {v, p, q, 1.f};
    }
}

uint32_t pack(RGBA c) {
    auto ch = [](float v) { return uint32_t(std::lround(clamp01(v) * 255.f)); };
    return 0xFF000000u | (ch(c.r) << 16) | (ch(c.g) << 8) | ch(c.b);
}

float segDist(float x, float y, float ax, float ay, float bx, float by) {
    const float dx = bx - ax, dy = by - ay;
    const float t = std::clamp(((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy), 0.f, 1.f);
    const float ex = x - (ax + dx * t), ey = y - (ay + dy * t);
    return std::sqrt(ex * ex + ey * ey);
}

// A dark crack through a brick face: a polyline of n points.
void crack(const Pen& p, const float* pts, int n) {
    for (int i = 0; i + 1 < n; ++i) {
        const float ax = pts[2 * i], ay = pts[2 * i + 1], bx = pts[2 * i + 2], by = pts[2 * i + 3];
        p.fill(std::min(ax, bx) - 1.f, std::min(ay, by) - 1.f, std::max(ax, bx) + 1.f, std::max(ay, by) + 1.f,
               [=](float x, float y) {
                   return segDist(x, y, ax, ay, bx, by) <= 0.45f && inRoundRect(x, y, 1.f, 1.f, 31.f, 11.f, 1.6f);
               },
               solid(rgb(0x1C222C, 0.85f)));
    }
}

// Anti-aliased line intensity for a distance d (px) from a line of the given half width.
float lineAA(float d, float halfWidth) { return clamp01(halfWidth + 0.5f - d); }

// Distance from s to the nearest multiple of period.
float nearestLine(float s, float period) { return std::fabs(s - period * std::round(s / period)); }

}  // namespace

RGBA glassColor(int index) {
    static const uint32_t kColors[9] = {0xE6ECF5, 0x37D0EC, 0x4FD66A, 0xF5CF38, 0xFF9638,
                                        0xF0474F, 0xFF69B0, 0xA368FF, 0x4B7BFF};
    return rgb(kColors[std::clamp(index, 0, 8)]);
}

RGBA silverColor() { return rgb(0xC3CBD6); }

RGBA powerColor(int power) {
    // Wide, Narrow, Triple, Slow, Fast, Catch.
    static const uint32_t kColors[6] = {0x3CCB5A, 0xEE3E48, 0xA860FF, 0x3F6FFF, 0xFF7E1F, 0x2FD3E8};
    return rgb(kColors[std::clamp(power, 0, 5)]);
}

// ---------------------------------------------------------------- bricks

void glassBrick(const Pen& p, RGBA c) {
    p.roundRect(0.f, 0.f, 32.f, 12.f, 2.2f, solid(shade(c, 0.38f)));
    p.roundRect(1.f, 1.f, 31.f, 11.f, 1.6f, VGrad{1.f, 11.f, tint(c, 0.3f), shade(c, 0.78f)});
    p.rect(2.f, 1.5f, 30.f, 3.f, solid(rgb(0xFFFFFF, 0.38f)));    // top bevel
    p.rect(2.f, 9.5f, 30.f, 10.5f, solid(rgb(0x000000, 0.16f)));  // bottom bevel
    // Glints: two thin diagonal streaks across the glass.
    auto streak = [&](float u0, float u1, float a) {
        p.fill(1.f, 1.f, 31.f, 11.f,
               [=](float x, float y) {
                   const float u = x + (y - 6.f) * 0.9f;
                   return u > u0 && u < u1 && inRoundRect(x, y, 1.5f, 1.5f, 30.5f, 10.5f, 1.2f);
               },
               solid(rgb(0xFFFFFF, a)));
    };
    streak(5.f, 8.f, 0.3f);
    streak(9.5f, 10.7f, 0.25f);
}

void silverBrick(const Pen& p, int damage) {
    p.roundRect(0.f, 0.f, 32.f, 12.f, 2.2f, solid(rgb(0x39414E)));
    p.roundRect(1.f, 1.f, 31.f, 11.f, 1.6f, [](float, float y) {
        // Polished metal: bright top, a dark band, a bright lower lip.
        if (y < 5.f) return mix(rgb(0xF4F7FB), rgb(0xA9B3C1), clamp01((y - 1.f) / 4.f));
        return mix(rgb(0x8F9AAA), rgb(0xCDD4DE), clamp01((y - 5.f) / 6.f));
    });
    p.rect(3.f, 2.f, 29.f, 2.6f, solid(rgb(0xFFFFFF, 0.7f)));
    if (damage >= 1) {
        const float a[] = {15.f, 1.f, 17.f, 4.5f, 14.f, 7.5f, 16.5f, 11.f};
        crack(p, a, 4);
    }
    if (damage >= 2) {
        const float b[] = {26.f, 1.f, 23.5f, 4.f, 27.f, 7.5f, 25.f, 11.f};
        crack(p, b, 4);
        const float c[] = {6.f, 11.f, 8.5f, 7.f, 5.f, 3.5f};
        crack(p, c, 3);
        const float d[] = {17.f, 4.5f, 21.f, 6.f};
        crack(p, d, 2);
    }
}

void steelBrick(const Pen& p) {
    p.roundRect(0.f, 0.f, 32.f, 12.f, 2.2f, solid(rgb(0x10141B)));
    p.roundRect(1.f, 1.f, 31.f, 11.f, 1.6f, [](float x, float y) {
        RGBA c = mix(rgb(0x6B7685), rgb(0x2B323D), clamp01((y - 1.f) / 10.f));
        if (std::fmod(x + y, 6.f) < 3.f) c = shade(c, 0.86f);  // tread-plate stripes
        return c;
    });
    p.rect(2.f, 1.5f, 30.f, 2.3f, solid(rgb(0xFFFFFF, 0.3f)));
    for (float rx : {4.5f, 27.5f}) {
        p.circle(rx, 6.f, 1.7f, solid(rgb(0x14181F)));
        p.circle(rx, 6.f, 1.3f, Radial{rx - 0.5f, 5.5f, 1.8f, rgb(0xE2E8F0), rgb(0x59636F)});
    }
}

void brickMask(const Pen& p) { p.roundRect(0.f, 0.f, 32.f, 12.f, 2.2f, solid(rgb(0xFFFFFF))); }

// ---------------------------------------------------------------- paddle, ball, capsules

void paddle(const Pen& p, float w, float h) {
    const float r = h * 0.5f, e = 0.6f;
    const float cap = std::min(w * 0.25f, h * 1.15f);
    p.roundRect(0.f, 0.f, w, h, r, solid(rgb(0x121826)));
    auto body = [=](float x, float y) { return inRoundRect(x, y, e, e, w - e, h - e, r - e); };
    p.fill(0.f, 0.f, w, h, body, VGrad{0.f, h, rgb(0xE6EDF8), rgb(0x3A4A68)});
    // Glowing ends.
    p.fill(0.f, 0.f, w, h, [=](float x, float y) { return body(x, y) && (x < cap || x > w - cap); },
           VGrad{0.f, h, rgb(0xFFC27A), rgb(0xC4301E)});
    p.rect(cap, e + 0.3f, cap + 0.6f, h - e - 0.3f, solid(rgb(0x121826, 0.85f)));
    p.rect(w - cap - 0.6f, e + 0.3f, w - cap, h - e - 0.3f, solid(rgb(0x121826, 0.85f)));
    // A light strip along the middle and a sheen on top.
    p.rect(cap + 1.4f, h * 0.42f, w - cap - 1.4f, h * 0.6f, solid(rgb(0x7DEBFF, 0.95f)));
    p.rect(r, e + 0.2f, w - r, e + 1.f, solid(rgb(0xFFFFFF, 0.5f)));
}

void ball(const Pen& p) { p.circle(0.5f, 0.5f, 0.42f, Radial{0.38f, 0.34f, 0.6f, rgb(0xFFFFFF), rgb(0x86A2D6)}); }

void glow(const Pen& p) {
    p.circle(0.5f, 0.5f, 0.5f, [](float x, float y) {
        const float d = std::min(1.f, std::hypot(x - 0.5f, y - 0.5f) * 2.f);
        return rgb(0xFFFFFF, (1.f - d) * (1.f - d));
    });
}

// A pill with metal end caps. The coloured middle is shaded as a cylinder
// with two light bands that move round as phase goes from 0 to 1.
void capsule(const Pen& p, RGBA c, float phase) {
    const float W = 21.f, H = 11.f, R = H * 0.5f, e = 0.7f;
    p.roundRect(0.f, 0.f, W, H, R, solid(rgb(0x0A0C14, 0.95f)));
    p.fill(0.f, 0.f, W, H, [=](float x, float y) { return inRoundRect(x, y, e, e, W - e, H - e, R - e); },
           [=](float x, float y) {
               const float v = std::clamp((y - R) / (R - e), -0.999f, 0.999f);
               const float ang = std::asin(v);  // around the long axis
               const float light = 0.5f + 0.5f * std::cos(ang + 0.45f);
               const bool cap = x < 4.5f || x > W - 4.5f;
               RGBA col = shade(cap ? rgb(0xD9E0EA) : c, 0.45f + 0.65f * light);
               const float band = std::fmod(ang / kPi + 0.5f + phase + 4.f, 0.5f);
               if (!cap && band < 0.11f) col = tint(col, 0.35f);
               return col;
           });
    p.roundRect(4.5f, 1.6f, W - 4.5f, 2.6f, 0.5f, solid(rgb(0xFFFFFF, 0.45f)));
}

void panel(const Pen& p) {
    p.roundRect(0.f, 0.f, 24.f, 24.f, 7.f, solid(rgb(0x6C7FB8, 0.95f)));
    p.roundRect(1.5f, 1.5f, 22.5f, 22.5f, 5.5f, VGrad{0.f, 24.f, rgb(0x1C2340, 0.96f), rgb(0x0E1222, 0.96f)});
}

// ---------------------------------------------------------------- screen

void chrome(const Pen& p, int fieldX, int fieldY, int fieldW, int fieldH) {
    const float x0 = float(fieldX), y0 = float(fieldY), x1 = float(fieldX + fieldW), y1 = float(fieldY + fieldH);
    const float t = 8.f;  // wall thickness
    const VGrad bg{0.f, 360.f, rgb(0x171B2E), rgb(0x0A0C16)};
    p.rect(0.f, 0.f, x0 - t, 360.f, bg);
    p.rect(x1 + t, 0.f, 640.f, 360.f, bg);
    p.rect(x0 - t, 0.f, x1 + t, y0 - t, bg);

    // Inset boxes for the HUD.
    auto inset = [&](float a, float b) {
        p.roundRect(a, y0 - t, b, 354.f, 6.f, solid(rgb(0x2A3150)));
        p.roundRect(a + 1.f, y0 - t + 1.f, b - 1.f, 353.f, 5.f, VGrad{0.f, 360.f, rgb(0x161A2D), rgb(0x0E1020)});
    };
    inset(6.f, x0 - t - 4.f);
    inset(x1 + t + 4.f, 634.f);

    // The walls: metal pipes, shaded across their thickness.
    const RGBA dark = rgb(0x262E47), light = rgb(0xA9B8D8);
    auto across = [=](float u) { return mix(dark, light, std::pow(std::sin(kPi * clamp01(u)), 0.7f)); };
    p.rect(x0 - t, y0 - t, x0, 360.f, [=](float x, float) { return across((x - (x0 - t)) / t); });
    p.rect(x1, y0 - t, x1 + t, 360.f, [=](float x, float) { return across((x - x1) / t); });
    p.rect(x0 - t, y0 - t, x1 + t, y0, [=](float, float y) { return across((y - (y0 - t)) / t); });

    // Collars along the pipes.
    const RGBA cDark = rgb(0x3A4566), cLight = rgb(0xE3EAF7);
    for (float y = y0 + 40.f; y < 350.f; y += 64.f) {
        for (float cx : {x0 - t * 0.5f, x1 + t * 0.5f}) {
            const float a = cx - t * 0.5f - 1.f;
            p.roundRect(a, y, a + t + 2.f, y + 4.f, 1.f, [=](float x, float) {
                return mix(cDark, cLight, std::pow(std::sin(kPi * clamp01((x - a) / (t + 2.f))), 0.6f));
            });
        }
    }
    const float mid = (x0 + x1) * 0.5f;
    for (int k = -2; k <= 2; ++k) {
        const float x = mid + 80.f * float(k) - 2.f, a = y0 - t - 1.f;
        p.roundRect(x, a, x + 4.f, a + t + 2.f, 1.f, [=](float, float y) {
            return mix(cDark, cLight, std::pow(std::sin(kPi * clamp01((y - a) / (t + 2.f))), 0.6f));
        });
    }

    // Corner blocks with a bolt.
    for (float cx : {x0 - t * 0.5f, x1 + t * 0.5f}) {
        const float cy = y0 - t * 0.5f;
        p.roundRect(cx - 7.f, cy - 7.f, cx + 7.f, cy + 7.f, 2.5f, solid(rgb(0x1A2034)));
        p.roundRect(cx - 6.f, cy - 6.f, cx + 6.f, cy + 6.f, 2.f, VGrad{cy - 6.f, cy + 6.f, cLight, cDark});
        p.circle(cx, cy, 2.f, Radial{cx - 0.6f, cy - 0.6f, 2.5f, rgb(0xFFFFFF), rgb(0x4A5678)});
    }

    // The soft shadow the walls cast into the field.
    p.rect(x0, y0, x0 + 6.f, y1, HGrad{x0, x0 + 6.f, rgb(0x000000, 0.35f), rgb(0x000000, 0.f)});
    p.rect(x1 - 6.f, y0, x1, y1, HGrad{x1 - 6.f, x1, rgb(0x000000, 0.f), rgb(0x000000, 0.35f)});
    p.rect(x0, y0, x1, y0 + 6.f, VGrad{y0, y0 + 6.f, rgb(0x000000, 0.35f), rgb(0x000000, 0.f)});
}

void backdrop(uint32_t* px, int w, int h, int theme) {
    struct Theme {
        uint32_t top, bottom, line;
    };
    static const Theme kThemes[kThemeCount] = {
        {0x101A3A, 0x060914, 0x4466BB},  // navy, triangle lattice
        {0x22113A, 0x0B0617, 0x8A55D6},  // purple, diamonds
        {0x0A2A30, 0x041214, 0x33A6B0},  // teal, circuit grid
        {0x2E0F1C, 0x10050A, 0xC04A68},  // crimson, rings
        {0x0E2A1A, 0x04100A, 0x48B070},  // green, dots
        {0x1D1838, 0x0A0817, 0xD0A848},  // indigo, rays
    };
    const int th = ((theme % kThemeCount) + kThemeCount) % kThemeCount;
    const RGBA top = rgb(kThemes[th].top), bottom = rgb(kThemes[th].bottom), line = rgb(kThemes[th].line);
    const float W = float(w), H = float(h);
    const float s60 = 0.8660254f;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const float fx = float(x) + 0.5f, fy = float(y) + 0.5f;
            float p = 0.f;
            switch (th) {
                case 0:
                    p = std::max({lineAA(nearestLine(fy, 24.f * s60), 0.35f),
                                  lineAA(nearestLine(fx * s60 + fy * 0.5f, 24.f * s60), 0.35f),
                                  lineAA(nearestLine(-fx * s60 + fy * 0.5f, 24.f * s60), 0.35f)});
                    break;
                case 1:
                    p = std::max(lineAA(nearestLine(fx + fy, 32.f) * 0.7071f, 0.35f),
                                 lineAA(nearestLine(fx - fy, 32.f) * 0.7071f, 0.35f));
                    break;
                case 2: {
                    const float gx = nearestLine(fx, 32.f), gy = nearestLine(fy, 24.f);
                    p = std::max(lineAA(gx, 0.3f), lineAA(gy, 0.3f)) * 0.7f;
                    p = std::max(p, lineAA(std::hypot(gx, gy), 1.6f));
                    break;
                }
                case 3:
                    p = lineAA(nearestLine(std::hypot(fx - W * 0.5f, fy + 40.f), 18.f), 0.4f);
                    break;
                case 4: {
                    const float ox = (int(std::floor(fy / 16.f)) & 1) ? 8.f : 0.f;
                    p = lineAA(std::hypot(nearestLine(fx + ox, 16.f), nearestLine(fy, 16.f)), 1.3f);
                    break;
                }
                default: {
                    const float dx = fx - W * 0.5f, dy = fy - (H + 60.f);
                    const float r = std::hypot(dx, dy), a = std::atan2(dx, -dy);
                    p = lineAA(r * nearestLine(a, kPi / 40.f), 0.45f);
                    break;
                }
            }
            RGBA c = mix(top, bottom, fy / H);
            c = mix(c, line, p * 0.2f);
            // A faint rainbow beam slanting across, like light through a prism.
            const float u = fx * 0.5f + fy - H * 0.62f;
            c = mix(c, hsv(0.55f + 0.5f * fx / W, 0.55f, 1.f), std::exp(-u * u / (2.f * 34.f * 34.f)) * 0.09f);
            const float vx = fx / W - 0.5f, vy = fy / H - 0.5f;
            c = shade(c, 1.f - 0.3f * std::min(1.f, (vx * vx + vy * vy) * 1.4f));
            px[size_t(y) * size_t(w) + size_t(x)] = pack(c);
        }
    }
}

void logo(const Pen& p, const char* text, float hue0, float hue1) {
    const int n = int(std::strlen(text));
    const float span = std::max(1.f, float(n * font::kAdvance - 1));
    for (int pass = 0; pass < 2; ++pass) {
        for (int i = 0; i < n; ++i) {
            const char* const* rows = font::glyph(text[i]);
            if (!rows) continue;
            for (int gy = 0; gy < font::kGlyphH; ++gy) {
                for (int gx = 0; gx < font::kGlyphW; ++gx) {
                    if (rows[gy][gx] != '#') continue;
                    const float x = float(i * font::kAdvance + gx), y = float(gy);
                    if (pass == 0) {
                        p.roundRect(x + 0.35f, y + 0.4f, x + 1.35f, y + 1.4f, 0.25f, solid(rgb(0x04050B, 0.8f)));
                        continue;
                    }
                    const RGBA base = hsv(hue0 + (hue1 - hue0) * (x + 0.5f) / span, 0.7f, 1.f);
                    p.roundRect(x + 0.05f, y + 0.05f, x + 0.95f, y + 0.95f, 0.22f,
                                VGrad{y, y + 1.f, tint(base, 0.6f), shade(base, 0.72f)});
                    p.rect(x + 0.2f, y + 0.14f, x + 0.6f, y + 0.32f, solid(rgb(0xFFFFFF, 0.6f)));
                }
            }
        }
    }
}

void icon(const Pen& p, bool background) {
    if (background) p.roundRect(0.02f, 0.02f, 0.98f, 0.98f, 0.2f, VGrad{0.f, 1.f, rgb(0x1E2A58), rgb(0x080B1A)});
    const int colors[3] = {5, 3, 1};  // red, yellow, cyan rows
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) {
            const float x0 = 0.13f + float(c) * 0.25f, y0 = 0.14f + float(r) * 0.125f;
            const RGBA col = glassColor(colors[r]);
            p.roundRect(x0, y0, x0 + 0.235f, y0 + 0.105f, 0.025f,
                        VGrad{y0, y0 + 0.105f, tint(col, 0.35f), shade(col, 0.75f)});
        }
    }
    p.circle(0.6f, 0.63f, 0.13f, [](float x, float y) {
        const float d = std::min(1.f, std::hypot(x - 0.6f, y - 0.63f) / 0.13f);
        return rgb(0xBFE6FF, 0.5f * (1.f - d) * (1.f - d));
    });
    p.circle(0.6f, 0.63f, 0.06f, Radial{0.585f, 0.615f, 0.075f, rgb(0xFFFFFF), rgb(0x9DB8E6)});
    const float x0 = 0.24f, x1 = 0.76f, y0 = 0.8f, y1 = 0.88f;
    p.roundRect(x0, y0, x1, y1, 0.04f, VGrad{y0, y1, rgb(0xE6EDF8), rgb(0x3A4A68)});
    const VGrad ends{y0, y1, rgb(0xFFC27A), rgb(0xC4301E)};
    p.fill(x0, y0, x1, y1, [=](float x, float y) {
        return inRoundRect(x, y, x0, y0, x1, y1, 0.04f) && (x < x0 + 0.09f || x > x1 - 0.09f);
    }, ends);
}

}  // namespace shatter::art
