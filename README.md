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

The current native application uses SDL2, OpenOrbis DualShock 4 input, a native AniList HTTPS transport, and a bounded AniList JSON parser. The Browse screen can request public trending metadata. The parser has host-side tests covering title, cover URL, and wide hero-banner fields.

The Home screen uses a 1920x1080 native layout: a wide hero banner, centered navigation, three full-width quick-access cards, and two horizontal poster rows. Browse uses a twelve-title grid. Text is rendered with the bundled Inter variable TrueType font using the native stb_truetype rasterizer; there is no browser or webview. After the first frame has been displayed, Home starts a delayed background AniList refresh; the worker fetches trending metadata, up to twelve covers, and a hero image (falling back to the first cover if no banner exists). Compressed images stay in bounded RAM buffers, are downscaled before texture creation, and are never written to disk. Full schedule data, community functionality, and video playback are not yet complete. The layout work is being build-checked before a test package is offered. Pixel-for-pixel comparison against the original image still needs the reference image to be present for a direct visual check.

## Build requirements

GitHub Actions installs OpenOrbis and LibOrbisPkg, runs host-side parser tests, compiles the native executable, packages the PS4 application, and validates the resulting package structure. On each push to `main`, it also creates or updates the `latest` GitHub Release with the uncompressed `LunaPulse.pkg`; the existing workflow artifact upload remains available.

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

The native AniList client downloads JPEG/PNG covers only from the AniList CDN.
Each compressed image is limited to 2 MiB, and the six Browse slots are therefore
bounded to 12 MiB of compressed artwork. Images are held temporarily in RAM,
decoded on the SDL render thread, and displayed as SDL textures. The decoder
rejects images above 2048 pixels per side or 3 megapixels. No cover image is
written to the PS4 filesystem. Texture and image-codec cleanup runs before
renderer and SDL shutdown. The network worker is owned and joined rather than
detached.

The image pipeline feeds the Home poster rows, hero banner, quick-access cards,
and Browse grid from the same live AniList result set. Poster textures are
limited to 512x512 and the hero texture to 1920x512 to reduce GPU memory use.
A successful CI build proves compilation and package structure, not that live
CDN requests have been tested on a physical PS4.

