#!/usr/bin/env bash
# Tests scripts/install-notch.sh offline. A fake curl serves releases that the tests
# build from a small shell script named notch, and a fake uname picks the platform.
#
# Every function named test_* is a test, and runs in its own subshell and folder.
set -euo pipefail

repo=$(cd "$(dirname "$0")/.." && pwd)
releases_url=https://github.com/twanman1412/notch-cli/releases

work=$(mktemp -d "${TMPDIR:-/tmp}/install-notch-test.XXXXXX")
trap 'rm -rf "$work"' EXIT

# --- Fakes -------------------------------------------------------------------

mkdir "$work/fakes"

# Serves $FAKE_GITHUB as the releases page: `latest` holds the latest Version, and
# download/ the archives. With FAKE_OFFLINE set, no host can be reached.
cat > "$work/fakes/curl" <<'FAKE'
#!/usr/bin/env bash
output=/dev/stdout format='' silent='' url=''
while [[ $# -gt 0 ]]; do
    case $1 in
        -o) output=$2; shift ;;
        -w) format=$2; shift ;;
        --*) ;;
        -*) [[ $1 != *s* ]] || silent=1 ;;
        *) url=$1 ;;
    esac
    shift
done

finish() {
    [[ $format != '%{url_effective}' ]] || printf '%s' "$url"
    [[ $1 == 0 || -n $silent ]] || echo "curl: ($1) failed" >&2
    exit "$1"
}

base=https://github.com/twanman1412/notch-cli/releases
[[ -z ${FAKE_OFFLINE:-} ]] || finish 7
[[ $url == "$base"/* ]] || finish 6

if [[ $url == "$base/latest" ]]; then
    url=$base
    [[ ! -f $FAKE_GITHUB/latest ]] || url=$base/tag/v$(cat "$FAKE_GITHUB/latest")
    finish 0
fi

file=$FAKE_GITHUB/${url#"$base"/}
[[ -f $file ]] || finish 22
cat "$file" > "$output"
finish 0
FAKE

cat > "$work/fakes/uname" <<'FAKE'
#!/usr/bin/env bash
case ${1:-} in
    -m) echo "$FAKE_ARCH" ;;
    *) echo "$FAKE_OS" ;;
esac
FAKE

# Git for Windows has no unzip.
cat > "$work/fakes/unzip" <<'FAKE'
#!/usr/bin/env bash
echo 'unzip: command not found' >&2
exit 127
FAKE

# Windows' own tar, which unpacks zip files too: tar.exe -xf <archive> -C <folder>
mkdir -p "$work/windows/System32"
cat > "$work/windows/System32/tar.exe" <<'FAKE'
#!/usr/bin/env bash
[[ $# == 4 && $1 == -xf && $3 == -C ]] || exit 1
cd "$4" && cmake -E tar xf "$2"
FAKE

chmod +x "$work/fakes/"* "$work/windows/System32/tar.exe"

# --- Helpers -----------------------------------------------------------------

fail() {
    echo "    $1" >&2
    exit 1
}

sha256() {
    if command -v sha256sum > /dev/null; then sha256sum "$1"; else shasum -a 256 "$1"; fi
}

# A clean machine: linux-x86_64, an empty HOME and nothing released.
set_up() {
    mkdir -p "$1/home" "$1/tmp" "$1/github/download"
    cd "$1"

    unset NOTCH_VERSION NOTCH_INSTALL_DIR FAKE_OFFLINE
    export HOME=$1/home TMPDIR=$1/tmp FAKE_GITHUB=$1/github
    export FAKE_OS=Linux FAKE_ARCH=x86_64 SYSTEMROOT=$work/windows
    export PATH="$work/fakes:$PATH"
    bin=$HOME/.local/bin
}

# release <version> [<platform>] [<shell code>]: releases a notch that runs the code,
# by default printing its Version, and makes it the latest release.
release() {
    local version=$1 platform=${2:-linux-x86_64} code=${3:-"echo notch $1"}
    local name=notch-v$version-$platform executable=notch archive
    local folder=$FAKE_GITHUB/download/v$version
    [[ $platform != windows-* ]] || executable=notch.exe

    mkdir -p "$folder" "build/$name/bin"
    printf '#!/bin/sh\n%s\n' "$code" > "build/$name/bin/$executable"
    chmod +x "build/$name/bin/$executable"

    if [[ $platform == windows-* ]]; then
        archive=$name.zip
        (cd build && cmake -E tar cf "$folder/$archive" --format=zip "$name")
    else
        archive=$name.tar.gz
        tar -czf "$folder/$archive" -C build "$name"
    fi
    (cd "$folder" && sha256 "$archive" > "$archive.sha256")
    echo "$version" > "$FAKE_GITHUB/latest"
}

# Puts an old notch in the install folder, for a failure to leave alone.
install_old_notch() {
    mkdir -p "$bin"
    printf '#!/bin/sh\necho notch old\n' > "$bin/notch"
    chmod +x "$bin/notch"
    cp -p "$bin/notch" old_notch
}

# Runs the script, and keeps its exit code, stdout and stderr.
run_install() {
    exit_code=0
    bash "$repo/scripts/install-notch.sh" > stdout 2> stderr < /dev/null || exit_code=$?
}

assert_output() {
    printf '%s' "$2" > expected
    cmp -s expected "$1" || fail "$1 is '$(cat "$1")', not '$2'"
}

# Only the executable may be in the install folder, and nothing in the temporary one.
assert_no_leftovers() {
    [[ -z $(ls -A "$TMPDIR") ]] || fail "left in the temporary folder: $(ls -A "$TMPDIR")"
    [[ $(ls -A "$1") == "${2:-notch}" ]] || fail "in the install folder: $(ls -A "$1")"
}

# assert_installed <version> <folder> [<executable>]
assert_installed() {
    local executable=${3:-notch}
    [[ $exit_code == 0 ]] || fail "exited $exit_code: $(cat stderr)"
    assert_output stdout "installed notch $1 in $2"$'\n'
    assert_output stderr ''
    [[ $("$2/$executable" --version) == "notch $1" ]] || fail "notch $1 is not in $2"
    assert_no_leftovers "$2" "$executable"
}

assert_refused() {
    [[ $exit_code == 1 ]] || fail "exited $exit_code, not 1"
    assert_output stdout ''
    assert_output stderr "install-notch: $1"$'\n'
}

# assert_failed <reason>: refused, with the old notch still there.
assert_failed() {
    assert_refused "$1"
    cmp -s old_notch "$bin/notch" || fail "the installed notch changed"
    [[ -x $bin/notch ]] || fail "the installed notch is no longer executable"
    assert_no_leftovers "$bin"
}

# --- Installing --------------------------------------------------------------

test_without_variables_it_installs_the_latest_release_in_local_bin() {
    release 1.0.0
    release 1.1.0

    run_install

    assert_installed 1.1.0 "$bin"
}

test_notch_version_picks_the_version() {
    release 1.0.0
    release 1.1.0

    NOTCH_VERSION=1.0.0 run_install

    assert_installed 1.0.0 "$bin"
}

test_an_empty_notch_version_means_the_latest() {
    release 1.0.0
    release 1.1.0

    NOTCH_VERSION='' run_install

    assert_installed 1.1.0 "$bin"
}

test_a_prerelease_version_can_be_installed() {
    release 1.2.0-rc.1

    NOTCH_VERSION=1.2.0-rc.1 run_install

    assert_installed 1.2.0-rc.1 "$bin"
}

test_a_missing_install_folder_is_created() {
    release 1.0.0

    NOTCH_INSTALL_DIR="$PWD/new folder/bin" run_install

    assert_installed 1.0.0 "$PWD/new folder/bin"
    [[ ! -e $bin ]] || fail "it also created $bin"
}

test_a_relative_install_folder_is_used_as_is() {
    release 1.0.0

    NOTCH_INSTALL_DIR=tools run_install

    assert_installed 1.0.0 tools
}

test_an_empty_install_folder_means_local_bin() {
    release 1.0.0

    NOTCH_INSTALL_DIR='' run_install

    assert_installed 1.0.0 "$bin"
}

test_a_second_run_replaces_the_installed_notch() {
    release 1.0.0
    run_install
    release 1.1.0

    run_install

    assert_installed 1.1.0 "$bin"
}

test_every_unix_platform_gets_its_own_archive() {
    local os arch platform
    while read -r os arch platform; do
        release 1.0.0 "$platform" "echo notch $platform"

        FAKE_OS=$os FAKE_ARCH=$arch run_install

        [[ $exit_code == 0 ]] || fail "$platform: $(cat stderr)"
        [[ $("$bin/notch") == "notch $platform" ]] || fail "$platform got $("$bin/notch")"
    done <<'PLATFORMS'
Linux x86_64 linux-x86_64
Linux aarch64 linux-arm64
Darwin arm64 macos-arm64
PLATFORMS
}

test_windows_gets_notch_exe_from_a_zip() {
    release 1.0.0 windows-x86_64

    FAKE_OS=MINGW64_NT-10.0-26100 run_install

    assert_installed 1.0.0 "$bin" notch.exe
}

test_the_checksum_is_checked_with_shasum_when_sha256sum_is_missing() {
    local tool
    release 1.0.0
    mkdir tools
    for tool in bash cat chmod cp cut dirname gzip ls mkdir mktemp mv perl rm sh shasum tar tr; do
        ln -s "$(command -v "$tool")" "tools/$tool"
    done
    ln -s "$work/fakes/curl" "$work/fakes/uname" tools/

    PATH=$PWD/tools run_install

    assert_installed 1.0.0 "$bin"
}

# --- Failing -----------------------------------------------------------------

test_an_unknown_platform_is_refused_before_any_download() {
    install_old_notch

    FAKE_OFFLINE=1 FAKE_OS=FreeBSD FAKE_ARCH=riscv64 run_install

    assert_failed 'no release for freebsd-riscv64; build from source with cmake'
}

test_a_known_system_on_another_architecture_is_refused() {
    install_old_notch

    FAKE_OS=Darwin run_install

    assert_failed 'no release for macos-x86_64; build from source with cmake'
}

test_an_unreachable_github_has_no_latest_release() {
    release 1.0.0
    install_old_notch

    FAKE_OFFLINE=1 run_install

    assert_failed 'cannot find the latest release'
}

test_a_repository_without_releases_has_no_latest_release() {
    install_old_notch

    run_install

    assert_failed 'cannot find the latest release'
}

test_an_unreachable_github_fails_the_download_of_a_named_version() {
    release 1.0.0
    install_old_notch

    FAKE_OFFLINE=1 NOTCH_VERSION=1.0.0 run_install

    assert_failed "cannot download $releases_url/download/v1.0.0/notch-v1.0.0-linux-x86_64.tar.gz"
}

test_a_version_that_does_not_exist_cannot_be_downloaded() {
    release 1.0.0
    install_old_notch

    NOTCH_VERSION=999.0.0 run_install

    assert_failed "cannot download $releases_url/download/v999.0.0/notch-v999.0.0-linux-x86_64.tar.gz"
}

test_a_missing_checksum_file_cannot_be_downloaded() {
    release 1.0.0
    rm "$FAKE_GITHUB/download/v1.0.0/"*.sha256
    install_old_notch

    run_install

    assert_failed "cannot download $releases_url/download/v1.0.0/notch-v1.0.0-linux-x86_64.tar.gz.sha256"
}

test_a_damaged_archive_is_a_checksum_mismatch() {
    release 1.0.0
    echo damage >> "$FAKE_GITHUB/download/v1.0.0/notch-v1.0.0-linux-x86_64.tar.gz"
    install_old_notch

    run_install

    assert_failed 'checksum mismatch for notch-v1.0.0-linux-x86_64.tar.gz'
}

test_an_empty_checksum_file_is_a_checksum_mismatch() {
    release 1.0.0
    : > "$FAKE_GITHUB/download/v1.0.0/notch-v1.0.0-linux-x86_64.tar.gz.sha256"
    install_old_notch

    run_install

    assert_failed 'checksum mismatch for notch-v1.0.0-linux-x86_64.tar.gz'
}

test_a_file_that_is_no_archive_cannot_be_unpacked() {
    release 1.0.0
    cd "$FAKE_GITHUB/download/v1.0.0"
    echo 'no archive' > notch-v1.0.0-linux-x86_64.tar.gz
    sha256 notch-v1.0.0-linux-x86_64.tar.gz > notch-v1.0.0-linux-x86_64.tar.gz.sha256
    cd "$OLDPWD"
    install_old_notch

    run_install

    assert_failed 'cannot unpack notch-v1.0.0-linux-x86_64.tar.gz'
}

test_an_archive_without_notch_cannot_be_unpacked() {
    release 1.0.0
    cd "$FAKE_GITHUB/download/v1.0.0"
    mkdir -p notch-v1.0.0-linux-x86_64/bin
    tar -czf notch-v1.0.0-linux-x86_64.tar.gz notch-v1.0.0-linux-x86_64
    sha256 notch-v1.0.0-linux-x86_64.tar.gz > notch-v1.0.0-linux-x86_64.tar.gz.sha256
    cd "$OLDPWD"
    install_old_notch

    run_install

    assert_failed 'cannot unpack notch-v1.0.0-linux-x86_64.tar.gz'
}

test_a_notch_that_fails_to_start_is_not_installed() {
    release 1.0.0 linux-x86_64 'echo "GLIBC_2.38 not found" >&2; exit 1'
    install_old_notch

    run_install

    assert_failed 'the downloaded notch does not run on this machine'
}

test_a_notch_that_crashes_is_not_installed() {
    # shellcheck disable=SC2016  # the downloaded notch expands it
    release 1.0.0 linux-x86_64 'ulimit -c 0; kill -SEGV $$'
    install_old_notch

    run_install

    assert_failed 'the downloaded notch does not run on this machine'
}

test_an_unusable_temporary_folder_is_reported() {
    release 1.0.0
    install_old_notch

    TMPDIR=$PWD/missing run_install

    assert_failed 'cannot create a temporary folder'
    [[ ! -e missing ]] || fail "it created the missing folder"
}

test_an_install_folder_that_cannot_be_created_is_reported() {
    release 1.0.0
    echo 'a file' > file

    NOTCH_INSTALL_DIR=$PWD/file/bin run_install

    assert_refused "cannot install in $PWD/file/bin"
    [[ $(cat file) == 'a file' ]] || fail "the file changed"
    [[ -z $(ls -A "$TMPDIR") ]] || fail "left in the temporary folder: $(ls -A "$TMPDIR")"
}

test_a_notch_that_cannot_be_replaced_is_reported() {
    release 1.0.0
    mkdir -p "$bin/notch"

    run_install

    assert_refused "cannot install in $bin"
    [[ -z $(ls -A "$bin/notch") ]] || fail "it installed inside the folder named notch"
    assert_no_leftovers "$bin"
}

# --- Runner ------------------------------------------------------------------

passed=0
failed=0
for test in $(declare -F | sed -n 's/^declare -f \(test_.*\)$/\1/p'); do
    if [[ $test == *shasum* ]] && ! command -v shasum > /dev/null; then
        echo "skip $test"
        continue
    fi

    # Not in an `if`, which would turn off `set -e` inside the test.
    set +e
    (
        set -e
        mkdir "$work/$test"
        set_up "$work/$test"
        "$test"
    )
    status=$?
    set -e

    if [[ $status == 0 ]]; then
        echo "ok   $test"
        passed=$((passed + 1))
    else
        echo "FAIL $test"
        failed=$((failed + 1))
    fi
done

echo "$passed passed, $failed failed"
[[ $failed == 0 ]]
