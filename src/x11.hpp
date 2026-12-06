#pragma once

#include <X11/Xlib.h>
#include <SDL3/SDL_events.h>
#include <array>
#include <cstdint>
#include "route.hpp"

namespace waygate {

class InputWindow {
    using Check = Bool (*)(Display*, XEvent*, Bool (*)(Display*, XEvent*, XPointer), XPointer);
    using PutBack = int (*)(Display*, XEvent*);
    Check inspect_ = nullptr;
    Check check_native_ = nullptr;
    decltype(&XEventsQueued) queued_native_ = nullptr;
    PutBack put_back_ = nullptr;
    Display* display_ = nullptr;
    Window window_ = 0;
    Window root_ = 0;
    unsigned long serial_ = 0;
    std::array<bool, 256> keys_{};
    std::array<bool, 10> buttons_{};
    unsigned int mods_ = 0;
    Point pos_{};
    float wheel_x_ = 0, wheel_y_ = 0;
    bool focused_ = false;
    unsigned int sent_ = 0, handled_ = 0, discarded_ = 0;
    bool profiling_ = false;
    uint64_t max_event_us_ = 0, max_idle_us_ = 0;

    bool dispatch(XEvent& event);
    bool keycode(KeyCode key, bool down, Time time);
    bool raw_button(unsigned int button, bool down, Time time);
    unsigned int modifiers_and_buttons() const;
public:
    const char* init(void* renderer);
    bool ready() const { return display_ != nullptr; }
    void focus(bool focused);
    void announce_focus();
    void finish_gesture();
    void enable_profiling(bool enable) { profiling_ = enable; }
    void service();
    void drain_private_events();
    bool key(const SDL_KeyboardEvent& key);
    bool motion(Point position, uint64_t t);
    bool button(const SDL_MouseButtonEvent& button, Point position);
    bool wheel(const SDL_MouseWheelEvent& wheel, Point position);
    void report_and_reset();
};

} // namespace waygate
