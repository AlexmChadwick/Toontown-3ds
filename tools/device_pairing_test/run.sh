#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
ulimit -c 0
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
flags=(-Isource -std=c++17 -fno-exceptions -fno-rtti -Wall -Wextra -Werror)
if [[ -n "${DEVKITARM:-}" ]]; then
    "$DEVKITARM/bin/arm-none-eabi-g++" "${flags[@]}" -D__3DS__ -march=armv6k -mtune=mpcore \
        -mfloat-abi=hard -mtp=soft -O2 -c tools/device_pairing_test/state.cpp -o "$work/arm.o"
fi
flags+=(-O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=all)
"${CXX:-c++}" "${flags[@]}" tools/device_pairing_test/state.cpp -o "$work/state"
"$work/state"
if [[ -n "${TT_WEB_ROOT:-}" ]]; then
    "${CXX:-c++}" "${flags[@]}" tools/device_pairing_test/contract.cpp -o "$work/contract"
    "${NODE:-node}" tools/device_pairing_test/contract.mjs "$work/contract" "$work"
fi
