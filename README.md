# Leonida First Response

A police mod for GTA VI, inspired by LSPDFR for GTA V: go on duty, patrol, stop cars and answer callouts.

> [!WARNING]
> **Work in progress, not released.** There is nothing to download yet. Parts are untested or broken, and anything can change.

<img src="docs/menu.png" alt="The menu" width="620">
<img src="docs/lights.png" alt="The emergency light panel" width="330">

*Both pictures are drawn by the mod's own interface code outside the game, not in-game screenshots.*

## What is there so far
- **Shifts:** start at one of eleven stations, in that agency's uniform, beside its patrol car. The real police leave you alone.
- **Patrol cars** for nine agencies, with police kit, livery, lights and roof bar, and a preview in the menu
- **Lights and siren:** three stages, wail and phaser, arrow board, work lights and a radar
- **Traffic stops:** check the driver and the plate, search, ticket, arrest
- **One callout:** a shooting with many units responding, some already at the scene
- **A menu of its own,** for mouse, keyboard and pad

## Known problems and next steps
- Police cars sent to a callout often fall behind
- Most stations, uniforms and liveries have not been checked in game
- Played on only one PC setup so far
- Planned: requesting backup, drivers who flee or are armed, more callouts

## Technical
A C++ `.asi` plugin for [VISE](https://github.com/letilav0/VISE) 0.9.0; it is also built to run on [ViceHook](https://github.com/0x000NULL/vicehook). Made for game build 1.0.2.1.

| Folder | Holds |
|---|---|
| `plugin/` | the source and the SDK headers it needs |
| `scripts/` | `build.ps1` builds it (Visual Studio 2022 Build Tools with C++), `deploy.ps1` copies it to the folders listed in `scripts/mods-folder.txt` |
| `tests/` | `run.bat <output folder>` checks what can be checked without the game |

## Credits
- ViceHook (MIT), Ethan Aldrich: the SDK, spawning, outfits, the menu's mouse and more
- VISE (MIT), letilav0: the host and its plugin interface
- Kerosene (MIT), ACDevkit and contributors: police kits, unlocking cars, model names
- Station and callout positions: "GTA VI Landmarks Data" (CC BY 4.0) by gtadb.org and contributors, https://map.gtadb.org; selected and shortened
- Native names and notes: ragetools/vi-natives
- Liveries and light sets per agency: data listed by the Save Garage project

Details and licence texts: [plugin/NOTICE.md](plugin/NOTICE.md).

## Licence
No licence has been chosen yet for this mod's own code. The third-party parts keep their own.

Unofficial fan project, not affiliated with or endorsed by Rockstar Games or Take-Two Interactive. It contains no game files.
