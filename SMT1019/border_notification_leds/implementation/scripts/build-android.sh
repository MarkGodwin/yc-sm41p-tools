#!/usr/bin/env bash
set -euo pipefail

if [[ $# -lt 1 || $# -gt 2 ]]; then
    echo "usage: $0 <android-ndk-directory> [build-directory]" >&2
    exit 64
fi

implementation_dir="$(cd "$(dirname "$0")/.." && pwd)"
ndk_dir="$(cd "$1" && pwd)"
build_dir="${2:-/tmp/wallpanel-ledd-android-build}"

cmake -S "$implementation_dir" -B "$build_dir" \
    -DCMAKE_TOOLCHAIN_FILE="$ndk_dir/build/cmake/android.toolchain.cmake" \
    -DANDROID_ABI=arm64-v8a \
    -DANDROID_PLATFORM=android-34 \
    -DANDROID_STL=c++_static \
    -DCMAKE_BUILD_TYPE=Release \
    -DWALLPANEL_LEDD_BUILD_TESTS=OFF \
    -DCMAKE_CXX_FLAGS_RELEASE="-O2 -DNDEBUG -ffile-prefix-map=$implementation_dir=. -ffile-prefix-map=$build_dir=. -fdebug-prefix-map=$implementation_dir=. -fdebug-prefix-map=$build_dir=."
cmake --build "$build_dir" --parallel

install -m 0755 "$build_dir/wallpanel-ledd" "$implementation_dir/artifacts/wallpanel-ledd"
install -m 0755 "$build_dir/wallpanel-ledctl" "$implementation_dir/artifacts/wallpanel-ledctl"
"$ndk_dir/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-strip" \
    "$implementation_dir/artifacts/wallpanel-ledd" \
    "$implementation_dir/artifacts/wallpanel-ledctl"
(
    cd "$implementation_dir/artifacts"
    sha256sum wallpanel-ledd wallpanel-ledctl > SHA256SUMS
)
(
    cd "$implementation_dir"
    while IFS= read -r source_file; do
        sha256sum "$source_file"
    done < SOURCE_FILES.txt
) > "$implementation_dir/artifacts/SOURCE_SHA256SUMS"
{
    echo "Project: wallpanel-ledd"
    echo "Target: Android arm64-v8a, API 34"
    echo "Build type: Release, stripped, static libc++"
    echo "NDK: $(sed -n 's/^Pkg.Revision = //p' "$ndk_dir/source.properties")"
    echo "NDK release: $(sed -n 's/^Pkg.ReleaseName = //p' "$ndk_dir/source.properties")"
    echo "CMake: $(cmake --version | sed -n '1s/^cmake version //p')"
    echo "Source repository baseline: $(git -C "$implementation_dir" rev-parse HEAD)"
    echo "Source content: artifacts/SOURCE_SHA256SUMS"
    echo "Build script: scripts/build-android.sh"
} > "$implementation_dir/artifacts/BUILD_INFO.txt"

echo "Built arm64 Android API 34 artifacts with:"
sed -n '1,8p' "$ndk_dir/source.properties"
file "$implementation_dir/artifacts/wallpanel-ledd" "$implementation_dir/artifacts/wallpanel-ledctl"
cat "$implementation_dir/artifacts/SHA256SUMS"
