# LunaPulse-PS4

LunaPulse is a **native PS4 homebrew application** for jailbroken PS4 systems. The installed application renders its own interface with SDL2 and receives DualShock 4 input through OpenOrbis APIs. It must not use a browser, webview, HTML, CSS, or JavaScript frontend.

## Engineering rules

- Keep the PS4 runtime native. AniList is a metadata service only.
- Do not add browser or webview runtime dependencies.
- Keep network requests off the render/input thread.
- Bound network response sizes and validate parsed data before it reaches UI code.
- Treat missing network access, malformed API responses, and unavailable artwork as normal recoverable states.
- Persist user data locally and handle missing/corrupt save files without crashing.
- Keep the app responsive at startup; do not perform network initialization during launch.
- Every change must pass the host-side parser tests and the OpenOrbis package build before it is considered build-verified.
- A successful CI build proves compilation and package structure, not safe launch on a physical PS4.

## Current implementation

The current native application uses SDL2, OpenOrbis DualShock 4 input, a native AniList HTTPS transport, and a bounded AniList JSON parser. The Browse screen can request public trending metadata. The parser has host-side tests.

The interface is still under active replacement. Real cover-image downloading/decoding, native typography, full schedule data, community functionality, and video playback are not yet complete. The existing package is a working build baseline, not a finished release.

## Build requirements

GitHub Actions installs OpenOrbis and LibOrbisPkg, runs host-side parser tests, compiles the native executable, packages the PS4 application, and validates the resulting package structure.

- Application: LunaPulse
- Title ID: LUNA00001
- Version: 1.00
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

The legacy `web/` frontend has been removed from the repository. It was never intended to be part of the PS4 runtime.

## Native image decoding

The renderer now includes a bounded SDL2_image memory decoder for JPEG and PNG
artwork. It accepts already-downloaded image bytes only; it does not perform
network access. Input is limited to 8 MiB and decoded dimensions to 4096 by
4096 pixels. The caller owns each returned SDL texture and must destroy it
before renderer shutdown. Image codec initialization is lazy, not part of
application startup.

The AniList cover URLs are parsed today, but downloading, caching, and drawing
those covers in the UI are still separate unfinished tasks. The decoder alone
does not mean live cover artwork is implemented.

