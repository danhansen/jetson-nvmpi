#!/usr/bin/env bash
# Run with the mock libnvmpi dependencies in LD_LIBRARY_PATH. The input must
# contain six HEVC packets; development tests use a six-frame ordinary SDR MP4.
set -euo pipefail
: "${FFMPEG:?Set FFMPEG to the matching nvmpi-enabled executable}"
clip=${1:?usage: check-decoder-errors.sh six-frame.mp4}
# Refuse a hardware run. The double check also ensures libnvmpi's link
# dependency will actually resolve to the model.
: "${NVMPI_MOCK_DIR:?Set NVMPI_MOCK_DIR to the mock library directory}"
: "${NVMPI_LIB:?Set NVMPI_LIB to the libnvmpi.so.1 under test}"
resolved=$(ldd "$NVMPI_LIB" | awk '$1 == "libv4l2.so.0" {print $3}')
[[ "$(realpath "$resolved")" == "$(realpath "$NVMPI_MOCK_DIR/libv4l2.so.0")" ]]
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
for spec in none dqevent@1 reqbufs@2 streamon@2 dqbuf@1 dqbuf@4; do
    err=0
    fault=$spec
    [[ $spec != none ]] || fault=""
    NVMPI_MOCK_FAULT="$fault" timeout -k 2 20 "$FFMPEG" -nostdin -y -v warning \
        -max_error_rate 0 -c:v hevc_nvmpi -i "$clip" -vf 'setpts=N/(24*TB)' \
        -an -fps_mode passthrough -abort_on empty_output -f framemd5 "$dir/$spec.md5" || err=$?
    frames=$(awk '/^[0-9]+,/ {n++} END{print n+0}' "$dir/$spec.md5")
    case "$spec" in
        none) [[ $err == 0 && $frames == 6 ]];;
        dqbuf@4) [[ $err == 69 && $frames == 3 ]];;
        *) [[ $err == 69 && $frames == 0 ]];;
    esac
done
