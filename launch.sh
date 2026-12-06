#!/usr/bin/env bash
set -euo pipefail

usage() {
    printf '%s\n' \
        "Usage: $0 [--insecure | --unrestricted] -- <Steam launch command> [args...]" \
        '  --insecure      Default. Add -insecure unless already supplied.' \
        '  --unrestricted Do not add or remove -insecure. Not VAC-approved; use at your own risk.'
}

mode=insecure
case ${1:-} in
    --insecure|--unrestricted) mode=${1#--}; shift ;;
    -h|--help) usage; exit 0 ;;
    --) ;;
    --*) usage >&2; exit 2 ;;
esac
if [[ ${1:-} == -- ]]; then shift; fi
if (( $# == 0 )); then usage >&2; exit 2; fi

here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)
build_dir=${WAYGATE_BUILD_DIR:-$here/build}
if [[ ! -r "$build_dir/libcs2_wayland_overlay.so" ]]; then
    printf 'Build Waygate first: %s\n' "$build_dir/libcs2_wayland_overlay.so" >&2
    exit 2
fi
build_dir=$(cd -- "$build_dir" && pwd -P)
if [[ $build_dir == *[[:space:]:]* ]]; then
    printf 'The build path cannot contain whitespace or colons (LD_PRELOAD syntax).\n' >&2
    exit 2
fi
bridge="$build_dir/libcs2_wayland_overlay.so"

args=("$@")
has_insecure=0
insert_at=${#args[@]}
for ((i = 1; i < ${#args[@]}; ++i)); do
    if [[ ${args[i]} == -insecure ]]; then has_insecure=1; fi
    if [[ ${args[i]} == +* && $insert_at == ${#args[@]} ]]; then insert_at=$i; fi
done

export WAYGATE_ALLOW_UNRESTRICTED=0
if [[ $mode == unrestricted ]]; then
    export WAYGATE_ALLOW_UNRESTRICTED=1
    warning='Unrestricted mode is not VAC-approved. Do not use it on VAC-protected servers.'
    printf '[waygate] %s\n' "$warning" >&2
elif (( ! has_insecure )); then
    args=("${args[@]:0:insert_at}" -insecure "${args[@]:insert_at}")
fi

log=${WAYGATE_LOG:-${XDG_CACHE_HOME:-$HOME/.cache}/cs2-wayland-overlay.log}
(umask 077; mkdir -p -- "$(dirname -- "$log")"; touch -- "$log")
exec >> "$log" 2>&1
printf '\n--- waygate launch %s (%s) ---\n' "$(date -Is)" "$mode"
if [[ $mode == unrestricted ]]; then
    printf '[waygate] %s\n' "$warning"
    if (( has_insecure )); then printf '[waygate] Existing -insecure argument kept.\n'; fi
fi
export SDL_VIDEO_DRIVER=wayland WAYGATE_ENABLE=1
if [[ -r "$build_dir/implicit_layer.d/waygate.json" && ${WAYGATE_NO_EARLY_WSI:-0} != 1 ]]; then
    export VK_ADD_IMPLICIT_LAYER_PATH="$build_dir/implicit_layer.d${VK_ADD_IMPLICIT_LAYER_PATH:+:$VK_ADD_IMPLICIT_LAYER_PATH}"
fi
if [[ ${WAYGATE_STEAM_DEBUG:-0} == 1 ]]; then
    export STEAM_OVERLAY_LOGGING=1 STEAM_OVERLAY_LOGGING_FLUSH=1
fi
export LD_PRELOAD="$bridge${LD_PRELOAD:+:$LD_PRELOAD}"
exec "${args[@]}"
