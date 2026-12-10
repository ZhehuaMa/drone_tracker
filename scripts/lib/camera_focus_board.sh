#!/usr/bin/env bash
# Private board helper for camera_focus_viewer.py. Stdin carries host heartbeats.
set -euo pipefail

fail() { printf 'Camera preview: %s\n' "$*" >&2; exit 1; }

preflight() {
    [[ $(id -u) == 0 ]] || fail 'ADB shell must run as root.'
    local tool element topology format crop
    for tool in tr systemctl fuser ss v4l2-ctl media-ctl gst-inspect-1.0 gst-launch-1.0 flock timeout; do
        command -v "$tool" >/dev/null || fail "Missing board command: $tool"
    done
    [[ $(tr -d '\000\015' </proc/device-tree/model) == 'HZ-RK3576_WuKong Board' ]] \
        || fail 'Unsupported board model.'
    topology=$(media-ctl -d /dev/media0 -p)
    [[ $topology == *'m00_b_sc233hgs 0-0030'* ]] || fail 'SC233HGS sensor not found.'
    [[ $(media-ctl -d /dev/media2 -e rkisp_selfpath) == /dev/video23 ]] \
        || fail 'Expected ISP selfpath /dev/video23 not found.'
    format=$(v4l2-ctl -d /dev/video23 --get-fmt-video)
    [[ $format == *'1920/1200'* && $format == *"'NV12'"* ]] \
        || fail 'Expected /dev/video23 NV12 at 1920x1200.'
    crop=$(v4l2-ctl -d /dev/video23 --get-selection=target=crop)
    [[ $crop == *'Left 0, Top 0, Width 1920, Height 1200'* ]] \
        || fail 'Expected full-frame crop 0,0,1920,1200.'
    for element in v4l2src queue mpph264enc h264parse tcpserversink; do
        gst-inspect-1.0 "$element" >/dev/null || fail "Missing GStreamer element: $element"
    done
}

preflight
if [[ ${1:-} == --check ]]; then
    echo 'Camera preflight passed.'
    exit 0
fi
[[ $# == 0 ]] || fail 'Unexpected helper arguments.'

# Serialize sessions before inspecting or changing tracker state.
exec 9>/run/lock/drone-camera-focus.lock
flock -n 9 || fail 'Another camera focus session is running.'
preview_pid=
restore_tracker=0
cleanup() {
    local result=$? attempt
    trap '' HUP INT TERM
    trap - EXIT
    if [[ -n "$preview_pid" ]]; then
        kill -TERM "$preview_pid" 2>/dev/null || true
        for ((attempt=0; attempt<50; attempt++)); do
            kill -0 "$preview_pid" 2>/dev/null || break
            sleep 0.1
        done
        kill -KILL "$preview_pid" 2>/dev/null || true
        wait "$preview_pid" 2>/dev/null || true
    fi
    if (( restore_tracker )); then
        if timeout 15 systemctl start drone-tracker.service \
            && systemctl is-active --quiet drone-tracker.service; then
            echo TRACKER_RESTORED
        else
            echo 'Tracker restoration failed; inspect drone-tracker.service.' >&2
            result=1
        fi
    fi
    exit "$result"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' HUP TERM

listeners=$(ss -Hltn '( sport = :5600 )') || fail 'Cannot inspect board port 5600.'
[[ -z $listeners ]] || fail 'Board port 5600 is occupied.'
state=$(systemctl is-active drone-tracker.service) || true
case $state in
    active|activating|reloading)
        restore_tracker=1
        timeout 15 systemctl stop drone-tracker.service
        ! systemctl is-active --quiet drone-tracker.service || fail 'Tracker did not stop.'
        ;;
    inactive|failed) ;;
    *) fail "Cannot determine tracker state: $state" ;;
esac
if fuser -s /dev/video22 /dev/video23; then
    fail 'Camera is in use by another process.'
fi

# The encoder owns the camera until cleanup waits for it, then restores tracker.
gst-launch-1.0 -e \
    v4l2src device=/dev/video23 io-mode=mmap ! \
    video/x-raw,format=NV12,width=1920,height=1200,framerate=60/1 ! \
    queue max-size-buffers=2 leaky=downstream ! \
    mpph264enc bps=24000000 gop=30 header-mode=each-idr max-pending=2 level=51 ! \
    h264parse config-interval=-1 ! \
    video/x-h264,stream-format=byte-stream,alignment=au ! \
    tcpserversink host=127.0.0.1 port=5600 sync=false sync-method=next-keyframe </dev/null &
preview_pid=$!
for ((attempt=0; attempt<60; attempt++)); do
    kill -0 "$preview_pid"
    listeners=$(ss -Hltn '( sport = :5600 )') || fail 'Cannot inspect board port 5600.'
    if [[ -n $listeners ]]; then
        echo PREVIEW_READY
        break
    fi
    sleep 0.1
done
(( attempt < 60 )) || fail 'Encoder startup timed out.'
while IFS= read -r -t 12 heartbeat; do
    kill -0 "$preview_pid"
done
