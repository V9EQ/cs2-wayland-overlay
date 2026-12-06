# Contributing

Build and run `ctest --test-dir build --output-on-failure` before submitting a change. The automated suite covers input routing, the compatibility window's private X11 queue, Steamworks callback forwarding against a fixture, launch modes, and Vulkan instance forwarding. The X11 test uses an existing `DISPLAY` or can be run with `xvfb-run -a`; it does not launch CS2. When changing behavior that depends on Valve's renderer, also describe an offline CS2 test with `--insecure` and the result.

Keep the Vulkan layer limited to initialization and preserve the native Wayland game backend. Don't make blocking calls on a per-frame render path, intercept other applications' input, or add anti-cheat evasion. Prefer smaller changes with a regression test where possible. Use English for identifiers, comments, logs, and documentation.

Use Conventional Commits in the imperative, for example:

```text
fix: preserve mouse releases when the overlay closes
test: verify native input returns after focus loss
docs: explain Steam renderer diagnostics
```
