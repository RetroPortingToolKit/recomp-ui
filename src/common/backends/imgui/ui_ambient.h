// ui_ambient.h -- the living background behind the launcher and the in-game
// menu: drifting motes on a slowly turning current of air, light shafts that
// sway, fireflies that blink and wander, all reacting softly to the pointer.
//
// Nothing here is a canned animation. Every mote follows a curl-noise flow
// field (the curl of a smooth 3D noise is divergence-free, so the motion
// swirls like air or water instead of drifting in straight lines), and the
// field itself evolves with time. Motes that pass through a light shaft catch
// the light. Fireflies blink in a firefly's rhythm (a slow swell, a short
// hold, a longer fade, then a dark pause of random length), wander on their
// own noise, come closer to a pointer that rests and scatter from one that
// darts. A click sends a ripple through the motes.
//
// A title chooses its look in theme_game.ini [ambient] (see
// launcher_theme_overrides.h): canopy, motes, embers, snow or none. The same
// code then gives every recomp its own feel from the same parts.
//
// Public Dear ImGui API only; draws on whatever ImDrawList it is given.
#pragma once

#include "imgui.h"
#include "ui_motion.h"   // reduced motion holds the field still

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <vector>

namespace ui_ambient {

enum class Preset { None, Motes, Canopy, Embers, Snow };

struct Style {
    Preset preset = Preset::Motes;
    float density = 1.0f;                     // 0..2: how many of everything
    ImVec4 mote = ImVec4(1, 1, 1, 1);         // motes (pollen, dust, embers, snow)
    ImVec4 glow = ImVec4(1, 0.9f, 0.4f, 1);   // fireflies and sparks
    ImVec4 beam = ImVec4(1, 0.95f, 0.8f, 1);  // light shafts
    // The canopy's hour: -1 follows the local clock, 0..24 holds that hour.
    float hour = -1.0f;
};

// The light through the canopy at an hour of the day: how strong the shafts
// are, which way they lean (the sun crossing from east to west), their tint,
// and how many fireflies are out.
struct Daylight { float beam, lean, flies, motes; ImVec4 tint; };

inline Daylight daylight_at(float h) {
    struct Key { float h; Daylight d; };
    static const Key keys[] = {
        {0.0f,  {0.12f,  0.00f, 1.00f, 0.60f, ImVec4(0.72f, 0.82f, 1.00f, 1)}},   // night: moonlight
        {5.5f,  {0.22f,  0.30f, 0.80f, 0.75f, ImVec4(0.88f, 0.84f, 1.00f, 1)}},   // before dawn
        {7.0f,  {0.85f,  0.50f, 0.25f, 1.00f, ImVec4(1.00f, 0.80f, 0.52f, 1)}},   // dawn: low gold
        {10.0f, {0.95f,  0.30f, 0.15f, 0.95f, ImVec4(1.00f, 0.95f, 0.80f, 1)}},   // morning
        {13.0f, {1.00f,  0.05f, 0.10f, 0.85f, ImVec4(1.00f, 1.00f, 0.95f, 1)}},   // noon: high, pale
        {16.5f, {0.95f, -0.30f, 0.20f, 0.95f, ImVec4(1.00f, 0.90f, 0.70f, 1)}},   // afternoon
        {19.0f, {0.70f, -0.50f, 0.70f, 1.00f, ImVec4(1.00f, 0.62f, 0.42f, 1)}},   // dusk: amber
        {21.0f, {0.25f, -0.20f, 1.00f, 0.80f, ImVec4(0.80f, 0.80f, 1.00f, 1)}},   // evening
        {24.0f, {0.12f,  0.00f, 1.00f, 0.60f, ImVec4(0.72f, 0.82f, 1.00f, 1)}},
    };
    h = std::fmod(std::fmod(h, 24.0f) + 24.0f, 24.0f);
    int i = 0;
    while (i < 7 && h >= keys[i + 1].h) ++i;
    const Key &a = keys[i], &b = keys[i + 1];
    float u = (h - a.h) / (b.h - a.h);
    u = u * u * (3.0f - 2.0f * u);
    auto mix = [u](float x, float y) { return x + (y - x) * u; };
    Daylight d;
    d.beam = mix(a.d.beam, b.d.beam);
    d.lean = mix(a.d.lean, b.d.lean);
    d.flies = mix(a.d.flies, b.d.flies);
    d.motes = mix(a.d.motes, b.d.motes);
    d.tint = ImVec4(mix(a.d.tint.x, b.d.tint.x), mix(a.d.tint.y, b.d.tint.y),
                    mix(a.d.tint.z, b.d.tint.z), 1.0f);
    return d;
}

// The local time of day as a fraction of hours (14.5 = 2:30 pm).
inline float local_hour() {
    const std::time_t now = std::time(nullptr);
    std::tm t{};
#if defined(_WIN32)
    localtime_s(&t, &now);
#else
    localtime_r(&now, &t);
#endif
    return (float)t.tm_hour + (float)t.tm_min / 60.0f + (float)t.tm_sec / 3600.0f;
}

inline Preset preset_from_name(const char *name) {
    if (!name || !*name) return Preset::Motes;
    auto is = [&](const char *s) {
        const char *a = name;
        for (; *a && *s; ++a, ++s)
            if ((*a | 0x20) != (*s | 0x20)) return false;
        return !*a && !*s;
    };
    if (is("none") || is("off")) return Preset::None;
    if (is("canopy")) return Preset::Canopy;
    if (is("embers")) return Preset::Embers;
    if (is("snow")) return Preset::Snow;
    return Preset::Motes;
}

// ---------------------------------------------------------------- noise --
// Classic 3D gradient noise (Perlin, improved), from a fixed permutation, so
// the same field reads the same on every machine.
class Noise {
public:
    Noise() {
        uint32_t s = 0x9E3779B9u;
        for (int i = 0; i < 256; ++i) p_[i] = (uint8_t)i;
        for (int i = 255; i > 0; --i) {
            s = s * 1664525u + 1013904223u;
            const int j = (int)((s >> 8) % (uint32_t)(i + 1));
            std::swap(p_[i], p_[j]);
        }
        for (int i = 0; i < 256; ++i) p_[256 + i] = p_[i];
    }
    float operator()(float x, float y, float z) const {
        const int X = (int)std::floor(x) & 255, Y = (int)std::floor(y) & 255,
                  Z = (int)std::floor(z) & 255;
        x -= std::floor(x); y -= std::floor(y); z -= std::floor(z);
        const float u = fade(x), v = fade(y), w = fade(z);
        const int A = p_[X] + Y, AA = p_[A] + Z, AB = p_[A + 1] + Z;
        const int B = p_[X + 1] + Y, BA = p_[B] + Z, BB = p_[B + 1] + Z;
        return lerp(w,
            lerp(v, lerp(u, grad(p_[AA], x, y, z), grad(p_[BA], x - 1, y, z)),
                    lerp(u, grad(p_[AB], x, y - 1, z), grad(p_[BB], x - 1, y - 1, z))),
            lerp(v, lerp(u, grad(p_[AA + 1], x, y, z - 1), grad(p_[BA + 1], x - 1, y, z - 1)),
                    lerp(u, grad(p_[AB + 1], x, y - 1, z - 1),
                         grad(p_[BB + 1], x - 1, y - 1, z - 1))));
    }

private:
    uint8_t p_[512];
    static float fade(float t) { return t * t * t * (t * (t * 6 - 15) + 10); }
    static float lerp(float t, float a, float b) { return a + t * (b - a); }
    static float grad(int h, float x, float y, float z) {
        h &= 15;
        const float u = h < 8 ? x : y, v = h < 4 ? y : (h == 12 || h == 14 ? x : z);
        return ((h & 1) ? -u : u) + ((h & 2) ? -v : v);
    }
};

// ---------------------------------------------------------------- field --
class Field {
public:
    // Advance the simulation one frame over the rectangle [origin, origin+size).
    // `pointer` is the mouse in the same space (FLT_MAX when there is none).
    void step(ImVec2 origin, ImVec2 size, const Style &style, ImVec2 pointer, float dt) {
        if (size.x < 2.0f || size.y < 2.0f) return;
        dt = std::clamp(dt, 0.0f, 0.05f);
        const bool resized = std::fabs(size.x - size_.x) > 1.0f || std::fabs(size.y - size_.y) > 1.0f;
        if (style.preset != style_.preset || std::fabs(style.density - style_.density) > 0.01f ||
            !seeded_) {
            origin_ = origin; size_ = size; style_ = style;
            seed();
        } else if (resized || origin.x != origin_.x || origin.y != origin_.y) {
            // A resize (or a window dragged while sizing): every mote and
            // firefly keeps its place relative to the window, rather than the
            // whole scene being thrown again.
            const float sx = size.x / std::max(size_.x, 1.0f), sy = size.y / std::max(size_.y, 1.0f);
            auto remap = [&](ImVec2 &p) {
                p = ImVec2(origin.x + (p.x - origin_.x) * sx, origin.y + (p.y - origin_.y) * sy);
            };
            for (Mote &m : motes_) remap(m.p);
            for (Fly &f : flies_) remap(f.p);
            for (Spark &sp : sparks_) remap(sp.p);
            for (Ripple &r : ripples_) remap(r.at);
            scale_ = std::max(0.6f, std::min(size.x, size.y) / 720.0f);
        }
        origin_ = origin; size_ = size; style_ = style;
        if (style.preset == Preset::None) return;
        // The hour: re-read the clock every few seconds.
        clock_check_ -= dt;
        if (clock_check_ <= 0.0f || style.hour >= 0.0f) {
            hour_ = style.hour >= 0.0f ? style.hour : local_hour();
            clock_check_ = 5.0f;
        }
        day_ = style.preset == Preset::Canopy ? daylight_at(hour_)
                                              : Daylight{1.0f, 0.0f, 1.0f, 1.0f, ImVec4(1, 1, 1, 1)};
        // Reduced motion: the scene holds still, a painting of this moment.
        if (ui_motion::reduced()) return;
        time_ += dt;
        scale_ = std::max(0.6f, std::min(size.x, size.y) / 720.0f);

        // The pointer: how far it moved, and for how long it has rested.
        const bool has_pointer = pointer.x > -1e6f && pointer.x < 1e6f &&
                                 pointer.y > -1e6f && pointer.y < 1e6f;
        if (has_pointer && have_last_pointer_) {
            const float dx = pointer.x - last_pointer_.x, dy = pointer.y - last_pointer_.y;
            const float speed = std::sqrt(dx * dx + dy * dy) / std::max(dt, 1e-4f);
            pointer_speed_ += (speed - pointer_speed_) * (1.0f - std::exp(-8.0f * dt));
            rest_ = speed < 40.0f * scale_ ? rest_ + dt : 0.0f;
        } else {
            pointer_speed_ = 0.0f;
            rest_ = 0.0f;
        }
        have_last_pointer_ = has_pointer;
        last_pointer_ = pointer;

        step_motes(dt, has_pointer, pointer);
        step_flies(dt, has_pointer, pointer);
        step_sparks(dt);
        for (Ripple &r : ripples_) r.age += dt;
        ripples_.erase(std::remove_if(ripples_.begin(), ripples_.end(),
                                      [](const Ripple &r) { return r.age > 1.6f; }),
                       ripples_.end());
        attract_w_ *= std::exp(-6.0f * dt);   // an attractor lasts while it is renewed
    }

    // The far layers: light shafts, motes and fireflies behind the interface.
    // `beams` scales the light shafts on their own (softer over a game).
    void draw_back(ImDrawList *dl, float alpha = 1.0f, float beams = 1.0f) const {
        if (style_.preset == Preset::None || alpha <= 0.0f) return;
        if (style_.preset == Preset::Canopy) draw_beams(dl, alpha * beams);
        for (const Ripple &r : ripples_) draw_ripple(dl, r, alpha);
        draw_motes(dl, 0.0f, kNear, alpha);
        draw_flies(dl, false, alpha);
        draw_sparks(dl, alpha);
    }

    // The near layer: a few motes and fireflies in front of the interface,
    // fainter, so the page sits inside the air rather than under it.
    void draw_front(ImDrawList *dl, float alpha = 0.55f) const {
        if (style_.preset == Preset::None || alpha <= 0.0f) return;
        draw_motes(dl, kNear, 1.01f, alpha);
        draw_flies(dl, true, alpha);
    }

    // A click: a ring of air pushes the motes outward.
    void ripple(ImVec2 at, float strength = 1.0f) {
        if (style_.preset == Preset::None || ui_motion::reduced()) return;
        ripples_.push_back(Ripple{at, 0.0f, strength});
        const float reach = 170.0f * scale_ * std::sqrt(strength);
        for (Mote &m : motes_) {
            const float dx = m.p.x - at.x, dy = m.p.y - at.y;
            const float d = std::sqrt(dx * dx + dy * dy);
            if (d > reach || d < 1e-3f) continue;
            const float k = (1.0f - d / reach) * 260.0f * scale_ * strength;
            m.v.x += dx / d * k; m.v.y += dy / d * k;
        }
    }

    // A burst of sparks, for a moment worth marking.
    void burst(ImVec2 at, int count, float speed = 1.0f) {
        if (style_.preset == Preset::None || ui_motion::reduced()) return;
        for (int i = 0; i < count; ++i) {
            const float a = rnd() * 6.2831853f, s = (60.0f + rnd() * 140.0f) * scale_ * speed;
            Spark sp;
            sp.p = at;
            sp.v = ImVec2(std::cos(a) * s, std::sin(a) * s - 30.0f * scale_);
            sp.life = sp.max_life = 0.7f + rnd() * 0.9f;
            sp.size = (1.2f + rnd() * 1.6f) * scale_;
            sparks_.push_back(sp);
        }
        ripple(at, 0.6f);
    }

    // While called each frame, fireflies come to circle `at` (a hovered
    // primary button, say).
    void attract(ImVec2 at, float strength = 1.0f) {
        attract_ = at;
        attract_w_ = std::max(attract_w_, std::clamp(strength, 0.0f, 1.0f));
    }

    bool active() const { return style_.preset != Preset::None; }

private:
    static constexpr float kNear = 0.88f;   // depth from which a mote is "near"

    struct Mote { ImVec2 p, v; float depth, size, phase, twinkle; };
    struct Fly {
        ImVec2 p, v;
        float depth, seed;
        float clock, dark;      // where in its blink it is; how long the dark pause lasts
        bool front;
    };
    struct Spark { ImVec2 p, v; float life, max_life, size; };
    struct Ripple { ImVec2 at; float age, strength; };

    Noise noise_;
    Style style_;
    ImVec2 origin_{0, 0}, size_{0, 0};
    float scale_ = 1.0f, time_ = 0.0f;
    bool seeded_ = false;
    uint32_t rng_ = 0x2545F491u;
    std::vector<Mote> motes_;
    std::vector<Fly> flies_;
    std::vector<Spark> sparks_;
    std::vector<Ripple> ripples_;
    ImVec2 last_pointer_{0, 0};
    bool have_last_pointer_ = false;
    float pointer_speed_ = 0.0f, rest_ = 0.0f;
    ImVec2 attract_{0, 0};
    float attract_w_ = 0.0f;
    float hour_ = 12.0f, clock_check_ = 0.0f;
    Daylight day_{1.0f, 0.0f, 1.0f, 1.0f, ImVec4(1, 1, 1, 1)};

    float rnd() {
        rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5;
        return (float)(rng_ & 0xFFFFFF) / 16777216.0f;
    }

    // ---- preset parameters
    struct Params {
        int motes; int flies;
        float drift_x, drift_y;   // steady drift, px/s at 720 lines
        float flow;               // swirl speed
        float size_lo, size_hi;
        float alpha;
        bool beams;
    };
    Params params() const {
        switch (style_.preset) {
        case Preset::Canopy: return {170, 12, 4.0f, -5.0f, 22.0f, 0.55f, 1.5f, 0.62f, true};
        case Preset::Embers: return {90, 0, 3.0f, -34.0f, 26.0f, 0.6f, 1.6f, 0.7f, false};
        case Preset::Snow: return {130, 0, 6.0f, 26.0f, 14.0f, 0.7f, 1.8f, 0.55f, false};
        case Preset::Motes: return {110, 0, 2.0f, -3.0f, 16.0f, 0.5f, 1.3f, 0.45f, false};
        default: return {0, 0, 0, 0, 0, 0, 0, 0, false};
        }
    }

    void seed() {
        seeded_ = true;
        motes_.clear(); flies_.clear(); sparks_.clear(); ripples_.clear();
        if (style_.preset == Preset::None) return;
        scale_ = std::max(0.6f, std::min(size_.x, size_.y) / 720.0f);
        const Params pr = params();
        const float area = (size_.x * size_.y) / (1280.0f * 720.0f);
        const int nm = (int)(pr.motes * style_.density * std::clamp(area, 0.6f, 1.6f));
        for (int i = 0; i < nm; ++i) {
            Mote m;
            m.p = ImVec2(origin_.x + rnd() * size_.x, origin_.y + rnd() * size_.y);
            m.v = ImVec2(0, 0);
            m.depth = std::pow(rnd(), 1.4f);   // most far, a few near
            m.size = pr.size_lo + (pr.size_hi - pr.size_lo) * rnd();
            m.phase = rnd() * 6.2831853f;
            m.twinkle = 0.4f + rnd() * 1.4f;
            motes_.push_back(m);
        }
        // Enough fireflies for the darkest hour; daylight shows fewer.
        const int nf = (int)std::round(pr.flies * style_.density * 1.5f);
        for (int i = 0; i < nf; ++i) {
            Fly f;
            f.p = ImVec2(origin_.x + rnd() * size_.x, origin_.y + size_.y * (0.25f + 0.7f * rnd()));
            f.v = ImVec2(0, 0);
            f.depth = 0.3f + 0.7f * rnd();
            f.seed = rnd() * 100.0f;
            f.dark = 1.0f + rnd() * 4.0f;
            f.clock = rnd() * 4.0f - 1.5f;   // staggered: some already glowing
            f.front = i % 4 == 3;      // about a quarter fly in front
            flies_.push_back(f);
        }
    }

    // The flow at a point: the curl of slowly evolving noise.
    ImVec2 flow(ImVec2 p, float z) const {
        const float f = 0.0024f / scale_;
        const float e = 0.6f;
        const float x = (p.x - origin_.x) * f, y = (p.y - origin_.y) * f;
        const float n1 = noise_(x, y + e, z), n2 = noise_(x, y - e, z);
        const float n3 = noise_(x + e, y, z), n4 = noise_(x - e, y, z);
        return ImVec2((n1 - n2) / (2 * e), -(n3 - n4) / (2 * e));
    }

    // Light shafts: a few soft beams from above, leaning and swaying.
    struct Beam { float x_top, lean, w_top, w_bottom, reach, strength; };
    int beams(Beam *out) const {
        const float W = size_.x, H = size_.y;
        static const float kX[4] = {0.16f, 0.38f, 0.63f, 0.86f};
        static const float kW[4] = {0.07f, 0.11f, 0.06f, 0.09f};
        int n = 0;
        for (int i = 0; i < 4; ++i) {
            const float sway = 0.04f * std::sin(time_ * 0.07f + i * 1.7f);
            const float breathe = 0.5f + 0.5f * noise_(i * 3.1f, time_ * 0.05f, 0.5f) * 1.6f;
            Beam b;
            b.x_top = origin_.x + W * kX[i];
            b.lean = day_.lean + sway;   // horizontal run per unit of drop: the sun's angle
            b.w_top = W * kW[i] * 0.45f;
            b.w_bottom = W * kW[i] * 1.6f;
            b.reach = H * (0.75f + 0.2f * (i & 1));
            b.strength = std::clamp(breathe, 0.15f, 1.0f) * day_.beam;
            out[n++] = b;
        }
        return n;
    }

    // How much light a point gets from the beams (0..1).
    float light_at(ImVec2 p) const {
        if (style_.preset != Preset::Canopy) return 0.0f;
        Beam bs[4];
        const int n = beams(bs);
        float light = 0.0f;
        for (int i = 0; i < n; ++i) {
            const Beam &b = bs[i];
            const float t = (p.y - origin_.y) / b.reach;
            if (t < 0.0f || t > 1.0f) continue;
            const float cx = b.x_top + b.lean * (p.y - origin_.y);
            const float half = (b.w_top + (b.w_bottom - b.w_top) * t) * 0.5f;
            const float d = std::fabs(p.x - cx) / std::max(half, 1.0f);
            if (d > 1.0f) continue;
            light += (1.0f - d * d) * (1.0f - t) * b.strength;
        }
        return std::min(light, 1.0f);
    }

    void wrap(ImVec2 &p) const {
        const float m = 24.0f * scale_;
        if (p.x < origin_.x - m) p.x += size_.x + 2 * m;
        if (p.x > origin_.x + size_.x + m) p.x -= size_.x + 2 * m;
        if (p.y < origin_.y - m) p.y += size_.y + 2 * m;
        if (p.y > origin_.y + size_.y + m) p.y -= size_.y + 2 * m;
    }

    void step_motes(float dt, bool has_pointer, ImVec2 ptr) {
        const Params pr = params();
        const float z = time_ * 0.045f;
        // Gusts: the steady drift breathes in and out.
        const float gust = 1.0f + 0.6f * noise_(time_ * 0.08f, 7.3f, 1.1f);
        const float reach = 120.0f * scale_;
        const float push = (90.0f + std::min(pointer_speed_, 1500.0f) * 0.35f) * scale_;
        for (Mote &m : motes_) {
            const float speed = (0.45f + 0.75f * m.depth) * scale_;   // near moves faster
            const ImVec2 f = flow(m.p, z + m.depth * 0.7f);
            ImVec2 target(f.x * pr.flow * 2.2f * speed + pr.drift_x * gust * speed,
                          f.y * pr.flow * 2.2f * speed + pr.drift_y * gust * speed);
            if (has_pointer) {
                const float dx = m.p.x - ptr.x, dy = m.p.y - ptr.y;
                const float d = std::sqrt(dx * dx + dy * dy);
                if (d < reach && d > 1e-3f) {
                    const float k = (1.0f - d / reach);
                    target.x += dx / d * push * k * k * (0.4f + 0.6f * m.depth);
                    target.y += dy / d * push * k * k * (0.4f + 0.6f * m.depth);
                }
            }
            const float follow = 1.0f - std::exp(-1.6f * dt);
            m.v.x += (target.x - m.v.x) * follow;
            m.v.y += (target.y - m.v.y) * follow;
            m.p.x += m.v.x * dt;
            m.p.y += m.v.y * dt;
            wrap(m.p);
        }
    }

    void step_flies(float dt, bool has_pointer, ImVec2 ptr) {
        for (Fly &f : flies_) {
            // Blink: swell 0.45 s, hold 0.25 s, fade 1.1 s, dark pause.
            f.clock += dt;
            const float cycle = 0.45f + 0.25f + 1.1f + f.dark;
            if (f.clock > cycle) { f.clock -= cycle; f.dark = 0.8f + rnd() * 4.5f; }
            // Wander on its own slice of the noise.
            const float t = time_ * 0.18f + f.seed;
            ImVec2 want(noise_(t, f.seed, 0.3f) * 46.0f * scale_,
                        noise_(f.seed, t, 2.7f) * 30.0f * scale_ - 3.0f * scale_);
            // Keep to the lower three quarters, where the canopy is dark.
            const float top = origin_.y + size_.y * 0.18f;
            if (f.p.y < top) want.y += (top - f.p.y) * 0.8f;
            // Curious about a resting pointer; startled by a darting one.
            if (has_pointer) {
                const float dx = ptr.x - f.p.x, dy = ptr.y - f.p.y;
                const float d = std::sqrt(dx * dx + dy * dy);
                if (d > 1e-3f && d < 320.0f * scale_) {
                    if (pointer_speed_ > 900.0f * scale_) {
                        want.x -= dx / d * 160.0f * scale_;
                        want.y -= dy / d * 160.0f * scale_;
                    } else if (rest_ > 0.8f && d > 46.0f * scale_) {
                        const float k = std::min(1.0f, (rest_ - 0.8f) * 0.5f);
                        want.x += dx / d * 26.0f * scale_ * k;
                        want.y += dy / d * 26.0f * scale_ * k;
                    }
                }
            }
            // A hovered primary button: come and circle it.
            if (attract_w_ > 0.02f) {
                const float a = time_ * 0.6f + f.seed;
                const ImVec2 orbit(attract_.x + std::cos(a) * 90.0f * scale_,
                                   attract_.y + std::sin(a) * 34.0f * scale_);
                const float dx = orbit.x - f.p.x, dy = orbit.y - f.p.y;
                const float d = std::sqrt(dx * dx + dy * dy) + 1e-3f;
                const float pull = std::min(d, 140.0f * scale_) * attract_w_;
                want.x += dx / d * pull; want.y += dy / d * pull;
            }
            const float follow = 1.0f - std::exp(-1.2f * dt);
            f.v.x += (want.x - f.v.x) * follow;
            f.v.y += (want.y - f.v.y) * follow;
            f.p.x += f.v.x * dt;
            f.p.y += f.v.y * dt;
            wrap(f.p);
        }
    }

    void step_sparks(float dt) {
        for (Spark &s : sparks_) {
            s.life -= dt;
            const float drag = std::exp(-2.4f * dt);
            s.v.x *= drag; s.v.y = s.v.y * drag - 12.0f * scale_ * dt;   // they rise a little
            s.p.x += s.v.x * dt; s.p.y += s.v.y * dt;
        }
        sparks_.erase(std::remove_if(sparks_.begin(), sparks_.end(),
                                     [](const Spark &s) { return s.life <= 0.0f; }),
                      sparks_.end());
    }

    // ---- drawing
    static ImU32 rgba(const ImVec4 &c, float a) {
        return ImGui::ColorConvertFloat4ToU32(ImVec4(c.x, c.y, c.z, std::clamp(c.w * a, 0.0f, 1.0f)));
    }

    // A soft disc: a bright centre falling to nothing at the rim.
    static void glow_disc(ImDrawList *dl, ImVec2 c, float r, ImU32 inner, ImU32 outer, int segs = 16) {
        const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
        dl->PrimReserve(segs * 3, segs + 1);
        const ImDrawIdx base = (ImDrawIdx)dl->_VtxCurrentIdx;
        dl->PrimWriteVtx(c, uv, inner);
        for (int i = 0; i < segs; ++i) {
            const float a = (float)i / segs * 6.2831853f;
            dl->PrimWriteVtx(ImVec2(c.x + std::cos(a) * r, c.y + std::sin(a) * r), uv, outer);
        }
        for (int i = 0; i < segs; ++i) {
            dl->PrimWriteIdx(base);
            dl->PrimWriteIdx((ImDrawIdx)(base + 1 + i));
            dl->PrimWriteIdx((ImDrawIdx)(base + 1 + (i + 1) % segs));
        }
    }

    void draw_beams(ImDrawList *dl, float alpha) const {
        Beam bs[4];
        const int n = beams(bs);
        const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
        for (int i = 0; i < n; ++i) {
            const Beam &b = bs[i];
            const float a = 0.11f * b.strength * alpha;
            const float y0 = origin_.y, y1 = origin_.y + b.reach;
            const float cx0 = b.x_top, cx1 = b.x_top + b.lean * b.reach;
            // Three strips across: a soft edge, the core, a soft edge. The
            // light fades out toward the far end.
            const float xs0[4] = {cx0 - b.w_top, cx0 - b.w_top * 0.35f, cx0 + b.w_top * 0.35f, cx0 + b.w_top};
            const float xs1[4] = {cx1 - b.w_bottom, cx1 - b.w_bottom * 0.35f, cx1 + b.w_bottom * 0.35f, cx1 + b.w_bottom};
            const float top_a[4] = {0.0f, a, a, 0.0f};
            dl->PrimReserve(18, 8);
            const ImDrawIdx base = (ImDrawIdx)dl->_VtxCurrentIdx;
            const ImVec4 c(style_.beam.x * day_.tint.x, style_.beam.y * day_.tint.y,
                           style_.beam.z * day_.tint.z, style_.beam.w);
            for (int k = 0; k < 4; ++k) dl->PrimWriteVtx(ImVec2(xs0[k], y0), uv, rgba(c, top_a[k]));
            for (int k = 0; k < 4; ++k) dl->PrimWriteVtx(ImVec2(xs1[k], y1), uv, rgba(c, 0.0f));
            for (int k = 0; k < 3; ++k) {
                const ImDrawIdx t0 = (ImDrawIdx)(base + k), t1 = (ImDrawIdx)(base + k + 1);
                const ImDrawIdx b0 = (ImDrawIdx)(base + 4 + k), b1 = (ImDrawIdx)(base + 4 + k + 1);
                dl->PrimWriteIdx(t0); dl->PrimWriteIdx(t1); dl->PrimWriteIdx(b1);
                dl->PrimWriteIdx(t0); dl->PrimWriteIdx(b1); dl->PrimWriteIdx(b0);
            }
        }
    }

    void draw_motes(ImDrawList *dl, float depth_lo, float depth_hi, float alpha) const {
        const Params pr = params();
        for (const Mote &m : motes_) {
            if (m.depth < depth_lo || m.depth >= depth_hi) continue;
            const float tw = 0.55f + 0.45f * std::sin(time_ * m.twinkle + m.phase);
            const float lit = light_at(m.p);
            const float a = pr.alpha * day_.motes * (0.35f + 0.65f * m.depth) * tw * (1.0f + 2.2f * lit) * alpha;
            const float r = m.size * scale_ * (0.7f + 0.6f * m.depth) * (1.0f + 0.35f * lit);
            if (a <= 0.01f) continue;
            if (r > 1.6f || lit > 0.2f)
                glow_disc(dl, m.p, r * 1.8f, rgba(style_.mote, a), rgba(style_.mote, 0.0f), 10);
            else
                dl->AddCircleFilled(m.p, r, rgba(style_.mote, a), 6);
        }
    }

    float fly_brightness(const Fly &f) const {
        const float c = f.clock;
        if (c < 0.0f) return 0.0f;
        if (c < 0.45f) { const float t = c / 0.45f; return t * t * (3 - 2 * t); }
        if (c < 0.70f) return 1.0f;
        if (c < 1.80f) { const float t = (c - 0.70f) / 1.10f; return (1 - t) * (1 - t); }
        return 0.0f;
    }

    void draw_flies(ImDrawList *dl, bool front, float alpha) const {
        // Daylight decides how many are out: the first `out` of them, the
        // last one fading in or out with the hour.
        const float out = day_.flies * (float)flies_.size() / 1.5f;
        for (size_t i = 0; i < flies_.size(); ++i) {
            const Fly &f = flies_[i];
            if (f.front != front) continue;
            const float present = std::clamp(out - (float)i, 0.0f, 1.0f);
            const float b = fly_brightness(f) * alpha * present;
            if (b <= 0.01f) continue;
            const float s = scale_ * (0.7f + 0.5f * f.depth);
            glow_disc(dl, f.p, 30.0f * s, rgba(style_.glow, 0.13f * b), rgba(style_.glow, 0.0f), 20);
            glow_disc(dl, f.p, 9.0f * s, rgba(style_.glow, 0.55f * b), rgba(style_.glow, 0.0f), 16);
            dl->AddCircleFilled(f.p, 2.2f * s,
                                ImGui::ColorConvertFloat4ToU32(ImVec4(1, 1, 0.9f, std::min(1.0f, b))), 8);
        }
    }

    void draw_sparks(ImDrawList *dl, float alpha) const {
        for (const Spark &s : sparks_) {
            const float t = s.life / s.max_life;
            const float a = t * t * alpha;
            glow_disc(dl, s.p, s.size * 4.0f * (0.6f + 0.4f * t), rgba(style_.glow, 0.5f * a),
                      rgba(style_.glow, 0.0f), 12);
            dl->AddCircleFilled(s.p, s.size * (0.5f + 0.5f * t), rgba(style_.glow, a), 6);
        }
    }

    void draw_ripple(ImDrawList *dl, const Ripple &r, float alpha) const {
        const float t = r.age / 1.6f;
        const float radius = (30.0f + 220.0f * (1.0f - (1.0f - t) * (1.0f - t))) * scale_ * std::sqrt(r.strength);
        const float a = (1.0f - t) * (1.0f - t) * 0.16f * alpha * r.strength;
        dl->AddCircle(r.at, radius, rgba(style_.mote, a), 48, 1.2f * scale_);
    }
};

// One field per ImGui context user (the launcher, the in-game menu).
inline Field &launcher_field() { static Field f; return f; }
inline Field &menu_field() { static Field f; return f; }

// A soft darkening toward the edges of a rectangle, for depth.
inline void vignette(ImDrawList *dl, ImVec2 mn, ImVec2 mx, float strength = 0.35f) {
    const float w = mx.x - mn.x, h = mx.y - mn.y;
    const float edge = std::min(w, h) * 0.22f;
    const ImU32 dark = ImGui::ColorConvertFloat4ToU32(ImVec4(0, 0, 0, strength));
    const ImU32 clear = ImGui::ColorConvertFloat4ToU32(ImVec4(0, 0, 0, 0));
    dl->AddRectFilledMultiColor(mn, ImVec2(mx.x, mn.y + edge), dark, dark, clear, clear);
    dl->AddRectFilledMultiColor(ImVec2(mn.x, mx.y - edge), mx, clear, clear, dark, dark);
    dl->AddRectFilledMultiColor(mn, ImVec2(mn.x + edge, mx.y), dark, clear, clear, dark);
    dl->AddRectFilledMultiColor(ImVec2(mx.x - edge, mn.y), mx, clear, dark, dark, clear);
}

} // namespace ui_ambient
