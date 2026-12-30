#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
IMAGE="localhost/basalt-manager-builder:fc45"
BUILD_DIR="${ROOT_DIR}/build"

if ! podman image exists "${IMAGE}"; then
    echo "Building container image ${IMAGE}..."
    podman build -t "${IMAGE}" -f "${ROOT_DIR}/Containerfile.build" "${ROOT_DIR}"
fi

mkdir -p "${BUILD_DIR}"

podman run --rm \
    --userns=keep-id \
    -v "${ROOT_DIR}:/src:Z" \
    -w /src \
    "${IMAGE}" \
    bash -lc '
        set -euo pipefail
        cmake -S /src -B /src/build -G Ninja \
            -DCMAKE_BUILD_TYPE=Release \
            -DCMAKE_INTERPROCEDURAL_OPTIMIZATION=OFF
        cmake --build /src/build --parallel
        strip --strip-unneeded /src/build/basalt-manager || true
    '

echo "Built binary: ${BUILD_DIR}/basalt-manager"
ls -lh "${BUILD_DIR}/basalt-manager"
