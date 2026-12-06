#pragma once

#include <wayland-client.h>
#include "route.hpp"

namespace waygate {

// A display-only child of the game surface. No seat, input region, or focus.
class Cursor {
    wl_display* display_ = nullptr;
    wl_event_queue* queue_ = nullptr;
    wl_registry* registry_ = nullptr;
    wl_compositor* compositor_ = nullptr;
    wl_subcompositor* subcompositor_ = nullptr;
    wl_shm* shm_ = nullptr;
    wl_surface* parent_ = nullptr;
    wl_surface* surface_ = nullptr;
    wl_subsurface* child_ = nullptr;
    wl_buffer* buffer_ = nullptr;
    int x_ = -1, y_ = -1;
    bool visible_ = false;
    bool failed_ = false;

    static void global(void*, wl_registry*, uint32_t, const char*, uint32_t);
    static void remove_global(void*, wl_registry*, uint32_t) {}
    void connect(wl_display* display);
    void drop_surface();
    bool create_surface();
public:
    void update(wl_display* display, wl_surface* parent, Point position, bool show);
    void hide();
};

} // namespace waygate
