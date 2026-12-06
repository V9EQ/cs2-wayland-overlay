#include <SDL3/SDL.h>

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <link.h>
#include <mutex>
#include <time.h>
#include <unistd.h>

#include "cursor.hpp"
#include "route.hpp"
#include "x11.hpp"

namespace {
using namespace waygate;

const char* file_name(const char* path) {
    const char* slash = std::strrchr(path, '/');
    return slash ? slash + 1 : path;
}

bool enabled(const char* name) {
    const char* value = std::getenv(name);
    return value && !std::strcmp(value, "1");
}

bool has_offline_flag() {
    FILE* file = std::fopen("/proc/self/cmdline", "r");
    if (!file) return false;
    constexpr char flag[] = "-insecure";
    constexpr std::size_t length = sizeof(flag) - 1;
    char token[sizeof(flag)];
    std::size_t count = 0;
    bool matched = false;
    for (int ch; (ch = std::fgetc(file)) != EOF;) {
        if (ch == '\0') {
            if (count == length && !std::memcmp(token, flag, length)) { matched = true; break; }
            count = 0;
        } else if (count < sizeof(token)) {
            token[count++] = static_cast<char>(ch);
        }
    }
    std::fclose(file);
    return matched;
}

bool check_process() {
    char path[4096];
    const auto length = readlink("/proc/self/exe", path, sizeof(path) - 1);
    if (length <= 0 || length >= static_cast<ssize_t>(sizeof(path) - 1)) return false;
    path[length] = '\0';
    if (std::strcmp(file_name(path), "cs2") || !enabled("WAYGATE_ENABLE")) return false;
    if (!has_offline_flag()) {
        if (!enabled("WAYGATE_ALLOW_UNRESTRICTED")) {
            std::fputs("[waygate] disabled: CS2 has no -insecure argument and unrestricted mode was not requested\n", stderr);
            return false;
        }
        std::fputs("[waygate] loaded without -insecure; no VAC compatibility or approval is implied\n", stderr);
    }
    std::fputs("[waygate] loaded in native CS2; waiting for Steam callbacks and SDL Wayland\n", stderr);
    return true;
}

bool allowed_process() {
    static const bool allowed = check_process();
    return allowed;
}

uint64_t ticks_us() {
    timespec now{};
    clock_gettime(CLOCK_MONOTONIC, &now);
    return uint64_t(now.tv_sec) * 1000000 + uint64_t(now.tv_nsec) / 1000;
}
uint64_t ticks_ms() { return ticks_us() / 1000; }

// Find the existing library, including libraries loaded in a local dlopen group.
// Never initialize a second copy of the game's SDL or Steam API.
void* loaded(const char* name) {
    struct Search { const char* name; char path[4096]; } search{name, {}};
    dl_iterate_phdr([](dl_phdr_info* info, size_t, void* arg) {
        auto& s = *static_cast<Search*>(arg);
        const char* path = info->dlpi_name;
        if (!path || !*path || std::strcmp(file_name(path), s.name)) return 0;
        if (std::strlen(path) >= sizeof(s.path)) return 0;
        std::strcpy(s.path, path);
        return 1;
    }, &search);
    return search.path[0] ? dlopen(search.path, RTLD_NOW | RTLD_NOLOAD) : nullptr;
}

#define WG_SDL_FUNCTIONS(X) \
    X(SDL_IsMainThread) X(SDL_GetCurrentVideoDriver) X(SDL_GetKeyboardFocus) X(SDL_GetWindowID) \
    X(SDL_GetWindowSize) X(SDL_GetWindowSizeInPixels) X(SDL_GetWindowRelativeMouseMode) \
    X(SDL_GetMouseState) X(SDL_CursorVisible) X(SDL_GetWindowProperties) X(SDL_GetPointerProperty) \
    X(SDL_GetEventFilter) X(SDL_SetEventFilter)

struct Sdl {
#define WG_DECLARE(name) decltype(&::name) name = nullptr;
    WG_SDL_FUNCTIONS(WG_DECLARE)
#undef WG_DECLARE
    bool resolve() {
        void* handle = loaded("libSDL3.so.0");
        if (!handle) handle = loaded("libSDL3.so");
        if (!handle) return false;
        bool ok = true;
#define WG_RESOLVE(name) name = reinterpret_cast<decltype(name)>(dlsym(handle, #name)); ok &= name != nullptr;
        WG_SDL_FUNCTIONS(WG_RESOLVE)
#undef WG_RESOLVE
        dlclose(handle);
        return ok;
    }
};
#undef WG_SDL_FUNCTIONS

std::atomic<bool> steam_active{false};

// Minimal Linux Steamworks callback ABI. The callback only records activity;
// it does not call SDL, suppress Steam callbacks, or take over their dispatch.
class OverlayActivity {
    uint8_t flags_ = 0;
    [[maybe_unused]] int callback_id_ = 0; // Steamworks owns this ABI field.
public:
    static constexpr int callback_id = 331;
    bool registered() const { return flags_ & 1; }
    virtual void run(void* data) {
        if (data) steam_active.store(*static_cast<const uint8_t*>(data) != 0, std::memory_order_relaxed);
    }
    virtual void run(void* data, bool failed, uint64_t) { if (!failed) run(data); }
    virtual int size() { return 12; } // GameOverlayActivated_t in current Steamworks SDK
};
OverlayActivity activity;

// Opening the stock overlay is supported by Steamworks. Closing and passing
// input to it are not exposed by this API and still use the legacy transport.
class SteamOpen {
    using GetInterface = void* (*)();
    GetInterface friends_ = nullptr;
    GetInterface utils_ = nullptr;
    void (*activate_)(void*, const char*) = nullptr;
    bool (*is_enabled_)(void*) = nullptr;
    bool ready_ = false, observed_ = false;
public:
    void resolve() {
        void* steam = loaded("libsteam_api.so");
        if (!steam) return;
        friends_ = reinterpret_cast<GetInterface>(dlsym(steam, "SteamAPI_SteamFriends_v018"));
        utils_ = reinterpret_cast<GetInterface>(dlsym(steam, "SteamAPI_SteamUtils_v010"));
        activate_ = reinterpret_cast<decltype(activate_)>(dlsym(steam, "SteamAPI_ISteamFriends_ActivateGameOverlay"));
        is_enabled_ = reinterpret_cast<decltype(is_enabled_)>(dlsym(steam, "SteamAPI_ISteamUtils_IsOverlayEnabled"));
        dlclose(steam);
    }

    bool available() const { return friends_ && activate_ && utils_ && is_enabled_; }
    bool ready() const { return ready_; }

    void poll() {
        if (!available()) return;
        void* utils = utils_();
        const bool ready = utils && is_enabled_(utils);
        if (!observed_ || ready_ != ready) {
            observed_ = true;
            ready_ = ready;
            std::fprintf(stderr, "[waygate] Steamworks reports overlay %s\n", ready_ ? "enabled" : "disabled");
        }
    }

    bool open() const {
        if (!ready()) return false;
        void* friends = friends_();
        if (!friends) return false;
        activate_(friends, "friends");
        return true;
    }
};

class Bridge {
    Sdl sdl_{};
    SteamOpen steam_open_{};
    InputWindow x11_{};
    waygate::Cursor cursor_{};
    Pointer pointer_{};
    MotionBatch motion_{};
    Route route_{};
    std::mutex x11_init_mutex_;
    std::atomic<bool> x11_ready_{false};
    SDL_EventFilter previous_ = nullptr;
    void* previous_data_ = nullptr;
    SDL_WindowID window_id_ = 0;
    uint64_t next_discovery_ = 0, last_tick_ = 0, next_geometry_ = 0;
    uint64_t next_sdk_poll_ = 0, open_deadline_ = 0;
    uint64_t last_x11_service_ = 0, next_x11_drain_ = 0, next_filter_check_ = 0;
    uint64_t profile_until_ = 0, max_tick_gap_ms_ = 0;
    bool resolved_ = false, installed_ = false, active_ = false, relative_ = false;
    bool filter_replaced_ = false;
    bool suspended_ = false, focus_blocked_ = false, tab_sent_ = false;
    bool open_requested_ = false, sdk_tab_held_ = false;
    const bool logical_coordinates_ = enabled("WAYGATE_LOGICAL_COORDS");
    const bool draw_cursor_ = !enabled("WAYGATE_NO_CURSOR");
    const bool profiling_ = enabled("WAYGATE_PROFILE");
    const bool idle_service_ = !enabled("WAYGATE_NO_IDLE_SERVICE");
    const char* last_error_ = nullptr;

    void warn(const char* error) {
        if (!last_error_ || std::strcmp(error, last_error_)) std::fprintf(stderr, "[waygate] %s\n", error);
        last_error_ = error;
    }

    Point position() const { return logical_coordinates_ ? pointer_.logical() : pointer_.pixels(); }

    void flush_motion(uint64_t now, bool force = false) {
        if (motion_.flush(now, [&](Point pos, uint64_t stamp) { return x11_.motion(pos, stamp); }, force))
            last_x11_service_ = now;
    }

    void profile_edge(const char* event) const {
        if (profiling_) std::fprintf(stderr, "[waygate:profile] mono_ms=%llu event=%s\n",
            static_cast<unsigned long long>(ticks_ms()), event);
    }

    bool initialize_x11(bool early) {
        if (x11_ready_.load(std::memory_order_acquire)) return true;
        std::lock_guard<std::mutex> lock(x11_init_mutex_);
        if (x11_ready_.load(std::memory_order_relaxed)) return true;
        x11_.enable_profiling(profiling_);
        void* renderer = loaded("gameoverlayrenderer.so");
        const char* error = x11_.init(renderer);
        if (renderer) dlclose(renderer);
        if (error) {
            if (early) std::fprintf(stderr, "[waygate] early X11 registration deferred: %s\n", error);
            else warn(error);
            return false;
        }
        std::fprintf(stderr, "[waygate] X11 window registered %s\n",
                     early ? "before vkCreateWaylandSurfaceKHR" : "during SDL input setup");
        x11_ready_.store(true, std::memory_order_release);
        return true;
    }

    void set_active(bool active) {
        if (active_ == active) return;
        active_ = active;
        motion_.reset();
        if (active) {
            const auto begin = profiling_ ? ticks_us() : 0;
            profile_edge("capture-start");
            std::fputs("[waygate] Steam confirmed overlay active\n", stderr);
            if (relative_) pointer_.center();
            else {
                float x = 0, y = 0;
                sdl_.SDL_GetMouseState(&x, &y);
                pointer_.absolute(x, y);
            }
            x11_.announce_focus();
            x11_.motion(position(), ticks_ms() * 1000000);
            last_x11_service_ = ticks_ms();
            if (profiling_) std::fprintf(stderr, "[waygate:profile] capture_setup_us=%llu\n",
                static_cast<unsigned long long>(ticks_us() - begin));
        } else {
            profile_edge("capture-end");
            x11_.finish_gesture();
            x11_.drain_private_events();
            x11_.report_and_reset();
            tab_sent_ = false;
            cursor_.hide();
            std::fputs("[waygate] input returned to game\n", stderr);
        }
    }

    void refresh_capture() {
        const bool open = steam_active.load(std::memory_order_relaxed);
        if (!open) { suspended_ = false; focus_blocked_ = false; }
        set_active(open && !suspended_ && !focus_blocked_ && x11_.ready() && window_id_);
    }

    void lost_focus() {
        if (steam_active.load(std::memory_order_relaxed)) focus_blocked_ = true;
        set_active(false);
        x11_.focus(false);
        cursor_.hide();
        window_id_ = 0;
        tab_sent_ = false;
        open_requested_ = sdk_tab_held_ = false;
        open_deadline_ = 0;
        route_.reset();
    }

    void geometry(SDL_Window* window) {
        int w = 0, h = 0, pw = 0, ph = 0;
        if (!sdl_.SDL_GetWindowSize(window, &w, &h)) return;
        if (!sdl_.SDL_GetWindowSizeInPixels(window, &pw, &ph)) { pw = w; ph = h; }
        pointer_.resize(w, h, pw, ph);
        relative_ = sdl_.SDL_GetWindowRelativeMouseMode(window);
    }

    static bool filter(void* data, SDL_Event* event) {
        return static_cast<Bridge*>(data)->on_event(event);
    }

    bool on_event(SDL_Event* event) {
        // SDL permits filters on producer threads. Touch game window and the
        // compatibility connection only from SDL's main/input thread.
        if (!event) return true;
        if (!sdl_.SDL_IsMainThread()) return pass(event);
        if (event->type == SDL_EVENT_WINDOW_FOCUS_LOST && event->window.windowID == window_id_)
            lost_focus();
        if (active_ && ticks_ms() - last_tick_ > 1000) {
            suspended_ = true;
            set_active(false);
        }

        switch (event->type) {
            case SDL_EVENT_KEY_DOWN:
            case SDL_EVENT_KEY_UP: {
                const auto& key = event->key;
                if (!window_id_ || key.windowID != window_id_) break;
                const bool shifted = (key.mod & SDL_KMOD_SHIFT) != 0;
                if (key.down && !key.repeat && key.scancode == SDL_SCANCODE_F12 && shifted &&
                    (key.mod & SDL_KMOD_CTRL) && active_) {
                    // Emergency release; does not claim to close Steam's UI.
                    route_.edge(key.scancode, true, false, true);
                    suspended_ = true;
                    set_active(false);
                    return false;
                }
                const bool is_tab = key.scancode == SDL_SCANCODE_TAB;
                if (is_tab && sdk_tab_held_) {
                    if (!key.down) {
                        sdk_tab_held_ = false;
                        route_.edge(key.scancode, false, false, active_);
                    }
                    return false;
                }
                if (is_tab && key.down && !key.repeat && shifted) {
                    if (!steam_active.load(std::memory_order_relaxed) && steam_open_.ready()) {
                        if (!open_deadline_) open_requested_ = true;
                        sdk_tab_held_ = true;
                        route_.edge(key.scancode, true, false, true);
                        return false;
                    }
                }
                const bool shortcut = key.scancode == SDL_SCANCODE_LSHIFT ||
                    key.scancode == SDL_SCANCODE_RSHIFT || (is_tab && (shifted || tab_sent_));
                bool consumed = false;
                if (active_ || shortcut) {
                    if (is_tab) tab_sent_ = key.down;
                    last_x11_service_ = ticks_ms();
                    consumed = x11_.key(key);
                }
                if (is_tab && key.down && !key.repeat && shifted)
                    std::fprintf(stderr, "[waygate] Steam X11 Shift+Tab: %s\n", consumed ? "accepted" : "not accepted");
                if (!route_.edge(key.scancode, key.down, key.repeat, active_ && consumed)) return false;
                const bool deliver = pass(event);
                if (deliver && key.down && !key.repeat) route_.delivered_down(key.scancode);
                return deliver;
            }
            case SDL_EVENT_MOUSE_MOTION: {
                const auto& motion = event->motion;
                if (!window_id_ || motion.windowID != window_id_ || motion.which == SDL_TOUCH_MOUSEID) break;
                if (relative_) { if (active_) pointer_.relative(motion.xrel, motion.yrel); }
                else pointer_.absolute(motion.x, motion.y);
                if (active_) {
                    motion_.update(position(), motion.timestamp);
                    flush_motion(ticks_ms());
                    if (motion_.consumed()) return false;
                }
                break;
            }
            case SDL_EVENT_MOUSE_BUTTON_DOWN:
            case SDL_EVENT_MOUSE_BUTTON_UP: {
                const auto& button = event->button;
                if (!window_id_ || button.windowID != window_id_ || button.which == SDL_TOUCH_MOUSEID) break;
                if (!relative_) pointer_.absolute(button.x, button.y);
                if (active_) {
                    last_x11_service_ = ticks_ms();
                    flush_motion(last_x11_service_, true);
                }
                const bool consumed = active_ && x11_.button(button, position());
                if (active_ && button.down)
                    std::fprintf(stderr, "[waygate] Steam X11 button press: %s\n", consumed ? "accepted" : "not accepted");
                const auto id = Route::button_base + button.button;
                if (!route_.edge(id, button.down, false, consumed)) return false;
                const bool deliver = pass(event);
                if (deliver && button.down) route_.delivered_down(id);
                return deliver;
            }
            case SDL_EVENT_MOUSE_WHEEL:
                if (active_ && event->wheel.windowID == window_id_) {
                    last_x11_service_ = ticks_ms();
                    flush_motion(last_x11_service_, true);
                    if (x11_.wheel(event->wheel, position())) return false;
                }
                break;
            default: break;
        }
        return pass(event);
    }

    bool pass(SDL_Event* event) const { return !previous_ || previous_(previous_data_, event); }

public:
    void prepare_wsi() { initialize_x11(true); }

    void tick() {
        const uint64_t now = ticks_ms();
        if (!installed_) {
            if (filter_replaced_ || now < next_discovery_) return;
            next_discovery_ = now + 500;
            if (!resolved_) resolved_ = sdl_.resolve();
            if (!resolved_ || !sdl_.SDL_IsMainThread()) return;
            const char* driver = sdl_.SDL_GetCurrentVideoDriver();
            if (!driver) return;
            if (std::strcmp(driver, "wayland")) { warn("not using SDL Wayland; pass-through"); return; }
            if (!initialize_x11(false)) return;
            steam_open_.resolve();
            if (!steam_open_.available()) warn("Steamworks Open Overlay API unavailable; using X11 hotkey only");
            else if (!steam_open_.ready()) std::fputs("[waygate] waiting for Steamworks overlay readiness\n", stderr);
            sdl_.SDL_GetEventFilter(&previous_, &previous_data_);
            last_tick_ = now;
            installed_ = true;
            sdl_.SDL_SetEventFilter(filter, this);
            std::fputs("[waygate] SDL Wayland input filter installed (Steam X11 adapter ready)\n", stderr);
        }
        if (!sdl_.SDL_IsMainThread()) return;
        if (profile_until_) {
            if (now >= last_tick_) max_tick_gap_ms_ = std::max(max_tick_gap_ms_, now - last_tick_);
            if (now >= profile_until_) {
                std::fprintf(stderr, "[waygate:profile] mono_ms=%llu largest_steam_tick_gap_ms=%llu\n",
                    static_cast<unsigned long long>(now), static_cast<unsigned long long>(max_tick_gap_ms_));
                profile_until_ = 0;
            }
        }
        last_tick_ = now;
        if (now >= next_filter_check_) {
            next_filter_check_ = now + 125;
            SDL_EventFilter current = nullptr;
            void* current_data = nullptr;
            sdl_.SDL_GetEventFilter(&current, &current_data);
            if (current != filter || current_data != this) {
                lost_focus();
                warn("the game replaced the SDL filter; interception is disabled");
                installed_ = false;
                filter_replaced_ = true;
                return;
            }
        }
        SDL_Window* window = sdl_.SDL_GetKeyboardFocus();
        if (!window) { if (window_id_) lost_focus(); return; }
        const auto id = sdl_.SDL_GetWindowID(window);
        if (id != window_id_) {
            if (window_id_) lost_focus();
            window_id_ = id;
            next_geometry_ = 0;
            x11_.focus(true);
        }
        if (now >= next_geometry_) {
            geometry(window);
            next_geometry_ = now + 40;
        }
        if (now >= next_sdk_poll_) {
            steam_open_.poll();
            next_sdk_poll_ = now + 500;
        }
        if (open_requested_) {
            open_requested_ = false;
            if (!steam_active.load(std::memory_order_relaxed)) {
                const auto before = profiling_ ? ticks_us() : 0;
                if (steam_open_.open()) {
                    open_deadline_ = now + 2000;
                    if (profiling_) {
                        profile_until_ = now + 1500;
                        max_tick_gap_ms_ = 0;
                        const auto end = ticks_us();
                        std::fprintf(stderr, "[waygate:profile] mono_ms=%llu event=open-request sdk_call_us=%llu\n",
                            static_cast<unsigned long long>(before / 1000), static_cast<unsigned long long>(end - before));
                    }
                    std::fputs("[waygate] Shift+Tab requested Steamworks Friends overlay\n", stderr);
                } else {
                    std::fputs("[waygate] Steamworks could not open the overlay\n", stderr);
                }
            }
        }
        if (open_deadline_) {
            if (steam_active.load(std::memory_order_relaxed)) open_deadline_ = 0;
            else if (now >= open_deadline_) {
                open_deadline_ = 0;
                std::fputs("[waygate] no Steam overlay activity callback after open request\n", stderr);
            }
        }
        refresh_capture();
        if (active_) {
            if (now >= next_x11_drain_) {
                x11_.drain_private_events();
                next_x11_drain_ = now + 16;
            }
            flush_motion(now);
        }
        // Steam's X11 hook also services overlay housekeeping. Poll while
        // active but idle, bounded independently of the Vulkan present rate.
        if (active_ && idle_service_ && now >= last_x11_service_ + 16) {
            last_x11_service_ = now;
            x11_.service();
        }
        if (active_ && draw_cursor_) {
            const auto props = sdl_.SDL_GetWindowProperties(window);
            auto* display = static_cast<wl_display*>(sdl_.SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WAYLAND_DISPLAY_POINTER, nullptr));
            auto* surface = static_cast<wl_surface*>(sdl_.SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WAYLAND_SURFACE_POINTER, nullptr));
            cursor_.update(display, surface, pointer_.logical(), relative_ || !sdl_.SDL_CursorVisible());
        }
    }
};

Bridge& bridge_instance() {
    // Keep process lifetime: external SDL and Steam handlers may outlive globals.
    static Bridge& bridge = *new Bridge;
    return bridge;
}

using RunCallbacks = void (*)();
std::atomic<RunCallbacks> run_callbacks{nullptr};

RunCallbacks original_run_callbacks() {
    if (auto fn = run_callbacks.load(std::memory_order_relaxed)) return fn;
    auto fn = reinterpret_cast<RunCallbacks>(dlsym(RTLD_NEXT, "SteamAPI_RunCallbacks"));
    if (!fn) {
        if (void* steam = loaded("libsteam_api.so")) {
            fn = reinterpret_cast<RunCallbacks>(dlsym(steam, "SteamAPI_RunCallbacks"));
            dlclose(steam);
        }
    }
    if (fn) run_callbacks.store(fn, std::memory_order_relaxed);
    return fn;
}

} // namespace

namespace waygate {
void prepare_wayland_wsi() {
    if (allowed_process()) bridge_instance().prepare_wsi();
}
} // namespace waygate

extern "C" __attribute__((visibility("default"))) void SteamAPI_RunCallbacks() {
    const auto original = original_run_callbacks();
    if (!original || original == &SteamAPI_RunCallbacks) return;
    if (!allowed_process()) { original(); return; }

    static std::atomic_flag entered = ATOMIC_FLAG_INIT;
    if (entered.test_and_set(std::memory_order_acquire)) { original(); return; }
    if (!activity.registered()) {
        if (void* steam = loaded("libsteam_api.so")) {
            using Register = void (*)(OverlayActivity*, int);
            auto fn = reinterpret_cast<Register>(dlsym(steam, "SteamAPI_RegisterCallback"));
            if (fn) {
                fn(&activity, OverlayActivity::callback_id);
                if (activity.registered()) std::fputs("[waygate] registered Steam overlay activity callback\n", stderr);
            }
            dlclose(steam);
        }
    }
    original();
    bridge_instance().tick();
    entered.clear(std::memory_order_release);
}

// A useful diagnostic even when the game resolves the original callback symbol
// in an isolated loader namespace and does not call the wrapper above.
__attribute__((constructor)) static void waygate_loaded() {
    if (!enabled("WAYGATE_ENABLE")) return;
    char command[32]{};
    FILE* comm = std::fopen("/proc/self/comm", "r");
    if (!comm) return;
    const bool is_game = std::fgets(command, sizeof(command), comm) && !std::strcmp(command, "cs2\n");
    std::fclose(comm);
    if (is_game) std::fputs("[waygate] preload reached the CS2 process\n", stderr);
}
