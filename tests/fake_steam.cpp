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

extern "C" void SteamAPI_RegisterCallback(Callback* callback, int id) {
    if (id != 331 || callback->size() != 12) return;
    callback->id = id;
    callback->flags |= 1;
    subscriber = callback;
}

extern "C" void SteamAPI_RunCallbacks() {
    if (!subscriber) {
        std::puts("fixture: original pump without registration");
        return;
    }
    uint8_t message[12]{1};
    subscriber->run(message);
    std::puts("fixture: callback delivered");
}
