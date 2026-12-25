#!/bin/bash
# build.sh [make options] : build build/pb1400arc.elf in the compiler container
cd "$(dirname "$0")" && exec ../tools/in-container.sh make -f pb1400.mk -j12 "$@"
