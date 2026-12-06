#include <X11/Xlib.h>
#include <cstdint>
#include <dlfcn.h>

namespace {
Display* last_display = nullptr;
Window target = 0;

void* xlib() {
    static void* library = dlopen("libX11.so.6", RTLD_NOW | RTLD_LOCAL);
    return library;
}

template<typename Function>
Function native(const char* name) { return reinterpret_cast<Function>(dlsym(xlib(), name)); }
}

extern "C" Display* XOpenDisplay(const char* name) {
    const auto next = native<decltype(&XOpenDisplay)>("XOpenDisplay");
    last_display = next(name);
    return last_display;
}

extern "C" Window XCreateWindow(Display* d, Window w, int x, int y, unsigned int width, unsigned int height,
                                 unsigned int border, int depth, unsigned int type, Visual* visual,
                                 unsigned long mask, XSetWindowAttributes* attributes) {
    const auto next = native<decltype(&XCreateWindow)>("XCreateWindow");
    return next(d, w, x, y, width, height, border, depth, type, visual, mask, attributes);
}

extern "C" int XSelectInput(Display* d, Window w, long mask) {
    return native<decltype(&XSelectInput)>("XSelectInput")(d, w, mask);
}

extern "C" int XMapWindow(Display* d, Window w) {
    return native<decltype(&XMapWindow)>("XMapWindow")(d, w);
}

extern "C" Bool XCheckIfEvent(Display* d, XEvent* event, Bool (*predicate)(Display*, XEvent*, XPointer), XPointer arg) {
    // The real renderer can consume an event and report that none was left.
    native<decltype(&XCheckIfEvent)>("XCheckIfEvent")(d, event, predicate, arg);
    return False;
}

extern "C" void VulkanSteamOverlaySetWindowType(uintptr_t w, int type) {
    if (type == 2) target = w;
}

extern "C" void fixture_queue_events(unsigned int count) {
    for (unsigned int i = 0; i < count; ++i) {
        XEvent event{};
        event.xclient.type = ClientMessage;
        event.xclient.display = last_display;
        event.xclient.window = target;
        event.xclient.format = 32;
        native<decltype(&XPutBackEvent)>("XPutBackEvent")(last_display, &event);
    }
}

extern "C" int fixture_event_count() {
    return native<decltype(&XEventsQueued)>("XEventsQueued")(last_display, QueuedAlready);
}

extern "C" void fixture_close() {
    if (last_display) native<decltype(&XCloseDisplay)>("XCloseDisplay")(last_display);
    last_display = nullptr;
}
