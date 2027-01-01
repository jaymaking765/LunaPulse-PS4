# LunaPulse-PS4

LunaPulse is a **native PS4 homebrew application** for jailbroken PS4 systems. The installed application renders its own interface with SDL2 and receives DualShock 4 input through OpenOrbis APIs. It must not use a browser, webview, HTML, CSS, or JavaScript frontend.

## Engineering rules

- Keep the PS4 runtime native. AniList is a metadata service only.
- Do not add browser or webview runtime dependencies.
- Bound network response sizes and validate parsed data before it reaches UI code.
- Treat missing network access, malformed API responses, and unavailable artwork as normal recoverable states.
- Persist user data locally and handle missing/corrupt save files without crashing.
- Keep network requests off the render/input thread; startup AniList loading runs in an owned background worker and network failures remain recoverable.
- Every change must pass the host-side parser tests and the OpenOrbis package build before it is considered build-verified.
- A successful CI build proves compilation and package structure, not safe launch on a physical PS4.

## Current implementation

The current native application uses SDL2, OpenOrbis DualShock 4 input (including reconnect retries), a native AniList HTTPS transport, and a bounded AniList JSON parser. The parser has host-side tests covering trending/seasonal metadata and weekly airing entries.

The Home screen uses a 1920x1080 native layout with the electric-blue crescent/play mark, centered navigation, a full-width hero, three elevated quick-access cards, trending and seasonal poster rows, and a controller legend at the bottom safe area. Browse uses a twelve-title, five-column grid, and Schedule shows AniList airing times for the next seven days. The native worker requests trending, current-season popular titles, and airings when the app launches; Triangle or R retries the request. It downloads up to twelve covers from each catalog and a hero image (falling back to the first trending cover if no banner exists). Compressed images stay in bounded RAM buffers, are downscaled before texture creation, and are never written to disk. Text and reusable panel surfaces are cached as SDL textures, and unchanged screens are not redrawn. The AniList transport retains platform certificate verification.

Community displays clearly marked local sample posts, a local Following empty state, and locally persisted upvotes; it is not connected to a community service. Profile selection uses three local profile slots. Settings persist playback preferences, notification state, AniList enablement, community votes, and a custom manifest URL as JSON at `/data/LunaPulse/config.json`, with SDL's per-title preference directory as a write fallback. The custom manifest URL setting is currently retained for compatibility but is not consumed by the native updater; GitHub Releases are the active update source. Settings also provide a clear-artwork action. Notifications are an on-screen preview of the fetched AniList airing schedule, not system push alerts. The Player screen currently provides a local MP4/M4V file-list and HUD preview only; video playback is intentionally deferred. Playback settings therefore persist as preferences but do not alter active playback. Pixel-for-pixel comparison against the supplied design still requires a runnable PS4 build or renderer screenshot.

Startup writes flushed stage breadcrumbs to `/data/LunaPulse/boot.log` before and during SDL initialization. The optional DualShock 4 setup accepts already-initialized service results where the SDK defines them, verifies the active user before opening a pad, and leaves SDL event input available if any controller step fails. AniList workers only download and parse bounded response/artwork data; SDL surfaces and textures are created on the main render thread.

## Build requirements

The current package workflow uses OpenOrbis PS4 Toolchain v0.5.4 and LibOrbisPkg. It runs host-side parser tests before compiling and validating the PS4 package. CI success confirms compilation and package structure, not physical-console stability.

GitHub Actions installs OpenOrbis and LibOrbisPkg, runs host-side parser tests, compiles the native executable, packages the PS4 application, and validates the resulting package structure. On each push to `main`, it also creates or updates the `latest` GitHub Release with the uncompressed `LunaPulse.pkg`; the existing workflow artifact upload remains available.

- Application: LunaPulse
- Title ID: LUNA00001
- Version: 1.01
- Runtime: native SDL2
- Controller: DualShock 4 via OpenOrbis Pad APIs
- Metadata: public AniList GraphQL API via native PS4 HTTPS APIs

## Build and hardware safety

Do not assume a generated PKG is safe merely because CI passed. An earlier build caused a console freeze, so each materially changed package must be tested cautiously on the target PS4. Keep a known-good package available and be prepared to remove the test package if startup becomes unstable.

## Project layout

- `.github/workflows/`: package and diagnostic workflows
- `src/`: native PS4 application and AniList integration
- `tests/`: host-side parser tests
- `scripts/`: artwork and package validation
- `sce_sys/`: PS4 package artwork
- `Makefile`: OpenOrbis build and packaging rules

There is no browser, WebView, HTML, CSS, or JavaScript frontend in this repository; the PS4 runtime is native SDL2. The local watchlist persists up to 256 unique AniList media IDs, so saved titles remain associated with the correct anime when catalog ordering changes. Older watchlist save formats are migrated when loaded.

## Native image decoding

The native AniList client downloads JPEG/PNG covers only from the AniList CDN.
Each compressed image is limited to 2 MiB, and the aggregate temporary artwork
handoff buffers are capped at 16 MiB across all cover slots. Images stay in RAM,
are decoded on the SDL render thread, and are displayed as SDL textures. The
decoder rejects images above 2048 pixels per side or 3 megapixels. No cover
image is written to the PS4 filesystem. The decoded texture cache is capped at
24 entries, with least-recently-used eviction performed on the render thread.
Temporary image bytes are released after texture creation or when cache entries
are cleared. The network workers are owned and joined rather than detached.

The image pipeline feeds the Home poster rows, hero banner, quick-access cards,
and Browse grid from live AniList results. Poster textures are limited to
512x512 and the hero texture to 1920x512 to reduce GPU memory use. A successful
CI build proves compilation and package structure, not that live CDN requests
have been tested on a physical PS4.


## Android application

A separate native Android application is being developed in `androidApp/` using Kotlin and Jetpack Compose. It targets phones, tablets and Android TV with adaptive navigation and D-pad-friendly TV interaction. It shares the LunaPulse visual language but does not reuse the PS4 runtime or embed a WebView.

The initial Android project foundation and planned cross-platform data boundaries are documented in [docs/android/README.md](docs/android/README.md). Android build validation runs independently from the OpenOrbis PS4 package workflow. Cross-device account synchronization is not active yet: the authentication provider and cloud database have not been selected, so no fake or vendor-locked sync implementation is included.
