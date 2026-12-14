#!/usr/bin/env bash
# Builds a release binary of notch and archives it in dist/ with a SHA-256 checksum.
#
# NOTCH_TARGET names the platform in the archive name (linux-x86_64, macos-arm64,
# windows-x86_64, ...). It defaults to the platform this script runs on.
set -euo pipefail

cd "$(dirname "$0")/.."

version=$(node -p "require('./package.json').version")

detect_target() {
    local os arch
    case "$(uname -s)" in
        Linux) os=linux ;;
        Darwin) os=macos ;;
        MINGW* | MSYS* | CYGWIN*) os=windows ;;
        *) os=$(uname -s | tr '[:upper:]' '[:lower:]') ;;
    esac
    case "$(uname -m)" in
        x86_64 | amd64) arch=x86_64 ;;
        aarch64 | arm64) arch=arm64 ;;
        *) arch=$(uname -m) ;;
    esac
    echo "$os-$arch"
}

target=${NOTCH_TARGET:-$(detect_target)}
name="notch-v$version-$target"

cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release -DNOTCH_BUILD_TESTS=OFF -DNOTCH_STATIC_RUNTIME=ON
cmake --build build/release --config Release

rm -rf "dist/$name"
cmake --install build/release --config Release --prefix "dist/$name"
cp README.md LICENSE "dist/$name/"

cd dist
if [[ $target == windows-* ]]; then
    archive="$name.zip"
    cmake -E tar cf "$archive" --format=zip "$name"
else
    archive="$name.tar.gz"
    cmake -E tar czf "$archive" "$name"
fi
cmake -E sha256sum "$archive" > "$archive.sha256"

echo "Packaged dist/$archive"
