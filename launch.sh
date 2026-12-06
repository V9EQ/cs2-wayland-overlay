#!/usr/bin/env bash
set -euo pipefail

here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)
bridge="$here/build/libcs2_wayland_overlay.so"
if [[ $# == 0 || ! -r "$bridge" ]]; then
    printf 'Usage: %s <Steam launch command> -insecure\n' "$0" >&2
    printf 'Build the bridge first: %s\n' "$bridge" >&2
    exit 2
fi

log=${WAYGATE_LOG:-${XDG_CACHE_HOME:-$HOME/.cache}/cs2-wayland-overlay.log}
mkdir -p -- "$(dirname -- "$log")"
exec >> "$log" 2>&1
printf '\n--- waygate launch %s ---\n' "$(date -Is)"
export SDL_VIDEO_DRIVER=wayland WAYGATE_ENABLE=1
if [[ -r "$here/build/implicit_layer.d/waygate.json" && ${WAYGATE_NO_EARLY_WSI:-0} != 1 ]]; then
    export VK_ADD_IMPLICIT_LAYER_PATH="$here/build/implicit_layer.d${VK_ADD_IMPLICIT_LAYER_PATH:+:$VK_ADD_IMPLICIT_LAYER_PATH}"
fi
if [[ ${WAYGATE_STEAM_DEBUG:-0} == 1 ]]; then
    export STEAM_OVERLAY_LOGGING=1 STEAM_OVERLAY_LOGGING_FLUSH=1
fi
export LD_PRELOAD="$bridge${LD_PRELOAD:+:$LD_PRELOAD}"
exec "$@"
