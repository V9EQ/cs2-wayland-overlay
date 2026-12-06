#include "route.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>

#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #expr); std::exit(1); } } while (false)

int main() {
    using namespace waygate;
    Route route;
    constexpr std::size_t tab = 43, mouse = Route::button_base + 1;

    // The game saw Tab down before Steam reported activation.
    CHECK(route.edge(tab, true, false, false));
    route.delivered_down(tab);
    CHECK(!route.edge(tab, true, true, true));
    CHECK(route.edge(tab, false, false, true));
    CHECK(!route.edge(tab, true, false, true));
    CHECK(!route.edge(tab, true, true, false));
    CHECK(!route.edge(tab, false, false, false));
    CHECK(route.edge(tab, true, false, false));

    // Overlay closes while the mouse button is still down.
    CHECK(!route.edge(mouse, true, false, true));
    CHECK(!route.edge(mouse, false, false, false));
    CHECK(route.edge(mouse, true, false, false));
    route.delivered_down(mouse);
    CHECK(route.edge(mouse, false, false, true));

    // An already-installed SDL filter can reject the original press.
    CHECK(route.edge(tab, true, false, false));
    CHECK(!route.edge(tab, false, false, true));

    route.edge(mouse, true, false, true);
    route.reset();
    CHECK(route.edge(mouse, true, false, false));

    MotionBatch motion;
    int sent = 0;
    Point sent_to{};
    uint64_t stamp = 0;
    auto sink = [&](Point point, uint64_t time) {
        sent_to = point;
        stamp = time;
        return ++sent != 3;
    };
    motion.update({5, 6}, 100);
    CHECK(motion.flush(20, sink) && motion.consumed());
    motion.update({7, 8}, 101);
    CHECK(!motion.flush(21, sink) && motion.consumed());
    motion.update({9, 10}, 102);
    CHECK(motion.flush(22, sink, true)); // Flush the final position before a button edge.
    CHECK(sent == 2 && sent_to.x == 9 && sent_to.y == 10 && stamp == 102);
    motion.update({4, 6}, 103);
    CHECK(!motion.flush(25, sink));
    CHECK(motion.flush(26, sink) && !motion.consumed());
    CHECK(!motion.flush(30, sink));
    motion.reset();
    CHECK(!motion.consumed());

    Pointer pointer;
    pointer.resize(1920, 1080, 2400, 1350);
    pointer.center();
    CHECK(pointer.logical().x == 960 && pointer.logical().y == 540);
    CHECK(pointer.pixels().x == 1200 && pointer.pixels().y == 675);
    pointer.relative(8, -8);
    CHECK(pointer.pixels().x == 1210 && pointer.pixels().y == 665);
    pointer.resize(1920, 1080, 2560, 1080);
    CHECK(std::abs(pointer.pixels().x - (968.0f * 2560 / 1920)) < 0.01f);
    CHECK(pointer.pixels().y == 532);
    pointer.relative(10000, -10000);
    CHECK(pointer.logical().x == 1919 && pointer.logical().y == 0);
    pointer.absolute(std::numeric_limits<float>::quiet_NaN(), 2);
    CHECK(pointer.logical().x == 0);
    return 0;
}
