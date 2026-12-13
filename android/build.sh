#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_ROOT="${BUILD_ROOT:-${ROOT_DIR}/build/android}"
SRC_DIR="${SRC_DIR:-${BUILD_ROOT}/src}"
OUT_DIR="${OUT_DIR:-${SRC_DIR}/out/HeliumAndroid}"
APK_PATH="${OUT_DIR}/apks/ChromePublic.apk"

fail() {
    printf 'ERROR: %s\n' "$*" >&2
    exit 1
}

case "$(uname -s)" in
    Linux) ;;
    *) fail "Chromium Android builds require a Linux build host." ;;
esac

case "$(uname -m)" in
    x86_64) ;;
    *) fail "Use a 64-bit x86_64 Linux build host for this Android build configuration." ;;
esac

for tool in git python3; do
    command -v "$tool" >/dev/null 2>&1 || fail "Required tool not found: $tool"
done

EXPECTED_PYTHON="$(tr -d '\\r\\n' < "$ROOT_DIR/.python-version")"
ACTUAL_PYTHON="$(python3 -c 'import sys; print(f"{sys.version_info.major}.{sys.version_info.minor}")')"
[[ "$ACTUAL_PYTHON" == "$EXPECTED_PYTHON" ]] || fail "This repository's build utilities require Python $EXPECTED_PYTHON; found $ACTUAL_PYTHON."

case "$BUILD_ROOT$SRC_DIR$OUT_DIR" in
    *" "*) fail "Build paths must not contain spaces (Chromium checkout requirement)." ;;
esac

[[ "$SRC_DIR" == */src ]] || fail "SRC_DIR must end in /src because gclient hooks expect that checkout name."

mkdir -p "$BUILD_ROOT"
python3 -m venv "$BUILD_ROOT/venv" || fail "Could not create a Python virtual environment. Install python3-venv first."
PYTHON="$BUILD_ROOT/venv/bin/python"
"$PYTHON" -m pip install --disable-pip-version-check -r "$ROOT_DIR/.requirements.txt"
export GCLIENT_FILE="$BUILD_ROOT/.gclient"
export PATH="$BUILD_ROOT/venv/bin:$BUILD_ROOT/depot_tools:$PATH"

if [[ -d "$SRC_DIR/.git" ]]; then
    [[ -f "$GCLIENT_FILE" ]] || fail "Existing Chromium checkout has no .gclient file at $GCLIENT_FILE."
    grep -q "android" "$GCLIENT_FILE" || fail "Existing checkout is not configured for Android. Use a fresh build directory."
else
    if [[ -d "$SRC_DIR" ]] && [[ -n "$(find "$SRC_DIR" -mindepth 1 -maxdepth 1 -print -quit)" ]]; then
        fail "$SRC_DIR is not empty and is not a Chromium Git checkout. Move it aside or choose a fresh BUILD_ROOT."
    fi
    "$PYTHON" "$ROOT_DIR/utils/clone.py" --pgo android --output "$SRC_DIR"
fi

[[ -x "$SRC_DIR/build/install-build-deps.sh" ]] || fail "Chromium Android dependency installer is missing from the checkout."

if [[ "${SKIP_BUILD_DEPS:-0}" != "1" ]]; then
    "$SRC_DIR/build/install-build-deps.sh" --android
fi

command -v gclient >/dev/null 2>&1 || fail "gclient was not found. Verify depot_tools was checked out successfully."
(
    cd "$BUILD_ROOT"
    gclient runhooks
)

# Do not run prune_binaries.py here: its desktop-oriented pruning rules remove
# chrome/android and third_party/android_platform, which are required by Android.
if [[ ! -f "$SRC_DIR/.helium-patches-applied" ]]; then
    "$PYTHON" "$ROOT_DIR/utils/patches.py" apply "$SRC_DIR" "$ROOT_DIR/patches"
    touch "$SRC_DIR/.helium-patches-applied"
fi

if [[ ! -f "$SRC_DIR/.helium-domain-substitution-applied" ]]; then
    "$PYTHON" "$ROOT_DIR/utils/domain_substitution.py" apply \
        --regex "$ROOT_DIR/domain_regex.list" \
        --files "$ROOT_DIR/domain_substitution.list" \
        "$SRC_DIR"
    touch "$SRC_DIR/.helium-domain-substitution-applied"
fi

if [[ ! -f "$SRC_DIR/.helium-name-substitution-applied" ]]; then
    NAME_SUBSTITUTION_BACKUP="$BUILD_ROOT/name-substitutions.tar.gz"
    [[ ! -e "$NAME_SUBSTITUTION_BACKUP" ]] || fail "Found an incomplete name-substitution backup at $NAME_SUBSTITUTION_BACKUP. Restore or remove the checkout before retrying."
    "$PYTHON" "$ROOT_DIR/utils/name_substitution.py" --sub \
        -t "$SRC_DIR" --backup-path "$NAME_SUBSTITUTION_BACKUP"
    touch "$SRC_DIR/.helium-name-substitution-applied"
fi

if [[ ! -f "$SRC_DIR/.helium-translations-applied" ]]; then
    "$PYTHON" "$ROOT_DIR/utils/i18n_apply.py" --tree "$SRC_DIR"
    touch "$SRC_DIR/.helium-translations-applied"
fi

if [[ ! -f "$SRC_DIR/.helium-version-applied" ]]; then
    "$PYTHON" "$ROOT_DIR/utils/helium_version.py" \
        --tree "$ROOT_DIR" --chromium-tree "$SRC_DIR"
    touch "$SRC_DIR/.helium-version-applied"
fi

if [[ ! -f "$SRC_DIR/.helium-resources-applied" ]]; then
    "$PYTHON" "$ROOT_DIR/utils/generate_resources.py" \
        "$ROOT_DIR/resources/generate_resources.txt" "$ROOT_DIR/resources"
    "$PYTHON" "$ROOT_DIR/utils/replace_resources.py" \
        "$ROOT_DIR/resources/helium_resources.txt" "$ROOT_DIR/resources" "$SRC_DIR"
    touch "$SRC_DIR/.helium-resources-applied"
fi

mkdir -p "$OUT_DIR"
cat "$ROOT_DIR/flags.gn" "$ROOT_DIR/android/flags.gn" > "$OUT_DIR/args.gn"

[[ -x "$SRC_DIR/buildtools/linux64/gn" ]] || fail "GN was not found in the Chromium checkout."
command -v autoninja >/dev/null 2>&1 || fail "autoninja was not found in depot_tools."
"$SRC_DIR/buildtools/linux64/gn" gen "$OUT_DIR" --fail-on-unused-args

if [[ -n "${NINJA_JOBS:-}" ]]; then
    autoninja -C "$OUT_DIR" -j "$NINJA_JOBS" chrome_public_apk
else
    autoninja -C "$OUT_DIR" chrome_public_apk
fi

[[ -s "$APK_PATH" ]] || fail "Build finished without the expected APK: $APK_PATH"

printf '\nAndroid APK built successfully:\n%s\n' "$APK_PATH"

if [[ "${INSTALL_DEVICE:-0}" == "1" ]]; then
    command -v adb >/dev/null 2>&1 || fail "INSTALL_DEVICE=1 was set but adb is not installed."
    adb install -r "$APK_PATH"
fi
