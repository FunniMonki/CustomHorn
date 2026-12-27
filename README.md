# Custom Horn

A Kerosene addon for GTA VI (Xbox Series build 1.0.2.1) that replaces your vehicle's horn with a sound file of your choice.

## Install

1. Copy `CustomHorn.asi` next to `Kerosene.asi`:
   - **VISE Loader / Vodka:** `C:\Larp\Grand Theft Auto VI\Vodka\plugins\`
   - **ViceHook / VIctory / darner / larp:** the `mods` folder that holds `Kerosene.asi`.
2. Start the game or reload plugins. Kerosene creates the addon folder and the **Addons > Custom Horn** page.
3. Open **Addons > Custom Horn** and press **Where Is the Folder?** — or use the **Folder** row. Drop `.wav`, `.mp3`, `.flac`, `.wma`, `.m4a` or `.aac` files into that folder.
4. Press **Rescan Horn Files**, pick a sound, get in a vehicle and hold the horn.

The data folder is `mods\Kerosene\addons\kerosene.customhorn\` inside Kerosene's folder. Under the Vodka/VISE setup that is `plugins\Kerosene\addons\kerosene.customhorn\`.

## How it works

- **Mute Default Horn** (on): mutes the game's horn on the vehicle you are driving with `AUDIO::SET_HORN_ENABLED(vehicle, FALSE)` and restores it when you get out, switch the addon off, or unload it.
- **Horn detection:** the game's own `PED::_IS_PED_HONKING` (`0x379EC409C764E2E7`), with **E** / **L3** as a fallback while Kerosene's menu is closed.
- **Sound:** ViceHook's exported `audioPlayAt` / `audioMove` / `audioStop` calls play the selected file looped at the car's position and move it with the car. No game files are changed and Kerosene 0.15 / addon API 1.4 is not required.

## Settings

All are remembered between sessions:

| Row | Default | What it does |
|---|---|---|
| **Custom Horn** | On | Master switch. |
| **Mute Default Horn** | On | Stops the stock horn playing underneath. Turn off if you want both, or if your horn is bound to a key other than E / L3 and detection does not follow. |
| **Horn Sound** | First file | The sound to loop. Up to 64 files are listed. |
| **Volume** | 80% | Custom horn volume. |
| **Range** | 80 m | How far from the car it can be heard. |
| **Rescan Horn Files** | — | Looks in the folder again. |
| **Where Is the Folder?** | — | Shows the folder path in a corner message. |

Supported files are WAV, MP3, FLAC, WMA, M4A and AAC (what Windows' own decoders read through ViceHook).

## Build

Needs Visual Studio 2022 (Community or Build Tools) with **Desktop development with C++**.

```bat
build.bat
```

Output: `CustomHorn.asi`. Uses Kerosene addon API 1.3 (Kerosene 0.13.5 or newer) and the ViceHook SDK.

## Repository layout

- `src/CustomHorn.cpp` — addon logic
- `include/kerosene_addon.h` — Kerosene addon API header (MIT)
- `third_party/vicehook/` — ViceHook SDK headers and export list (MIT)
- `CustomHorn.asi` — built addon
- `build.bat`, `LICENSE`, `README.md`

## Status

Compiled with MSVC x64 (`/MT`); exports and dependencies checked (`kerosene_addon_info`, `kerosene_addon_init`, `kerosene_addon_shutdown`; imports `ViceHook.dll` and `KERNEL32.dll`). The honk native and ViceHook audio exports were checked against public GTA VI 1.0.2.1 / ViceHook sources. In-game verification is still pending.

## Credits

- Kerosene addon API by NaVAWU and the Kerosene contributors (MIT).
- ViceHook SDK and its audio calls by Ethan Aldrich and the ViceHook contributors (MIT).
- `PED::_IS_PED_HONKING` id from public GTA VI native research (openRAGE / ViceHook data).
