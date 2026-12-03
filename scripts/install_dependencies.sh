#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
VENDORS_DIR="${ROOT_DIR}/vendors"

if [[ "$(uname -s)" != "Darwin" ]]; then
    echo "WARNING: This script is tailored for macOS (detected $(uname -s)). Continuing anyway..."
fi

# Options:
#   --minimal  Install only core required vcpkg packages (glm, yaml-cpp, freetype)
#              and skip optional ThorVG + FFmpeg for a much faster first test.
MINIMAL=0
while [[ $# -gt 0 ]]; do
    case "$1" in
        --minimal)
            MINIMAL=1
            shift
            ;;
        *)
            echo "Unknown option: $1"
            exit 1
            ;;
    esac
done

ARCH="$(uname -m)"
if [[ "${ARCH}" == "arm64" ]]; then
    VCPKG_TRIPLET="${VCPKG_TRIPLET:-arm64-osx}"
else
    VCPKG_TRIPLET="${VCPKG_TRIPLET:-x64-osx}"
fi

mkdir -p "${VENDORS_DIR}"

echo "============================================================================"
echo "Installing NoxUI headless dependencies (macOS, ${VCPKG_TRIPLET}) into:"
echo "  ${VENDORS_DIR}"
echo "Skipped on macOS until NoxRHI's Metal backend is ready:"
echo "  - NoxRHI (+ VMA-Hpp, D3D12MA, Slang)"
echo "  - SDL3 / stb (UIDemo & NoxUIEditor windowed apps)"
echo "============================================================================"

# ----------------------------------------------------------------------------
# 1. msdf-atlas-gen (v1.4, includes msdfgen submodule)
# ----------------------------------------------------------------------------
MSDF_ATLAS_VERSION="v1.4"
MSDF_ATLAS_DIR="${VENDORS_DIR}/msdf-atlas-gen"
if [[ ! -f "${MSDF_ATLAS_DIR}/msdf-atlas-gen/msdf-atlas-gen.h" ]]; then
    echo "[1/2] Cloning msdf-atlas-gen (${MSDF_ATLAS_VERSION})..."
    rm -rf "${MSDF_ATLAS_DIR}"
    git clone --recursive --depth 1 --branch "${MSDF_ATLAS_VERSION}" https://github.com/Chlumsky/msdf-atlas-gen.git "${MSDF_ATLAS_DIR}"
else
    echo "[1/2] msdf-atlas-gen already present, skipping."
fi

# ----------------------------------------------------------------------------
# 2. vcpkg + glm, yaml-cpp, freetype (+ optional thorvg, LGPL ffmpeg)
# ----------------------------------------------------------------------------
VCPKG_ROOT="${VENDORS_DIR}/vcpkg"
if [[ ! -x "${VCPKG_ROOT}/vcpkg" ]]; then
    if [[ ! -d "${VCPKG_ROOT}/.git" ]]; then
        echo "[2/2] Cloning vcpkg into \"${VCPKG_ROOT}\"..."
        rm -rf "${VCPKG_ROOT}"
        git clone https://github.com/Microsoft/vcpkg.git "${VCPKG_ROOT}"
    else
        echo "[2/2] vcpkg repository already cloned, bootstrapping..."
    fi
    (cd "${VCPKG_ROOT}" && ./bootstrap-vcpkg.sh -disableMetrics)
else
    echo "[2/2] vcpkg executable already present."
fi

VCPKG_CACHE_DIR="${TMPDIR:-/tmp}/vcpkg-cache"
mkdir -p "${VCPKG_CACHE_DIR}"
export VCPKG_BINARY_SOURCES="clear;files,${VCPKG_CACHE_DIR},readwrite"

if [[ "${MINIMAL}" -eq 1 ]]; then
    echo "Installing core NoxUI vcpkg packages (glm, yaml-cpp, freetype) for ${VCPKG_TRIPLET}..."
    "${VCPKG_ROOT}/vcpkg" install glm yaml-cpp freetype --triplet="${VCPKG_TRIPLET}"
else
    echo "Installing NoxUI vcpkg packages (glm, yaml-cpp, freetype, thorvg, LGPL ffmpeg) for ${VCPKG_TRIPLET}..."
    "${VCPKG_ROOT}/vcpkg" install glm yaml-cpp freetype thorvg "ffmpeg[core,avcodec,avformat,swscale,dav1d]" --triplet="${VCPKG_TRIPLET}"
fi

echo
echo "All macOS headless NoxUI dependencies are ready in \"${VENDORS_DIR}\"."
