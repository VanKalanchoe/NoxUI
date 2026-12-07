#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${ROOT_DIR}/build"
VCPKG_TOOLCHAIN="${ROOT_DIR}/vendors/vcpkg/scripts/buildsystems/vcpkg.cmake"

ARCH="$(uname -m)"
if [[ "${ARCH}" == "arm64" ]]; then
    VCPKG_TRIPLET="${VCPKG_TRIPLET:-arm64-osx}"
else
    VCPKG_TRIPLET="${VCPKG_TRIPLET:-x64-osx}"
fi

# Options:
#   --xcode     Generate an Xcode project instead of Ninja / Unix Makefiles
#   --headless  Disable SDL3, NoxRHI, UIDemo, and NoxUIEditor (headless core + tests only)
#   --release   Configure Release build type (default: Debug, for single-config generators)
#   --debug     Configure Debug build type
# Any other arguments are forwarded directly to CMake (e.g. -DNOXUI_BUILD_TESTS=OFF).
USE_XCODE=1
HEADLESS=0
BUILD_TYPE="Debug"
EXTRA_ARGS=()

while [[ $# -gt 0 ]]; do
    case "$1" in
        --xcode)
            USE_XCODE=1
            shift
            ;;
        --headless)
            HEADLESS=1
            shift
            ;;
        --release)
            BUILD_TYPE="Release"
            shift
            ;;
        --debug)
            BUILD_TYPE="Debug"
            shift
            ;;
        *)
            EXTRA_ARGS+=("$1")
            shift
            ;;
    esac
done

CMAKE_ARGS=(
    -S "${ROOT_DIR}"
    -B "${BUILD_DIR}"
)

if [[ "${HEADLESS}" -eq 1 ]]; then
    CMAKE_ARGS+=(
        -DNOXUI_BUILD_SDL3_BACKEND=OFF
        -DNOXUI_BUILD_NOXRHI_BACKEND=OFF
        -DNOXUI_BUILD_EXAMPLES=OFF
        -DNOXUI_BUILD_EDITOR_APP=OFF
    )
else
    CMAKE_ARGS+=(
        -DNOXUI_BUILD_SDL3_BACKEND=ON
        -DNOXUI_BUILD_NOXRHI_BACKEND=ON
        -DNOXUI_BUILD_EXAMPLES=ON
        -DNOXUI_BUILD_EDITOR_APP=ON
    )
fi

if [[ "${USE_XCODE}" -eq 1 ]]; then
    echo "Configuring NoxUI for macOS (${VCPKG_TRIPLET}) with Xcode..."
    CMAKE_ARGS+=(-G "Xcode")
elif command -v ninja >/dev/null 2>&1; then
    echo "Configuring NoxUI for macOS (${VCPKG_TRIPLET}) with Ninja (${BUILD_TYPE})..."
    CMAKE_ARGS+=(-G "Ninja" "-DCMAKE_BUILD_TYPE=${BUILD_TYPE}")
else
    echo "Configuring NoxUI for macOS (${VCPKG_TRIPLET}) with Unix Makefiles (${BUILD_TYPE})..."
    CMAKE_ARGS+=(-G "Unix Makefiles" "-DCMAKE_BUILD_TYPE=${BUILD_TYPE}")
fi

if [[ -f "${VCPKG_TOOLCHAIN}" ]]; then
    CMAKE_ARGS+=("-DCMAKE_TOOLCHAIN_FILE=${VCPKG_TOOLCHAIN}" "-DVCPKG_TARGET_TRIPLET=${VCPKG_TRIPLET}")
fi

if [[ ${#EXTRA_ARGS[@]} -gt 0 ]]; then
    CMAKE_ARGS+=("${EXTRA_ARGS[@]}")
fi

if ! cmake "${CMAKE_ARGS[@]}"; then
    echo
    echo "CMake configuration failed. Make sure you ran scripts/install_dependencies.sh first."
    exit 1
fi

echo
if [[ "${USE_XCODE}" -eq 1 ]]; then
    echo "Xcode project generated: \"${BUILD_DIR}/NoxUI.xcodeproj\""
    echo "Open it in Xcode or build with: cmake --build \"${BUILD_DIR}\" --config ${BUILD_TYPE} --parallel"
else
    echo "Build configured in: \"${BUILD_DIR}\""
    echo "Build with: cmake --build \"${BUILD_DIR}\" --parallel"
    echo "Test with:  ctest --test-dir \"${BUILD_DIR}\" --output-on-failure"
fi
