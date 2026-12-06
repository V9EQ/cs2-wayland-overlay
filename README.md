# Waygate

An experimental input bridge for **Steam Overlay in native Linux Counter-Strike 2 on Wayland**. It lets the stock overlay receive mouse clicks, dragging, scrolling, and basic keyboard input without switching the game to Proton or Xwayland.

Waygate is unofficial and not VAC-approved. **Use `--insecure` for testing. Do not use Waygate on VAC-protected servers.** An Xwayland connection is still needed for a small compatibility window; CS2 itself remains a native Wayland client.

## Build

Requirements: x86-64 Linux, Bash, a C++17 compiler, CMake 3.20+, pkg-config, SDL 3.2+ headers, libX11, and libwayland-client. Install Vulkan headers to build without fetching dependencies. Otherwise CMake fetches a checksum-pinned archive from Khronos. Keep the checkout path free of spaces and colons because of `LD_PRELOAD` parsing.

On Arch Linux:

```sh
sudo pacman -S --needed base-devel cmake pkgconf sdl3 libx11 wayland vulkan-headers
```

From the checkout:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

## Run from Steam

Keep the native Linux version of CS2 and its Steam Linux Runtime. Enable the stock Steam Overlay. Remove any other Steam overlay bridge from the game's launch options for the first test.

Set **CS2 → Properties → General → Launch Options** to one of the following. Replace `/absolute/path/to/waygate` with the path to the checkout.

### Offline testing — default

```text
/bin/bash /absolute/path/to/waygate/launch.sh --insecure -- %command%
```

The launcher adds the game's `-insecure` argument if it is not already present. Trailing game arguments such as `-nojoy +exec autoexec.cfg` are supported. Press **Shift+Tab** to open and close the overlay. **Ctrl+Shift+F12** releases Waygate's input filter in an emergency; it does not close Steam's UI.

### Unrestricted — explicit opt-in, at your own risk

```text
/bin/bash /absolute/path/to/waygate/launch.sh --unrestricted -- %command%
```

The launcher does not add or remove `-insecure` in this mode. Existing Steam and game restrictions still apply. This mode does **not** bypass anti-cheat, imply VAC safety, or guarantee access to official servers.

To stop using Waygate, remove its launcher from the launch options. Nothing is installed into the game or Steam. Preserve `SDL_VIDEO_DRIVER=wayland` in your own launch options if you want CS2 to stay on Wayland without Waygate.

## How it works

- A small Vulkan instance layer registers the compatibility window **before** Wayland surface creation. It does not hook `vkQueuePresentKHR`, create a swapchain, or render the overlay.
- An SDL3 filter receives CS2's mouse and keyboard events. When Steam confirms activation, Waygate relays them to the loaded Steam renderer's X11 input path. It leaves rejected events with the game and tracks which press gets the corresponding release.
- Waygate uses Steamworks to request opening the Friends overlay and to observe activation. Closing through Shift+Tab uses the renderer's input path. A click-through Wayland subsurface draws a cursor when needed.

This is not a new overlay renderer or a general Wayland proxy. It depends on private Steam renderer interfaces that can change with an update. SDL filtering does not block input polled outside its event queue. Gamepads, IME, and custom overlay hotkeys are out of scope. FPS and latency improvements over other bridges have not been benchmarked.

## Support

- [Troubleshooting and logs](docs/troubleshooting.md)
- [Contributing and tests](CONTRIBUTING.md)
- [MIT License](LICENSE)

The early-registration approach was inspired by [DekoDX/ge-steam-overlay-wayland](https://github.com/DekoDX/ge-steam-overlay-wayland) and the [native CS2 reproduction report](https://github.com/ValveSoftware/csgo-osx-linux/issues/4689). Waygate is a separate implementation, not a fork. Valve tracks native Wayland overlay input in [steam-for-linux #8020](https://github.com/ValveSoftware/steam-for-linux/issues/8020).
