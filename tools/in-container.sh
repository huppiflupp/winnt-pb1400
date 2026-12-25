#!/bin/bash
# in-container.sh CMD... : run a command in the PowerPC compiler container, project mounted at its own path
R=$(cd "$(dirname "$0")/.." && pwd); I=localhost/winnt-ppcgcc
podman image exists $I || podman build -t $I -f "$R/tools/Containerfile" "$R/tools"
exec podman run --rm --security-opt label=disable --network none -v "$R:$R" -w "$PWD" $I "$@"
