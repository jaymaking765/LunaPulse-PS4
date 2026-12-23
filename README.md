# LunaPulse-PS4

A dark, anime-discovery interface and early native PS4 homebrew scaffold for jailbroken PS4 systems.

## Current project status

This repository contains an early OpenOrbis build pipeline and a browser-based UI prototype. It is **not yet a verified, installable PS4 application**. The native entry point is currently a bootstrap loop; a supported PS4 graphics/input renderer still needs to be implemented and tested on hardware or an emulator.

## Frontend preview

Open `web/index.html` in a modern browser or serve the repository with a local static web server. The frontend uses the public AniList GraphQL API for anime metadata, covers, trending titles, and airing schedules. It does not stream or host anime episodes.

## Features in the preview

- Dark 1080p-inspired LunaPulse layout with Home, Browse, Schedule, Community, Profile, and Notifications views.
- AniList-powered trending and seasonal anime discovery.
- Search, genre and sort filters, airing schedule, title detail panels, and local watchlist.
- Local profile preferences stored in browser localStorage.
- Keyboard focus navigation and basic gamepad button handling.

## PS4 build

The GitHub Actions workflow in `.github/workflows/build.yml` uses OpenOrbis and LibOrbisPkg. The packaging recipe and native ABI/library flags are scaffolding and must be validated against the exact installed tool versions. A successful CI package build alone would not prove the interface runs on PS4.

## Controls

- Keyboard: arrows to move focus, Enter to select, Escape to close/back, / to search.
- DualShock 4: basic button input is detected in the browser preview where a browser runtime exposes the Gamepad API.

## Legal and network notes

LunaPulse is an anime discovery frontend. It links to metadata and official trailer references where provided; it does not provide copyrighted video streams. AniList API availability and network access are required for live catalog data.
