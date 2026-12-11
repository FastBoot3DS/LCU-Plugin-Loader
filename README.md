# LCU Plugin Loader: DirectInput8 Proxy & Mod Loader

A lightweight DirectInput8 (`dinput8.dll`) proxy DLL and plugin loader for **LEGO City Undercover** (PC / DirectX 11).

This tool acts as the root entry point for the game process, automatically discovering and loading mod plugins from a `plugins/` folder without requiring separate system DLL proxy names (e.g. `dxgi.dll`, `d3d11.dll`) or fighting with tools like ReShade or Special K.

## PLEASE READ

Due to the way these plugins work please only install plugins from sources you really do trust because these plugins are just like any other DLL file and is able to execute code.

I strongly recommend only installing a plugin you have built your self from a public open source repo from someone trust worthy or take the time to understand what a plugin is doing and general common sense for noticing malicious intent behind code.  

---

## Table of Contents
- [Features](#features)
- [Requirements](#requirements)
- [Building](#building)
  - [Option A: Via VS Code (Recommended)](#option-a-via-vs-code-recommended)
  - [Option B: Via Command Line](#option-b-via-command-line)
- [Releases](#releases)
- [Installation & Setup](#installation--setup)
- [Plugin Organization Guide](#plugin-organization-guide)
  - [Folder Structure](#folder-structure)
  - [Disabling Plugins](#disabling-plugins)
  - [Plugin manifest](#plugin-manifest)
- [Plugin Developer API](#plugin-developer-api)
  - [Lifecycle Hooks](#lifecycle-hooks)
  - [Manifest plugin logging](#manifest-plugin-logging)
- [Repository Structure](#repository-structure)

---

## Features

* **Zero DLL Conflicts**: Loads unlimited mod plugins dynamically into the game without needing additional proxy wrappers.
* **Folder-Per-Plugin Architecture**: Mods can live in their own dedicated folders alongside config files (`.ini`, `.json`), assets, and dependencies.
* **Altered Search Path**: Uses `LOAD_WITH_ALTERED_SEARCH_PATH` so plugins inside subdirectories can resolve their own private dependency DLLs automatically.
* **Non-Blocking Async Init**: Plugin discovery and loading runs on a background worker thread during startup to avoid hanging the game's initial window creation.
* **Loader-Only Logging**: `PluginLoader.log` contains loader diagnostics; manifest-backed plugins can write to their own per-plugin logs.
* **Plugin Manifests and Per-Plugin Logs**: Folder-based plugins can declare metadata in `plugin.json` and use the loader API to write to their own `plugins/<folder>/logs/` directory.
* **Instant Toggle**: Disable any mod or folder instantly by appending `.disabled` or prefixing with `_`.

---

## Requirements

* **Python 3.8+** (for executing `build.py`)
* **x86_64 MinGW-w64 GCC Toolchain** (`g++` and `gcc` targeting Windows 64-bit, e.g. via [MSYS2 UCRT64 / MINGW64](https://www.msys2.org/))
  * Must be present in your `PATH`, or specified via the `CXX` and `CC` environment variables.

---

## Building

### Option A: Via VS Code (Recommended)

1. Open the project folder in Visual Studio Code.
2. Press `Ctrl + Shift + B` (or open the Command Palette with `Ctrl + Shift + P` and select **Tasks: Run Build Task**).
3. Select **LCU Plugin Loader: Build all**.
4. The output DLL will be generated in `bin/dinput8.dll`.

### Option B: Via Command Line

Run `build.py` directly using Python:

```powershell
python build.py
```

The MinHook dependency is a Git submodule. If it is missing after cloning,
initialize it with `git submodule update --init --recursive`.

#### Custom Compiler:
If the MinGW compilers are not in your system `PATH` or you wish to use a specific toolchain:

```powershell
# In PowerShell:
$env:CXX = "C:\msys64\ucrt64\bin\g++.exe"
$env:CC = "C:\msys64\ucrt64\bin\gcc.exe"
python build.py

# In Command Prompt (cmd.exe):
set CXX=C:\msys64\ucrt64\bin\g++.exe
set CC=C:\msys64\ucrt64\bin\gcc.exe
python build.py
```

The script verifies:
1. Loader and MinHook source files exist.
2. Both compilers target x86_64 Windows.
3. Compiles MinHook and the loader, linking with `-O2 -std=c++17 -static -static-libgcc -static-libstdc++`.
4. Outputs the finished binary to `bin/dinput8.dll`.

## Releases

Pushing a version tag such as `v1.0.0` triggers a GitHub Actions workflow that
builds `dinput8.dll` and attaches it to a GitHub release with generated release
notes.

---

## Installation & Setup

1. Copy the compiled `bin/dinput8.dll` into your game installation directory alongside `LEGOLCUR_DX11.exe`:
   ```text
   steamapps/common/LEGO City Undercover/
   ├── LEGOLCUR_DX11.exe
   ├── dinput8.dll
   └── plugins/
   ```
2. Place any mod plugins into the `plugins/` folder (the loader will also create this directory automatically on first launch if missing).
3. Launch the game normally via Steam or `LEGOLCUR_DX11.exe`.
4. Check `PluginLoader.log` in the game directory to verify that plugins loaded successfully.

---

## Plugin Organization Guide

### Folder Structure

The loader supports both dedicated directories and standalone loose DLLs:

```text
LEGO City Undercover/
├── LEGOLCUR_DX11.exe
├── dinput8.dll                      <-- Plugin Loader
├── PluginLoader.log                 <-- Output log
└── plugins/
    ├── TowTruckTweaks/              <-- Dedicated folder
    │   ├── plugin.json              <-- Optional plugin metadata and entry point
    │   ├── TowTruckTweaks.dll       <-- Mod binary
    │   └── config.ini               <-- Mod settings
    ├── MultiplayerMod/              <-- Dedicated folder
    │   ├── MultiplayerMod.dll
    │   └── network_settings.json
    └── StandaloneTool.dll           <-- Standalone loose plugin
```

### Disabling Plugins

To temporarily disable a mod without deleting it:
* **Disable a folder**: Append `.disabled` (e.g. `plugins/MultiplayerMod.disabled/`) or prefix with `_` (e.g. `plugins/_MultiplayerMod/`).
* **Disable a DLL**: Append `.disabled` (e.g. `plugins/TowTruckTweaks/TowTruckTweaks.dll.disabled`) or prefix with `_` (e.g. `_StandaloneTool.dll`).

The loader will automatically ignore these files and folders during discovery.

### Plugin manifest

`plugin.json` is optional for backwards compatibility. If present in a plugin
folder, the loader validates it and loads only the declared entry DLL; an
invalid manifest or missing entry DLL causes that plugin folder to be skipped.
Plugins without a manifest, including loose DLLs in `plugins/`, continue to load
using the legacy behavior.

The manifest is a flat JSON object containing string values:

```json
{
  "schemaVersion": "1",
  "id": "tow-truck-tweaks",
  "name": "Tow Truck Tweaks",
  "version": "1.0.0",
  "author": "Example Author",
  "description": "Small gameplay tweaks for tow trucks.",
  "repository": "https://github.com/example/tow-truck-tweaks",
  "entryDll": "TowTruckTweaks.dll"
}
```

`schemaVersion`, `id`, `name`, `version`, `author`, and `entryDll` are required.
`id` must use lowercase letters, digits, hyphens, and underscores. `entryDll`
must be a DLL filename in the same folder. `description` and `repository` are
optional; the repository URL, when provided, must use HTTP or HTTPS.

---

## Plugin Developer API

### Lifecycle Hooks

When a plugin is loaded, Windows calls its standard `DllMain(DLL_PROCESS_ATTACH)` routine.

Additionally, the loader checks for an exported `PluginInit` (or `ModInit`) function:

```cpp
#include <windows.h>

extern "C" __declspec(dllexport) void PluginInit() {
    // Optional initialization routine called immediately after LoadLibrary
}

BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID lpvReserved) {
    if (fdwReason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hinstDLL);
        // Standard DllMain entry point
    }
    return TRUE;
}
```

Plugins may optionally export `PluginUpdate` and/or `PluginShutdown` with C
linkage and no parameters:

```cpp
extern "C" __declspec(dllexport) void PluginUpdate() {
    // Called on the game thread once per frame while the game is running.
}

extern "C" __declspec(dllexport) void PluginShutdown() {
    // Called on the game thread once when the game loop exits normally.
}
```

Plugins that need the game object passed to the game's frame-processing
function may instead export `PluginUpdateWithContext(void*)`:

```cpp
extern "C" __declspec(dllexport) void PluginUpdateWithContext(void* gameInstance) {
    // Called on the game thread once per frame with the game object pointer.
}
```

If a plugin exports both update callbacks, the loader calls
`PluginUpdateWithContext` and skips `PluginUpdate` for that frame. Existing
plugins that export only `PluginUpdate` continue to work unchanged.

These callbacks run after the game's frame-processing function returns, and
must remain short and non-blocking. The loader installs the callback hook only
when at least one plugin exports one of these functions. The hook is guarded by
an executable signature check and may be unavailable for other game builds.

### Manifest plugin logging

Manifest-backed plugins can export `PluginInitV2` and receive their plugin
identity and a loader-managed logger. The loader serializes writes and stores
the log in
`plugins/<plugin-folder>/logs/<plugin-id>.log`:

```cpp
#include "PluginAPI.h"

extern "C" __declspec(dllexport)
void PluginInitV2(const PluginLoaderAPI* api) {
    api->log(api->loggerContext, PLUGIN_LOG_INFO, "Initialized version %s",
             "1.0.0");
}
```

`PluginAPI.h` is in the loader's `include/` directory. The API version is `1`.
The logger callback accepts `printf`-style arguments and supports
`PLUGIN_LOG_DEBUG`, `PLUGIN_LOG_INFO`, `PLUGIN_LOG_WARNING`, and
`PLUGIN_LOG_ERROR`. When `PluginInitV3` is absent, `PluginInitV2` takes
precedence over the existing `PluginInit`/`ModInit` hooks; those legacy hooks
remain supported.
The old shared `PluginLog` and `LCU_Log` exports are removed; plugins using
those exports should migrate to this manifest-based API.
Loader and per-plugin log entries include local timestamps with millisecond
precision.

Manifest plugins can opt into `PluginInitV3` to receive the separate game
symbol API while retaining the loader API:

```cpp
#include "PluginAPI.h"

static PluginGetLegoGameCallback getLegoGame = nullptr;
static PluginLogCallback log = nullptr;
static void* loggerContext = nullptr;
static bool loggedLegoGame = false;

extern "C" __declspec(dllexport)
void PluginInitV3(const PluginLoaderAPI* loader, const PluginGameAPI* game) {
    log = loader->log;
    loggerContext = loader->loggerContext;
    loader->log(loader->loggerContext, PLUGIN_LOG_INFO, "Game API v%u",
                 game->version);
    if (game->version >= 2) {
        getLegoGame = game->getLegoGame;
    }
}

extern "C" __declspec(dllexport)
void PluginUpdateWithContext(void*) {
    if (getLegoGame == nullptr || loggedLegoGame) return;
    LegoCityGame* game = getLegoGame();
    if (game == nullptr) return;
    log(loggerContext, PLUGIN_LOG_INFO, "theLegoGame is available at %p",
        static_cast<void*>(game));
    loggedLegoGame = true;
}
```

`PluginInitV3` takes precedence over `PluginInitV2`; `PluginInitV2` and the
legacy hooks remain supported. The game API is currently version `2`.
`getGameFramework()` retrieves the game's `theGameFramework` global as an
opaque `GameFramework*`; `getLegoGame()` retrieves `theLegoGame` as an opaque
`LegoCityGame*`. Both pointers may be null before the game has initialized
them, or if the executable does not match the verified symbol references.
Call them from a game-thread callback; these are borrowed game pointers and
their layouts are not yet part of the public API. `getLegoGame` is available
starting with game API version 2.

This convention controls logs written through the loader API; native plugins
are unrestricted DLLs and can still write files directly elsewhere.

---

## Repository Structure

```text
LCU-PluginLoader/
├── .vscode/
│   └── tasks.json                   <-- VS Code default build task ("Ctrl+Shift+B")
├── bin/
│   └── dinput8.dll                  <-- Built proxy DLL binary
├── deps/
│   └── minhook/                     <-- Game-thread callback hook dependency
├── include/
│   ├── PluginLoader.h               <-- Plugin loader interface
│   ├── PluginAPI.h                  <-- Public plugin metadata/logging API
│   ├── PluginManifest.h             <-- Manifest metadata and validation interface
│   ├── PluginLogger.h               <-- Per-plugin logger setup interface
│   └── PluginCallbacks.h            <-- Lifecycle callback hook interface
├── src/
│   ├── main.cpp                     <-- DirectInput8 proxy exports, DllMain & loader logging
│   ├── PluginLoader.cpp             <-- Plugin discovery and loading
│   ├── PluginManifest.cpp           <-- Manifest parsing and validation
│   ├── PluginLogger.cpp             <-- Per-plugin API logging
│   └── PluginCallbacks.cpp          <-- Game-thread lifecycle callback hook
├── build.py                         <-- Automated Python build script
└── README.md                        <-- This documentation
```
