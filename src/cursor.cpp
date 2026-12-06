#include "cursor.hpp"

#include <cstring>
#include <linux/memfd.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace waygate {
namespace {

wl_buffer* make_arrow(wl_shm* shm) {
    constexpr int width = 14, height = 19;
    constexpr int stride = width * int(sizeof(uint32_t)), length = height * stride;
    constexpr const char* arrow[height] = {
        "#", "##", "#o#", "#oo#", "#ooo#", "#oooo#", "#ooooo#", "#oooooo#", "#ooooooo#",
        "#oooooooo#", "#ooooooooo#", "#oooooo#####", "#ooo#oo#", "#oo# #oo#", "#o#  #oo#",
        "##    #oo#", "#     #oo#", "       ##", "",
    };
    int fd = static_cast<int>(syscall(SYS_memfd_create, "waygate-cursor", MFD_CLOEXEC));
    if (fd < 0) return nullptr;
    if (ftruncate(fd, length) != 0) { close(fd); return nullptr; }
    void* memory = mmap(nullptr, length, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (memory == MAP_FAILED) { close(fd); return nullptr; }
    auto* pixels = static_cast<uint32_t*>(memory);
    for (int y = 0; y < height; ++y) {
        for (std::size_t x = 0; x < std::strlen(arrow[y]); ++x) {
            if (arrow[y][x] == '#') pixels[y * width + x] = 0xff171717;
            if (arrow[y][x] == 'o') pixels[y * width + x] = 0xffeeeeee;
        }
    }
    wl_shm_pool* pool = wl_shm_create_pool(shm, fd, length);
    wl_buffer* buffer = nullptr;
    if (pool) {
        buffer = wl_shm_pool_create_buffer(pool, 0, width, height, stride, WL_SHM_FORMAT_ARGB8888);
        wl_shm_pool_destroy(pool);
    }
    munmap(memory, length);
    close(fd);
    return buffer;
}

} // namespace

void Cursor::global(void* arg, wl_registry* registry, uint32_t name, const char* interface, uint32_t) {
    auto& self = *static_cast<Cursor*>(arg);
    if (!self.compositor_ && !std::strcmp(interface, wl_compositor_interface.name))
        self.compositor_ = static_cast<wl_compositor*>(wl_registry_bind(registry, name, &wl_compositor_interface, 1));
    if (!self.subcompositor_ && !std::strcmp(interface, wl_subcompositor_interface.name))
        self.subcompositor_ = static_cast<wl_subcompositor*>(wl_registry_bind(registry, name, &wl_subcompositor_interface, 1));
    if (!self.shm_ && !std::strcmp(interface, wl_shm_interface.name))
        self.shm_ = static_cast<wl_shm*>(wl_registry_bind(registry, name, &wl_shm_interface, 1));
}

void Cursor::connect(wl_display* display) {
    display_ = display;
    queue_ = wl_display_create_queue(display);
    if (!queue_) { failed_ = true; return; }
    auto* wrapper = static_cast<wl_display*>(wl_proxy_create_wrapper(display));
    if (!wrapper) { failed_ = true; return; }
    wl_proxy_set_queue(reinterpret_cast<wl_proxy*>(wrapper), queue_);
    registry_ = wl_display_get_registry(wrapper);
    wl_proxy_wrapper_destroy(wrapper);
    static const wl_registry_listener listener{global, remove_global};
    if (!registry_ || wl_registry_add_listener(registry_, &listener, this) < 0) failed_ = true;
    // SDL reads the socket as usual. Neither read nor roundtrip on its display.
    wl_display_flush(display_);
}

void Cursor::hide() {
    if (!visible_ || !surface_) return;
    wl_surface_attach(surface_, nullptr, 0, 0);
    wl_surface_commit(surface_);
    visible_ = false;
}

void Cursor::drop_surface() {
    if (child_) wl_subsurface_destroy(child_);
    if (surface_) wl_surface_destroy(surface_);
    child_ = nullptr;
    surface_ = nullptr;
    visible_ = false;
    x_ = y_ = -1;
}

bool Cursor::create_surface() {
    if (!buffer_) buffer_ = make_arrow(shm_);
    if (!buffer_) return false;
    surface_ = wl_compositor_create_surface(compositor_);
    if (!surface_) return false;
    child_ = wl_subcompositor_get_subsurface(subcompositor_, surface_, parent_);
    wl_region* empty = wl_compositor_create_region(compositor_);
    if (!child_ || !empty) {
        if (empty) wl_region_destroy(empty);
        drop_surface();
        return false;
    }
    wl_surface_set_input_region(surface_, empty);
    wl_region_destroy(empty);
    wl_subsurface_set_desync(child_);
    return true;
}

void Cursor::update(wl_display* display, wl_surface* parent, Point p, bool show) {
    if (failed_ || !display || !parent) return;
    if (!display_) connect(display);
    if (failed_ || display_ != display) return;
    if (wl_display_dispatch_queue_pending(display_, queue_) < 0) { failed_ = true; return; }
    if (parent_ != parent) {
        drop_surface();
        parent_ = parent;
    }
    if (!show) { hide(); return; }
    if (!compositor_ || !subcompositor_ || !shm_) return;
    if (!surface_ && !create_surface()) { failed_ = true; return; }
    const int x = static_cast<int>(p.x), y = static_cast<int>(p.y);
    if (x != x_ || y != y_) {
        wl_subsurface_set_position(child_, x, y);
        x_ = x; y_ = y;
    }
    if (!visible_) {
        wl_surface_attach(surface_, buffer_, 0, 0);
        wl_surface_damage(surface_, 0, 0, 14, 19);
        wl_surface_commit(surface_);
        visible_ = true;
    }
}

} // namespace waygate
