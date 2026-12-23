# LunaPulse-PS4

LunaPulse is being developed as a **native PS4 homebrew application** for jailbroken PS4 systems. The installed application is intended to render its own interface with SDL2 and receive DualShock 4 input directly. It is not intended to launch a browser, webview, or bundled website.

## Current status

This is an early native application scaffold, not a finished anime application and not yet verified to launch reliably on PS4 hardware. The native executable currently draws a static SDL2 interface with basic sidebar navigation. The catalog, search, live schedule, profile editing, and playback are not yet implemented in the native app. The current placeholder watchlist can be toggled from a detail panel and is saved locally through SDL's per-application preference directory; this has passed CI compilation but still needs confirmation on PS4 hardware.

The old web directory is not part of the PS4 package and is not used as the application's runtime.

## Native implementation roadmap

1. Stabilize startup and verify the SDL2/OpenOrbis runtime on hardware.
2. Implement native focus, navigation, and actionable screens for all sections.
3. Add a native AniList GraphQL client and render returned metadata in SDL2.
4. Add native local profile and watchlist persistence.
5. Investigate a compatible native playback path before implementing episode playback.

AniList is intended to provide metadata only. It does not provide the application's UI or an episode-streaming service.

## Build

GitHub Actions uses OpenOrbis and LibOrbisPkg to compile and package the native executable. A successful CI build confirms compilation and package structure only; it does not prove PS4 launch compatibility. Do not treat a generated PKG as hardware-tested.

- Title: LunaPulse
- Title ID: LUNA00001
- Version: 1.00
- Native renderer: SDL2 software renderer
- Input: DualShock 4 through OpenOrbis Pad APIs

## Safety note

Because an earlier build froze the console during launch, new packages should not be installed until startup compatibility has been independently verified on suitable test hardware or a compatible emulator.
