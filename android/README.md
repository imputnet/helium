# Helium for Android — experimental native build

This directory adds an Android build path to the existing Helium Chromium
repository. It builds Chromium's native Android browser target; it is not an
Android WebView wrapper.

The first supported target is **ARM64 (`arm64-v8a`)**. Development APKs use the provisional package ID `org.helium.browser.dev` so they can be installed alongside a separately installed browser. The production package ID must be confirmed before release. The build host must be
64-bit Linux (`x86_64`). Chromium's current Android instructions recommend at
least 8 GB RAM, more than 16 GB where possible, and at least 100 GB of free
disk space. A fast network connection is also important because the checkout
and Android toolchain are large.

See the upstream
[Chromium Android build instructions](https://chromium.googlesource.com/chromium/src/+/HEAD/docs/android_build_instructions.md)
for host requirements and build-system details.

## Build

From the repository root on a supported Linux host:

```sh
bash android/build.sh
```

The script:

1. Checks out the pinned Chromium revision with Android dependencies enabled.
2. Installs Chromium's Linux/Android build dependencies unless
   `SKIP_BUILD_DEPS=1` is set.
3. Runs gclient hooks.
4. Applies the repository's Helium patch series, domain substitutions,
   branding substitutions, translations, version metadata and resources.
5. Generates density-specific launcher icons and Android adaptive/monochrome icon resources from the repository's canonical Helium app icon.
6. Generates an ARM64 development GN configuration and builds
   `chrome_public_apk`.

The script deliberately does **not** run `utils/prune_binaries.py`: the
existing desktop pruning rules remove Android source and platform dependency
directories.

The output for local testing is:

```text
build/android/src/out/HeliumAndroid/apks/ChromePublic.apk
```

Install on a connected Android device with:

```sh
adb install -r build/android/src/out/HeliumAndroid/apks/ChromePublic.apk
```

To install automatically after a successful build:

```sh
INSTALL_DEVICE=1 bash android/build.sh
```

Useful environment overrides:

- `BUILD_ROOT`: change the Android build workspace (default: `build/android`).
- `SKIP_BUILD_DEPS=1`: skip the dependency installer when the host is already
  configured.
- `NINJA_JOBS`: limit parallel build jobs, for example `NINJA_JOBS=8`.
- `INSTALL_DEVICE=1`: install the APK with adb after building.

The checkout path must end in `/src` and must not contain spaces. Use a fresh
build directory if an earlier checkout was configured for desktop only.

## Scope and release status

This is an experimental developer build path. A successful
`ChromePublic.apk` build proves that the Chromium Android target compiles with
the Helium source preparation steps; it does not by itself establish a
publishable Helium release.

Before public distribution, the Android product still needs its final
application ID, launcher/adaptive icons, Android-specific first-run and privacy
settings verification, release signing, an Android App Bundle (AAB), and
device-level QA. Do not publish a locally generated development APK as an
official release.
