#!/bin/bash
# The contrast test (docs/design/contrast.md). Needs the libctru and citro headers.
#   tools/contrast_test/run.sh [picture directory]
# For revert_check.py: CONTRAST_SOURCE is another source directory, CONTRAST_OUT keeps the objects
# and CONTRAST_ONLY lists the files to compile, taking the other objects from CONTRAST_OUT.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/../.."
src=${CONTRAST_SOURCE:-source}
out=${CONTRAST_OUT:-}
if [[ -z $out ]]; then
    out=$(mktemp -d "${TMPDIR:-/tmp}/contrast.XXXXXXXX")
    trap 'rm -rf -- "$out"' EXIT
fi
headers=${DEVKITPRO:-/opt/devkitpro}/libctru/include
mkdir -p "$out/include"
for h in 3ds.h 3ds citro2d.h citro3d.h c2d c3d tex3ds.h; do ln -sfn "$headers/$h" "$out/include/$h"; done

flags=(-std=gnu++17 -O1 -fno-rtti -fno-exceptions -fpermissive -w -ffunction-sections -fdata-sections
       -Itools/contrast_test/compat -isystem "$out/include" "-I$src")
files=("$src"/ui/*.cpp "$src"/ui/book_pages/*.cpp "$src"/quest/*.cpp "$src"/net/*.cpp
       "$src"/render/{ui,ui_font}.cpp "$src"/world/{battle_fx,toon_dna,fish_tables,fish_logic,place,battle}.cpp "$src"/game/{front_end,clerk_logic}.cpp
       tools/contrast_test/{host_draw,stubs,contrast_test}.cpp tools/nettest/log_host.cpp)
compile() {
    local file=$1 object
    object="$out/$(basename "$file" .cpp).o"
    shift
    [[ -n ${CONTRAST_ONLY:-} && " $CONTRAST_ONLY " != *" $file "* ]] && return
    # The sockets are POSIX on a host, so the network code is built without __3DS__.
    local system=(-D__3DS__)
    [[ $file == */net/* ]] && system=()
    "${CXX:-g++}" "$@" "${system[@]}" -c "$file" -o "$object"
}
export -f compile
export out CXX
printf '%s\0' "${files[@]}" | xargs -0 -P "${JOBS:-4}" -I{} bash -c 'compile "$@"' _ {} "${flags[@]}"
objects=()
for f in "${files[@]}"; do objects+=("$out/$(basename "$f" .cpp).o"); done
# Code the scenes never reach is dropped, and with it the libraries it would need.
"${CXX:-g++}" -Wl,--gc-sections "${objects[@]}" -o "$out/contrast_test"
"$out/contrast_test" . "$@"
