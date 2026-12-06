# Troubleshooting

Start with `--insecure`, the stock Steam Overlay enabled, and other overlay bridges removed. Do not unset `DISPLAY`: Waygate needs it for the compatibility window. CS2 still runs through SDL Wayland. If investigating a Vulkan layer conflict, also try one run without MangoHud.

Waygate appends logs to `${XDG_CACHE_HOME:-$HOME/.cache}/cs2-wayland-overlay.log`. Set `WAYGATE_LOG` to use another file. To extract only Waygate messages:

```sh
grep -aF '[waygate' "${XDG_CACHE_HOME:-$HOME/.cache}/cs2-wayland-overlay.log" | tail -60
```

| Log or symptom | What to check |
| --- | --- |
| No `preload reached the CS2 process` | Check the launcher path, native Linux build, and Steam launch options. Warnings about the wrong ELF class from unrelated 32-bit runtime subprocesses do not by themselves mean the 64-bit game failed to load the bridge. |
| `X11 window registered during SDL input setup` | The fallback ran, not early Vulkan registration. Check that the build produced `build/implicit_layer.d/waygate.json` and that `WAYGATE_NO_EARLY_WSI=1` is not set. `VK_IMPLICIT_LAYER_PATH` can override the loader's additive search path. |
| `Steamworks reports overlay disabled` | Check the global and per-game Steam Overlay settings. The initial message can also mean the renderer is not ready yet. |
| Overlay opens but clicks do not reach it | Look for `Steam X11 button press`, `Steam X11 Shift+Tab`, and `X11 input: ... consumed=...`. A consumed event confirms the transport intercepted it, not that a button was hit. |
| Clicks are offset | Compare at 100% display scale and with a non-stretched game resolution. Try `WAYGATE_LOGICAL_COORDS=1` to compare logical versus pixel coordinates. |
| Cursor is duplicated or stuck | Try `WAYGATE_NO_CURSOR=1`. The Wayland cursor is independent of input routing. |

Put an environment variable **before** `/bin/bash` in the Steam launch options. `WAYGATE_STEAM_DEBUG=1` enables Steam's own renderer logging, which can appear in `/tmp/gameoverlayrenderer.<pid>.log`. Use it only for transport diagnosis; it forces log flushes and should be off during performance comparisons.

For stalls, `WAYGATE_PROFILE=1` logs Steamworks call time, X11 call maxima, and gaps between Steam callback ticks. Callback gaps are **not** frame times. `WAYGATE_NO_IDLE_SERVICE=1` disables the idle X11 poll for an A/B test and can make an open overlay less responsive. Reproduce in the same menu or offline training scene when comparing traces.

When reporting a bug, include the relevant log lines, Steam client build, desktop/compositor, scale, window mode, and whether CS2 was in the menu or holding a pointer lock in-game. Redact account details and unrelated Steam logs. Do not report tests run on a VAC-protected server as a supported configuration.
