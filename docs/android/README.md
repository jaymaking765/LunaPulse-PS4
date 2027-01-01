# LunaPulse Android foundation

This module is a native Android application. It is not a WebView and does not embed the PS4 UI.

## Targets

- Android phones and tablets: touch-first layouts with responsive grids and bottom navigation.
- Android TV: Leanback launcher entry, focusable controls, D-pad navigation and a wide-screen navigation rail.
- Minimum Android API: 26.
- UI toolkit: Kotlin + Jetpack Compose + Material 3.
- Visual system: obsidian `#0B0D12`, elevated surface `#141821`, electric blue `#00A8FF`, cobalt `#2563EB`.

## Current foundation

- `:androidApp` is the Android application module.
- `MainActivity` contains an initial responsive native home shell.
- The featured slot is designed to rotate across anime; it must never be permanently tied to one series.
- Home sections are planned for Trending Anime and Continue Watching.
- Browse, My List and Profile are navigation destinations, with their full feature screens still to be implemented.
- The manifest exposes both the standard Android launcher and Android TV launcher categories. Touchscreen and Leanback hardware are optional so the same APK can target phones, tablets and TV devices.

## Shared product/data architecture

Android and PS4 should keep separate native presentation and platform adapters, while sharing the same product concepts and service contracts.

Shared account data planned for synchronization:
- Profiles and profile selection.
- Favorites and Watch Later.
- User-created collections (including custom names and ordering).
- Per-profile preferences and viewing progress when that feature is ready.

The sync service is intentionally an interface/design boundary for now. No cloud provider, authentication method, database, or account system has been selected. Do not hard-code a vendor or ship a fake sync implementation. Local data must remain usable offline, and a future sync adapter must be able to reconcile local changes safely.

Suggested service boundaries:
- `AnimeCatalogRepository`: AniList metadata and artwork.
- `ProfileRepository`: local profile state plus a future remote sync adapter.
- `CollectionRepository`: favorites, watch-later and custom collections.
- `SyncCoordinator`: authenticated upload/download, versioning, conflict handling and retry policy.
- Platform-specific storage and networking adapters remain separate for Android and PS4.

## Artwork and network rules

- Public AniList catalog queries do not require an AniList account.
- Network operations must never block the UI thread.
- Bound response sizes and validate GraphQL errors and fields before exposing data to UI.
- Treat offline mode, timeouts, malformed JSON and missing artwork as recoverable states.
- Keep downloaded artwork in bounded memory caches; do not create permanent PS4 artwork files. Android cache policy must be separately bounded and clearable.

## Android TV interaction

- Every actionable control must be reachable with a D-pad.
- Focus must be visible and must not disappear behind scrolling content.
- Do not rely on touch gestures for essential actions.
- On phones/tablets, preserve touch targets of at least 48 dp and respect system insets and font scaling.

## Build status

This is the initial project scaffold. It has not yet been run through an Android SDK/Gradle build or tested on a phone, tablet or Android TV device. A Gradle wrapper and CI build should be added before calling the module build-verified.
