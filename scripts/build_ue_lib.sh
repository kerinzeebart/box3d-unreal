#!/usr/bin/env bash
# Builds the Box3D static library for the Unreal Engine plugin and copies the
# lib + public headers into Source/Box3DLibrary.
#
# Requirements baked in (see PLAN.md):
#   - BOX3D_DOUBLE_PRECISION=ON  (matches UE5 Large World Coordinates; the
#     link-guard macro makes any mismatch a link error)
#   - samples/tests/validation OFF for the shipping lib
#
# Note: the Xcode CMake generator fails with Xcode 26 ("C compiler identification
# is unknown"), so this script always uses Unix Makefiles.
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="$REPO_ROOT/build-ue"
PLUGIN_SRC="$REPO_ROOT/unreal/HostProject/Plugins/Box3D/Source/Box3DLibrary"

case "$(uname -s)" in
	Darwin) UE_PLATFORM="Mac" ;;
	Linux)  UE_PLATFORM="Linux" ;;
	*) echo "Unsupported platform $(uname -s); use build_ue_lib.bat on Windows" >&2; exit 1 ;;
esac

EXTRA_ARGS=()
if [[ "$UE_PLATFORM" == "Mac" ]]; then
	# Default to a universal (arm64 + x86_64) macOS lib so a fresh release build
	# matches the shipped binary. Override the architecture set with, e.g.:
	#   UE_LIB_ARCHS="arm64" scripts/build_ue_lib.sh
	EXTRA_ARGS+=("-DCMAKE_OSX_ARCHITECTURES=${UE_LIB_ARCHS:-arm64;x86_64}")
	# Match UE 5.8's macOS deployment target so the linker doesn't warn about
	# object files built for a newer OS than the editor links against.
	EXTRA_ARGS+=("-DCMAKE_OSX_DEPLOYMENT_TARGET=${UE_MACOS_TARGET:-14.0}")
fi

cmake -S "$REPO_ROOT" -B "$BUILD_DIR" -G "Unix Makefiles" \
	-DCMAKE_BUILD_TYPE=Release \
	-DBOX3D_DOUBLE_PRECISION=ON \
	-DBOX3D_SAMPLES=OFF \
	-DBOX3D_UNIT_TESTS=OFF \
	-DBOX3D_BENCHMARKS=OFF \
	-DBOX3D_VALIDATE=OFF \
	-DBOX3D_HIDDEN_SYMBOL_VISIBILITY=OFF \
	-DCMAKE_POSITION_INDEPENDENT_CODE=ON \
	"${EXTRA_ARGS[@]}"

cmake --build "$BUILD_DIR" --target box3d -j

LIB_PATH="$(find "$BUILD_DIR" -name 'libbox3d.a' -print -quit)"
if [[ -z "$LIB_PATH" ]]; then
	echo "libbox3d.a not found under $BUILD_DIR" >&2
	exit 1
fi

mkdir -p "$PLUGIN_SRC/lib/$UE_PLATFORM" "$PLUGIN_SRC/include"
cp "$LIB_PATH" "$PLUGIN_SRC/lib/$UE_PLATFORM/libbox3d.a"
rm -rf "$PLUGIN_SRC/include/box3d"
cp -R "$REPO_ROOT/include/box3d" "$PLUGIN_SRC/include/box3d"

echo "OK: $PLUGIN_SRC/lib/$UE_PLATFORM/libbox3d.a"
echo "OK: headers copied to $PLUGIN_SRC/include/box3d"
