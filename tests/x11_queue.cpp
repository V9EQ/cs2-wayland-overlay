#include "x11.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>

#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #expr); std::exit(1); } } while (false)

int main(int argc, char** argv) {
    CHECK(argc == 2);
    if (!std::getenv("DISPLAY")) return 77;
    void* renderer = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    CHECK(renderer);
    waygate::InputWindow input;
    if (const char* error = input.init(renderer)) {
        std::fprintf(stderr, "%s\n", error);
        return std::strstr(error, "cannot open DISPLAY") ? 77 : 1;
    }
    const auto inject = reinterpret_cast<void (*)(unsigned int)>(dlsym(renderer, "fixture_queue_events"));
    const auto count = reinterpret_cast<int (*)()>(dlsym(renderer, "fixture_event_count"));
    const auto cleanup = reinterpret_cast<void (*)()>(dlsym(renderer, "fixture_close"));
    CHECK(inject && count && cleanup);
    for (unsigned int i = 0; i < 200; ++i) {
        const int before = count();
        inject(100);
        CHECK(count() == before + 100);
        input.drain_private_events();
        CHECK(count() == before + 36);
        input.drain_private_events();
        CHECK(count() == 0);
        CHECK(input.motion({static_cast<float>(i), 40}, i * 1000000ULL));
        CHECK(count() == 0);
        input.service();
        input.drain_private_events();
    }
    cleanup();
    dlclose(renderer);
}
