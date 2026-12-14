# Android privacy settings

Status: native Android master control is wired into the patch series; per-site exceptions and individual protection modes remain future work. Build and runtime validation are pending.

## Implemented in the patch series

- Adds a Fingerprinting protection switch to Android Privacy & security settings.
- Reads and writes the existing profile-scoped `helium.noise.enabled` preference.
- Reflects the persisted value when the settings screen opens.
- Disables the switch when the preference is managed by policy.
- Keeps the default enabled state from `patches/helium/core/noise/core.patch`.

## Existing protection engines

The repository already carries Helium Noise implementations for:

- Core noise/token framework: `patches/helium/core/noise/core.patch`
- Canvas readback: `patches/helium/core/noise/canvas.patch`
- AudioContext / AudioBuffer: `patches/helium/core/noise/audio.patch`
- Hardware concurrency: `patches/helium/core/noise/hardware-concurrency.patch`
- Geometry and text metrics: `patches/bromite/fingerprinting-flags-client-rects-and-measuretext.patch`

The Android master switch controls the existing global profile preference. The individual sub-features are still controlled by their existing feature gates; this change does not add separate Android toggles for them.

## Deferred Android work

1. Add Android `SiteSettingsCategory` and `ContentSettingsResources` mappings before exposing per-site exceptions. The current native UI intentionally does not show a nonfunctional site-exceptions entry.
2. Add Maximum / Balanced / Custom presets only after explicit profile preferences and runtime wiring exist for each protection vector.
3. Add Android UI tests for persistence, managed preferences, accessibility, dark mode, and configuration changes.
4. Add browser tests proving that changing the master preference changes the runtime behavior for canvas, audio, and hardware-concurrency paths.

## Build and release gate

The current `android/build.sh` requires a 64-bit x86_64 Linux build host. A phone-only Termux device is not a supported Chromium compilation host. Do not mark this feature complete or publish an APK until the native Android UI, profile preference binding, Chromium build, and device tests all pass.
