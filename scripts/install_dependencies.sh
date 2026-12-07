#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
VENDORS_DIR="${ROOT_DIR}/vendors"

if [[ "$(uname -s)" != "Darwin" ]]; then
    echo "WARNING: This script is tailored for macOS (detected $(uname -s)). Continuing anyway..."
fi

# Options:
#   --minimal   Install core vcpkg packages (glm, yaml-cpp, freetype, sdl3, stb)
#               and skip optional ThorVG + FFmpeg for a faster first test.
#   --headless  Skip NoxRHI (Slang + metal-cpp) and SDL3/stb (headless core + tests only).
MINIMAL=0
HEADLESS=0
while [[ $# -gt 0 ]]; do
    case "$1" in
        --minimal)
            MINIMAL=1
            shift
            ;;
        --headless)
            HEADLESS=1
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
    SLANG_ARCH="aarch64"
    VCPKG_TRIPLET="${VCPKG_TRIPLET:-arm64-osx}"
else
    SLANG_ARCH="x86_64"
    VCPKG_TRIPLET="${VCPKG_TRIPLET:-x64-osx}"
fi

mkdir -p "${VENDORS_DIR}"

echo "============================================================================"
echo "Installing NoxUI dependencies (macOS ${SLANG_ARCH} / ${VCPKG_TRIPLET}) into:"
echo "  ${VENDORS_DIR}"
echo "Skipped on macOS (Windows/Vulkan-only):"
echo "  - VulkanMemoryAllocator-Hpp"
echo "  - D3D12MemoryAllocator"
echo "============================================================================"

# ----------------------------------------------------------------------------
# 1. NoxRHI (cloned into vendors/NoxRHI + macOS Metal 4 deps: Slang, metal-cpp)
# ----------------------------------------------------------------------------
NOXRHI_GIT_URL="${NOXRHI_GIT_URL:-https://github.com/VanKalanchoe/NoxRHI.git}"
NOXRHI_DIR="${VENDORS_DIR}/NoxRHI"

if [[ "${HEADLESS}" -eq 1 ]]; then
    echo "[1/3] Skipping NoxRHI (--headless)."
else
    if [[ ! -f "${NOXRHI_DIR}/CMakeLists.txt" ]]; then
        echo "[1/3] Cloning NoxRHI into \"${NOXRHI_DIR}\"..."
        rm -rf "${NOXRHI_DIR}"
        git clone --depth 1 "${NOXRHI_GIT_URL}" "${NOXRHI_DIR}"
    else
        echo "[1/3] NoxRHI already present in \"${NOXRHI_DIR}\", skipping clone."
    fi

    # Install NoxRHI's macOS Metal 4 dependencies (Slang + Apple metal-cpp; skip NoxRHI standalone examples)
    if [[ -x "${NOXRHI_DIR}/scripts/install_dependencies.sh" ]]; then
        echo "      Installing NoxRHI macOS dependencies (Slang + metal-cpp)..."
        "${NOXRHI_DIR}/scripts/install_dependencies.sh" --no-examples
    else
        NOXRHI_VENDORS="${NOXRHI_DIR}/vendors"
        mkdir -p "${NOXRHI_VENDORS}"

        SLANG_VERSION="2026.22.1"
        SLANG_URL="https://github.com/shader-slang/slang/releases/download/v${SLANG_VERSION}/slang-${SLANG_VERSION}-macos-${SLANG_ARCH}.zip"
        SLANG_DIR="${NOXRHI_VENDORS}/slang"
        SLANG_ZIP="${TMPDIR:-/tmp}/noxui-slang-${SLANG_VERSION}-macos-${SLANG_ARCH}.zip"
        if [[ ! -f "${SLANG_DIR}/lib/libslang-compiler.dylib" && ! -f "${SLANG_DIR}/lib/libslang.dylib" ]]; then
            echo "      Downloading Slang ${SLANG_VERSION} (macos-${SLANG_ARCH})..."
            curl -fSL "${SLANG_URL}" -o "${SLANG_ZIP}"
            rm -rf "${SLANG_DIR}"
            mkdir -p "${SLANG_DIR}"
            if command -v unzip >/dev/null 2>&1; then
                unzip -q -o "${SLANG_ZIP}" -d "${SLANG_DIR}"
            else
                tar -xf "${SLANG_ZIP}" -C "${SLANG_DIR}"
            fi
            rm -f "${SLANG_ZIP}"
            echo "${SLANG_VERSION}-macos-${SLANG_ARCH}" > "${SLANG_DIR}/NOXRHI_SLANG_VERSION"
        fi

        METAL_CPP_TAG="release/metal-cpp_macOS27.0.1_iOS27.0.1"
        METAL_CPP_DIR="${NOXRHI_VENDORS}/metal-cpp"
        if [[ ! -f "${METAL_CPP_DIR}/Metal/Metal.hpp" ]]; then
            echo "      Cloning Apple metal-cpp (${METAL_CPP_TAG})..."
            rm -rf "${METAL_CPP_DIR}"
            git clone --depth 1 --branch "${METAL_CPP_TAG}" https://github.com/apple/metal-cpp "${METAL_CPP_DIR}"
        fi
    fi
fi

# ----------------------------------------------------------------------------
# 2. msdf-atlas-gen (v1.4, includes msdfgen submodule)
# ----------------------------------------------------------------------------
MSDF_ATLAS_VERSION="v1.4"
MSDF_ATLAS_DIR="${VENDORS_DIR}/msdf-atlas-gen"
if [[ ! -f "${MSDF_ATLAS_DIR}/msdf-atlas-gen/msdf-atlas-gen.h" ]]; then
    echo "[2/3] Cloning msdf-atlas-gen (${MSDF_ATLAS_VERSION})..."
    rm -rf "${MSDF_ATLAS_DIR}"
    git clone --recursive --depth 1 --branch "${MSDF_ATLAS_VERSION}" https://github.com/Chlumsky/msdf-atlas-gen.git "${MSDF_ATLAS_DIR}"
else
    echo "[2/3] msdf-atlas-gen already present, skipping."
fi

# ----------------------------------------------------------------------------
# 3. vcpkg + glm, yaml-cpp, freetype, sdl3, stb (+ optional thorvg, LGPL ffmpeg)
# ----------------------------------------------------------------------------
VCPKG_ROOT="${VENDORS_DIR}/vcpkg"
if [[ ! -x "${VCPKG_ROOT}/vcpkg" ]]; then
    if [[ ! -d "${VCPKG_ROOT}/.git" ]]; then
        echo "[3/3] Cloning vcpkg into \"${VCPKG_ROOT}\"..."
        rm -rf "${VCPKG_ROOT}"
        git clone https://github.com/Microsoft/vcpkg.git "${VCPKG_ROOT}"
    else
        echo "[3/3] vcpkg repository already cloned, bootstrapping..."
    fi
    (cd "${VCPKG_ROOT}" && ./bootstrap-vcpkg.sh -disableMetrics)
else
    echo "[3/3] vcpkg executable already present."
fi

VCPKG_CACHE_DIR="${TMPDIR:-/tmp}/vcpkg-cache"
mkdir -p "${VCPKG_CACHE_DIR}"
export VCPKG_BINARY_SOURCES="clear;files,${VCPKG_CACHE_DIR},readwrite"

VCPKG_PKGS=(glm yaml-cpp freetype)
if [[ "${HEADLESS}" -eq 0 ]]; then
    VCPKG_PKGS+=(sdl3 stb)
fi
if [[ "${MINIMAL}" -eq 0 ]]; then
    VCPKG_PKGS+=(thorvg "ffmpeg[core,avcodec,avformat,swscale,dav1d]")
fi

echo "Installing NoxUI vcpkg packages (${VCPKG_PKGS[*]}) for ${VCPKG_TRIPLET}..."
"${VCPKG_ROOT}/vcpkg" install "${VCPKG_PKGS[@]}" --triplet="${VCPKG_TRIPLET}"

echo
echo "All macOS NoxUI dependencies are ready in \"${VENDORS_DIR}\"."
