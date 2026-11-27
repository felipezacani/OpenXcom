#!/usr/bin/env bash
# Compiles the GPU renderer's shaders into C headers for every shader format SDL can use:
# SPIR-V (Vulkan), MSL (Metal) and DXIL (Direct3D 12).
# Requires the shadercross CLI from SDL_shadercross, on the PATH or in $SHADERCROSS.
# The generated headers are committed, so building the game doesn't need it.

set -e
cd "$(dirname "$0")"
SHADERCROSS="${SHADERCROSS:-shadercross}"

make-header() {
    xxd -i "$1" | sed \
        -e 's/^unsigned /const unsigned /g' \
        -e 's,^const,static const,' \
        > "$1.h"
}

for filename in *.hlsl; do
    for format in spv msl dxil; do
        "$SHADERCROSS" "$filename" -o "${filename/.hlsl/.$format}"
        make-header "${filename/.hlsl/.$format}"
        rm "${filename/.hlsl/.$format}"
    done
done
