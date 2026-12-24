# shellcheck shell=bash
# Works out the platform. Source this file; it only defines detect_platform.

# Prints the platform this runs on as <os>-<arch>, as release archives are named:
# linux-x86_64, macos-arm64, windows-x86_64. An unknown system keeps its own name.
detect_platform() {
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
