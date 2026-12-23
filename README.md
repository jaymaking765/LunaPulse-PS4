# LunaPulse-PS4

LunaPulse is being developed as a **native PS4 homebrew application** for jailbroken PS4 systems. The installed application is intended to render its own interface with SDL2 and receive DualShock 4 input directly. It is not intended to launch a browser, webview, or bundled website.

## Current status

This is an early native application scaffold, not a finished anime application and not yet verified to launch reliably on PS4 hardware. The native executable currently draws an SDL2 interface with basic sidebar navigation. The catalog, search, live schedule, profile editing, and playback are not yet implemented in the native app.

A small native AniList GraphQL HTTPS transport has now been added using the OpenOrbis SceNet/SceSsl/SceHttp APIs. It issues a public, read-only trending-anime query and returns bounded raw JSON for the next parsing/UI step. It does not require an AniList account or token. Networking is initialized lazily only when the transport function is called; it is not initialized during application startup. The transport is compiled into the app but is not yet connected to a visible screen, and live PS4 network behavior remains unverified.

The transport deliberately does not install a permissive SSL callback or disable certificate checks. It relies on the platform HTTP client's normal TLS verification. The API should be called sparingly and should handle AniList rate limits and service outages.

The current placeholder watchlist can be toggled from a detail panel and is saved locally through SDL's per-application preference directory; this has passed CI compilation but still needs confirmation on PS4 hardware.

The old web directory is not part of the PS4 package and is not used as the application's runtime.

## Native implementation roadmap

1. Stabilize startup and verify SDL2, local save storage, and network access on hardware.
2. Parse the AniList JSON response and render real titles, covers, and metadata in the native SDL2 interface.
3. Implement native search, filters, schedule, and actionable screens.
4. Add native local profile and full watchlist persistence.
5. Investigate a compatible native playback path before implementing episode playback.

AniList is intended to provide metadata only. It does not provide the application's UI or an episode-streaming service.

## Build

GitHub Actions uses OpenOrbis and LibOrbisPkg to compile and package the native executable. A successful CI build confirms compilation and package structure only; it does not prove PS4 launch or network compatibility. Do not treat a generated PKG as hardware-tested.

- Title: LunaPulse
- Title ID: LUNA00001
- Version: 1.00
- Native renderer: SDL2 software renderer
- Input: DualShock 4 through OpenOrbis Pad APIs
- Metadata: AniList public GraphQL API through native PS4 HTTPS APIs

## Safety note

Because an earlier build froze the console during launch, new packages should not be installed until startup compatibility has been independently verified on suitable test hardware or a compatible emulator.


## Native AniList integration status

The Browse screen can request the public AniList trending list with the DualShock 4
Triangle button (or **R** on a keyboard). The request runs on a detached SDL worker
thread so the native render loop is not blocked by the HTTPS request. A bounded
JSON parser extracts up to six IDs, titles, cover URLs, episode counts, and scores;
the current Browse cards display the title, episode count, and score for the first
four results. The cover URL is parsed but cover-image downloading/decoding and
image presentation are not implemented yet.

Networking is user-triggered, not performed during application startup. Failures
are shown in the Browse screen and can be retried. This has passed CI compilation
and host-side parser tests, but live HTTPS behavior, thread behavior, and safe
launch on a physical PS4 have not yet been validated. Do not treat a successful
GitHub package build as proof of console compatibility.
