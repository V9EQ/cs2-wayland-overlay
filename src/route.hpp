#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace waygate {

// Decide at press time who owns the matching release. Don't start a game
// press by forwarding the repeat of a key that was first pressed in the UI.
class Route {
    enum class Held { none, game, overlay };
    std::array<Held, 1024> held_{};
public:
    static constexpr std::size_t button_base = 768;

    bool edge(std::size_t id, bool down, bool repeat, bool active) {
        if (id >= held_.size()) return !active;
        auto& held = held_[id];
        if (!down) {
            const bool pass = held == Held::game || (held == Held::none && !active);
            held = Held::none;
            return pass;
        }
        if (repeat || held != Held::none) return !active && held != Held::overlay;
        if (active) held = Held::overlay;
        return !active;
    }

    // A chained SDL filter may reject a press. Record only presses actually
    // enqueued for the game; a release is already accounted for by edge().
    void delivered_down(std::size_t id) {
        if (id < held_.size() && held_[id] == Held::none) held_[id] = Held::game;
    }

    void reset() { held_.fill(Held::none); }
};

struct Point { float x = 0, y = 0; };

// A single pending motion: the caller has already integrated all deltas into
// the absolute point. Button/wheel delivery can flush it before sending edges.
class MotionBatch {
    Point point_{};
    uint64_t stamp_ = 0;
    uint64_t next_ = 0;
    bool pending_ = false;
    bool consumed_ = false;
public:
    static constexpr uint64_t period_ms = 4;

    void update(Point position, uint64_t stamp) {
        point_ = position;
        stamp_ = stamp;
        pending_ = true;
    }

    template<typename Send>
    bool flush(uint64_t now, Send&& send, bool force = false) {
        if (!pending_ || (!force && now < next_)) return false;
        pending_ = false;
        next_ = now + period_ms;
        consumed_ = send(point_, stamp_);
        return true;
    }

    bool consumed() const { return consumed_; }
    void reset() { *this = {}; }
};

class Pointer {
    int width_ = 1, height_ = 1, pixel_w_ = 1, pixel_h_ = 1;
    Point p_{};
    static float clamp(float value, int extent) {
        return std::isfinite(value) ? std::clamp(value, 0.0f, float(extent - 1)) : 0.0f;
    }
public:
    void resize(int w, int h, int pw, int ph) {
        width_ = std::max(w, 1); height_ = std::max(h, 1);
        pixel_w_ = std::max(pw, 1); pixel_h_ = std::max(ph, 1);
        absolute(p_.x, p_.y);
    }
    void absolute(float x, float y) { p_ = {clamp(x, width_), clamp(y, height_)}; }
    void relative(float x, float y) { absolute(p_.x + x, p_.y + y); }
    void center() { absolute(width_ / 2.0f, height_ / 2.0f); }
    Point logical() const { return p_; }
    Point pixels() const { return {p_.x * pixel_w_ / width_, p_.y * pixel_h_ / height_}; }
};

} // namespace waygate
