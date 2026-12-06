#include <cstdio>
#include <cstdlib>
#include <cstring>

extern "C" void SteamAPI_RunCallbacks();
extern "C" int fixture_pump_count();
extern "C" int fixture_delivery_count();

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    const bool expect_delivery = std::strcmp(argv[1], "--expect-callback") == 0;
    if (!expect_delivery && std::strcmp(argv[1], "--expect-pass-through") != 0) return 2;

    int expected_flag_count = -1;
    const char* expected_mode = nullptr;
    int flag_count = 0;
    int insecure_at = argc;
    int first_console_command = argc;
    for (int i = 2; i < argc; ++i) {
        if (std::strcmp(argv[i], "--expect-insecure") == 0) expected_flag_count = 1;
        if (std::strcmp(argv[i], "--expect-no-insecure") == 0) expected_flag_count = 0;
        if (std::strcmp(argv[i], "--expect-offline-mode") == 0) expected_mode = "0";
        if (std::strcmp(argv[i], "--expect-unrestricted-mode") == 0) expected_mode = "1";
        if (std::strcmp(argv[i], "-insecure") == 0) { ++flag_count; insecure_at = i; }
        if (argv[i][0] == '+' && first_console_command == argc) first_console_command = i;
    }
    if (expected_mode) {
        const char* mode = std::getenv("WAYGATE_ALLOW_UNRESTRICTED");
        if (!mode || std::strcmp(mode, expected_mode) != 0) {
            std::fputs("fixture: unexpected launch mode\n", stderr);
            return 1;
        }
    }
    if (expected_flag_count >= 0 && flag_count != expected_flag_count) {
        std::fprintf(stderr, "fixture: expected %d -insecure arguments, got %d\n", expected_flag_count, flag_count);
        return 1;
    }
    if (flag_count && insecure_at >= first_console_command) {
        std::fputs("fixture: -insecure must precede console commands\n", stderr);
        return 1;
    }

    SteamAPI_RunCallbacks();
    if (fixture_pump_count() != 1 || fixture_delivery_count() != (expect_delivery ? 1 : 0)) {
        std::fputs("fixture: unexpected Steam callbacks or forwarding\n", stderr);
        return 1;
    }
    return 0;
}
