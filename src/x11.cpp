#include "x11.hpp"

#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <cstdio>
#include <dlfcn.h>
#include <time.h>
#include <unistd.h>

namespace waygate {
namespace {

Time time_ms(uint64_t ns) { return Time(uint32_t(ns / 1000000)); }
uint64_t monotonic_us() {
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return uint64_t(ts.tv_sec) * 1000000 + uint64_t(ts.tv_nsec) / 1000;
}

KeySym keysym(SDL_Keycode key) {
    switch (key) {
        case SDLK_TAB: return XK_Tab;
        case SDLK_RETURN: return XK_Return;
        case SDLK_KP_ENTER: return XK_KP_Enter;
        case SDLK_BACKSPACE: return XK_BackSpace;
        case SDLK_ESCAPE: return XK_Escape;
        case SDLK_DELETE: return XK_Delete;
        case SDLK_INSERT: return XK_Insert;
        case SDLK_LEFT: return XK_Left;
        case SDLK_RIGHT: return XK_Right;
        case SDLK_UP: return XK_Up;
        case SDLK_DOWN: return XK_Down;
        case SDLK_HOME: return XK_Home;
        case SDLK_END: return XK_End;
        case SDLK_PAGEUP: return XK_Page_Up;
        case SDLK_PAGEDOWN: return XK_Page_Down;
        case SDLK_LSHIFT: return XK_Shift_L;
        case SDLK_RSHIFT: return XK_Shift_R;
        case SDLK_LCTRL: return XK_Control_L;
        case SDLK_RCTRL: return XK_Control_R;
        case SDLK_LALT: return XK_Alt_L;
        case SDLK_RALT: return XK_Alt_R;
        case SDLK_LGUI: return XK_Super_L;
        case SDLK_RGUI: return XK_Super_R;
        case SDLK_CAPSLOCK: return XK_Caps_Lock;
        case SDLK_NUMLOCKCLEAR: return XK_Num_Lock;
        default:
            if (key >= SDLK_F1 && key <= SDLK_F12) return XK_F1 + key - SDLK_F1;
            if (key >= 0x20 && key <= 0xff) return key;
            if (key >= 0x100 && key <= 0x10ffff) return (0x1000000UL | key);
            return NoSymbol;
    }
}

unsigned int modifiers(SDL_Keymod mods) {
    return ((mods & SDL_KMOD_SHIFT) ? ShiftMask : 0u) |
           ((mods & SDL_KMOD_CTRL) ? ControlMask : 0u) |
           ((mods & SDL_KMOD_ALT) ? Mod1Mask : 0u) |
           ((mods & SDL_KMOD_GUI) ? Mod4Mask : 0u) |
           ((mods & SDL_KMOD_CAPS) ? LockMask : 0u) |
           ((mods & SDL_KMOD_NUM) ? Mod2Mask : 0u);
}

struct Tag { Window window; unsigned long serial; int type; };
Bool match(Display*, XEvent* event, XPointer data) {
    const auto& tag = *reinterpret_cast<const Tag*>(data);
    return event->xany.window == tag.window && event->xany.serial == tag.serial && event->type == tag.type;
}
Bool never_match(Display*, XEvent*, XPointer) { return False; }
Bool any_event(Display*, XEvent*, XPointer) { return True; }

} // namespace

const char* InputWindow::init(void* renderer) {
    if (ready()) return nullptr;
    if (!renderer) return "Steam renderer is not loaded";
    inspect_ = reinterpret_cast<Check>(dlsym(renderer, "XCheckIfEvent"));
    using WindowType = void (*)(uintptr_t, int);
    auto register_window = reinterpret_cast<WindowType>(dlsym(renderer, "VulkanSteamOverlaySetWindowType"));
    auto open = reinterpret_cast<decltype(&XOpenDisplay)>(dlsym(renderer, "XOpenDisplay"));
    auto create = reinterpret_cast<decltype(&XCreateWindow)>(dlsym(renderer, "XCreateWindow"));
    auto select = reinterpret_cast<decltype(&XSelectInput)>(dlsym(renderer, "XSelectInput"));
    auto map = reinterpret_cast<decltype(&XMapWindow)>(dlsym(renderer, "XMapWindow"));
    void* xlib = dlopen("libX11.so.6", RTLD_NOW | RTLD_NOLOAD);
    if (xlib) {
        put_back_ = reinterpret_cast<PutBack>(dlsym(xlib, "_XPutBackEvent"));
        check_native_ = reinterpret_cast<Check>(dlsym(xlib, "XCheckIfEvent"));
        queued_native_ = reinterpret_cast<decltype(queued_native_)>(dlsym(xlib, "XEventsQueued"));
        dlclose(xlib);
    }
    if (!inspect_ || !register_window || !put_back_ || !open || !create || !select || !map)
        return "required Steam Xlib exports are missing";
    XInitThreads();
    display_ = open(nullptr);
    if (!display_) return "cannot open DISPLAY for the compatibility window";
    root_ = DefaultRootWindow(display_);
    XSetWindowAttributes attributes{};
    attributes.override_redirect = True;
    constexpr long input_mask = FocusChangeMask | KeyPressMask | KeyReleaseMask |
        ButtonPressMask | ButtonReleaseMask | PointerMotionMask;
    attributes.event_mask = input_mask;
    // Call Steam's window hooks explicitly. A plain Xlib window plus a Vulkan
    // window type is insufficient when Steam has not tracked its input mask.
    window_ = create(display_, root_, -16, -16, 1, 1, 0, CopyFromParent,
                     InputOutput, CopyFromParent, CWOverrideRedirect | CWEventMask, &attributes);
    if (!window_) {
        XCloseDisplay(display_);
        display_ = nullptr;
        return "cannot create the X11 compatibility window";
    }
    char window_class[] = "steam_app_730";
    XClassHint hint{window_class, window_class};
    XSetClassHint(display_, window_, &hint);
    const unsigned long pid = static_cast<unsigned long>(getpid());
    XChangeProperty(display_, window_, XInternAtom(display_, "_NET_WM_PID", False), XA_CARDINAL,
                    32, PropModeReplace, reinterpret_cast<const unsigned char*>(&pid), 1);
    // The Steam Vulkan layer registers its Xlib surfaces with this value.
    // This is a private Steam ABI, not an input feature of Vulkan itself.
    constexpr int steam_xlib_window = 2;
    register_window(window_, steam_xlib_window);
    select(display_, window_, input_mask);
    map(display_, window_);
    XFlush(display_);
    return nullptr;
}

bool InputWindow::dispatch(XEvent& event) {
    if (!ready()) return false;
    event.xany.window = window_;
    event.xany.display = display_;
    event.xany.serial = ++serial_;
    event.xany.send_event = False;
    Tag tag{window_, event.xany.serial, event.type};
    XEvent result{};
    // Write to our in-process queue, never to the desktop or another client.
    // Use the queue primitive rather than Steam's XPutBackEvent interposer,
    // which would mark this event as already inspected. Lock only the append.
    const auto begin = profiling_ ? monotonic_us() : 0;
    XLockDisplay(display_);
    put_back_(display_, &event);
    XUnlockDisplay(display_);
    const bool consumed = !inspect_(display_, &result, match, reinterpret_cast<XPointer>(&tag));
    if (profiling_) max_event_us_ = std::max(max_event_us_, monotonic_us() - begin);
    ++sent_;
    if (consumed) ++handled_;
    return consumed;
}

void InputWindow::focus(bool focused) {
    if (!ready() || focused_ == focused) return;
    if (!focused) finish_gesture();
    focused_ = focused;
    announce_focus();
}

void InputWindow::announce_focus() {
    if (!ready()) return;
    XEvent event{};
    event.xfocus.type = focused_ ? FocusIn : FocusOut;
    event.xfocus.mode = NotifyNormal;
    event.xfocus.detail = NotifyNonlinear;
    dispatch(event);
}

unsigned int InputWindow::modifiers_and_buttons() const {
    unsigned int state = mods_;
    for (unsigned int i = 1; i <= 3; ++i) if (buttons_[i]) state |= Button1Mask << (i - 1);
    return state;
}

bool InputWindow::keycode(KeyCode code, bool down, Time time) {
    if (!code) return false;
    XEvent e{};
    e.xkey.type = down ? KeyPress : KeyRelease;
    e.xkey.root = root_;
    e.xkey.time = time;
    e.xkey.state = modifiers_and_buttons();
    e.xkey.keycode = code;
    e.xkey.same_screen = True;
    keys_[code] = down;
    return dispatch(e);
}

bool InputWindow::key(const SDL_KeyboardEvent& event) {
    if (!ready()) return false;
    mods_ = modifiers(event.mod);
    const KeySym sym = keysym(event.key);
    return sym != NoSymbol && keycode(XKeysymToKeycode(display_, sym), event.down, time_ms(event.timestamp));
}

bool InputWindow::motion(Point p, uint64_t time) {
    if (!ready()) return false;
    pos_ = p;
    XEvent e{};
    e.xmotion.type = MotionNotify;
    e.xmotion.root = root_;
    e.xmotion.time = time_ms(time);
    e.xmotion.x = e.xmotion.x_root = static_cast<int>(p.x);
    e.xmotion.y = e.xmotion.y_root = static_cast<int>(p.y);
    e.xmotion.state = modifiers_and_buttons();
    e.xmotion.same_screen = True;
    return dispatch(e);
}

bool InputWindow::raw_button(unsigned int button, bool down, Time time) {
    if (!button || button >= buttons_.size()) return false;
    XEvent e{};
    e.xbutton.type = down ? ButtonPress : ButtonRelease;
    e.xbutton.root = root_;
    e.xbutton.time = time;
    e.xbutton.x = e.xbutton.x_root = static_cast<int>(pos_.x);
    e.xbutton.y = e.xbutton.y_root = static_cast<int>(pos_.y);
    e.xbutton.button = button;
    e.xbutton.state = modifiers_and_buttons();
    e.xbutton.same_screen = True;
    buttons_[button] = down;
    return dispatch(e);
}

bool InputWindow::button(const SDL_MouseButtonEvent& event, Point p) {
    if (!ready()) return false;
    if (p.x != pos_.x || p.y != pos_.y) motion(p, event.timestamp);
    unsigned int button = event.button;
    if (button == SDL_BUTTON_X1) button = 8;
    if (button == SDL_BUTTON_X2) button = 9;
    return raw_button(button, event.down, time_ms(event.timestamp));
}

bool InputWindow::wheel(const SDL_MouseWheelEvent& event, Point p) {
    if (!ready()) return false;
    if (p.x != pos_.x || p.y != pos_.y) motion(p, event.timestamp);
    const float sign = event.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.0f : 1.0f;
    bool consumed = false;
    auto axis = [&](float delta, float& residual, unsigned int positive, unsigned int negative) {
        if (!std::isfinite(delta)) return;
        residual = std::clamp(residual + delta * sign, -16.0f, 16.0f);
        while (std::abs(residual) >= 1.0f) {
            const auto button = residual > 0 ? positive : negative;
            residual += residual > 0 ? -1.0f : 1.0f;
            consumed |= raw_button(button, true, time_ms(event.timestamp));
            consumed |= raw_button(button, false, time_ms(event.timestamp));
        }
    };
    axis(event.y, wheel_y_, 4, 5);
    axis(event.x, wheel_x_, 7, 6);
    return consumed;
}

void InputWindow::finish_gesture() {
    if (!ready()) return;
    for (unsigned int i = 1; i < keys_.size(); ++i) if (keys_[i]) keycode(static_cast<KeyCode>(i), false, CurrentTime);
    for (unsigned int i = 1; i < buttons_.size(); ++i) if (buttons_[i]) raw_button(i, false, CurrentTime);
    wheel_x_ = wheel_y_ = 0;
    mods_ = 0;
}

void InputWindow::service() {
    if (!ready()) return;
    XEvent ignored{};
    const auto begin = profiling_ ? monotonic_us() : 0;
    inspect_(display_, &ignored, never_match, nullptr);
    if (profiling_) max_idle_us_ = std::max(max_idle_us_, monotonic_us() - begin);
}

void InputWindow::drain_private_events() {
    if (!ready() || !check_native_ || !queued_native_) return;
    // Only this helper connection is ours. The game's default queue is never
    // drained. Synthetic events are inspected synchronously before returning,
    // so the remainder consists of unsolicited events on the helper display.
    const int count = std::min(queued_native_(display_, QueuedAlready), 64);
    XEvent item{};
    for (int i = 0; i < count && check_native_(display_, &item, any_event, nullptr); ++i) {
        if (item.type == GenericEvent && XGetEventData(display_, &item.xcookie))
            XFreeEventData(display_, &item.xcookie);
        ++discarded_;
    }
}

void InputWindow::report_and_reset() {
    std::fprintf(stderr, "[waygate] X11 input: sent=%u consumed=%u discarded=%u\n", sent_, handled_, discarded_);
    if (profiling_)
        std::fprintf(stderr, "[waygate:profile] max_x11_event_us=%llu max_x11_idle_us=%llu\n",
                     static_cast<unsigned long long>(max_event_us_), static_cast<unsigned long long>(max_idle_us_));
    sent_ = handled_ = discarded_ = 0;
    max_event_us_ = max_idle_us_ = 0;
}

} // namespace waygate
