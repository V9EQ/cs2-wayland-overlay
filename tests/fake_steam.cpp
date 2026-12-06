#include <cstdint>
#include <cstdio>

struct Callback {
    virtual void run(void*) = 0;
    virtual void run(void*, bool, uint64_t) = 0;
    virtual int size() = 0;
    uint8_t flags;
    int id;
};
static Callback* subscriber = nullptr;
static int pump_count = 0;
static int delivery_count = 0;

extern "C" int fixture_pump_count() { return pump_count; }
extern "C" int fixture_delivery_count() { return delivery_count; }

extern "C" void SteamAPI_RegisterCallback(Callback* callback, int id) {
    if (id != 331 || callback->size() != 12) return;
    callback->id = id;
    callback->flags |= 1;
    subscriber = callback;
}

extern "C" void SteamAPI_RunCallbacks() {
    ++pump_count;
    if (!subscriber) {
        std::puts("fixture: original pump without registration");
        return;
    }
    uint8_t message[12]{1};
    subscriber->run(message);
    ++delivery_count;
    std::puts("fixture: callback delivered");
}
