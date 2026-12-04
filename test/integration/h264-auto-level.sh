#!/usr/bin/env bash
# Hardware regression for Xavier NX. Supply an SDR clip at least 12 frames long.
# FFMPEG must include h264_nvmpi and use the libnvmpi under test.
set -euo pipefail
clip=${1:?usage: h264-auto-level.sh input.mp4}
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
for level in auto 4.1; do
    "${FFMPEG:-ffmpeg}" -nostdin -v error -i "$clip" -an -frames:v 12 \
        -vf scale=1280:720,fps=24 -c:v h264_nvmpi -b:v 4M -level:v "$level" "$dir/$level.mp4"
    actual=$("${FFPROBE:-ffprobe}" -v error -select_streams v:0 -show_entries stream=level \
        -of default=nw=1:nk=1 "$dir/$level.mp4")
    echo "720p24: requested $level, encoded level_idc=$actual"
    if [[ $level == auto ]]; then
        # On Xavier this rendition fits level 3.1. Catch the forced 5.1 default.
        [[ $actual =~ ^[0-9]+$ ]] && (( actual >= 31 && actual <= 41 )) || exit 1
    else
        [[ $actual == 41 ]] || exit 1
    fi
done
