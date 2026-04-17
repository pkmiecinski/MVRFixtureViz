# MVRFixtureViz Plugin

Unreal Engine 5.6 plugin for DMX fixture visualization and NDI video receive in MVR-imported stages.

## Plugin Location
- Source: `/Users/pkmiecinski/Projekty/Unreal/Plugins/MVRFixtureViz/`
- Referenced via `AdditionalPluginDirectories` in `.uproject`

## Components
- **UMVRDMXFixtureComponent** — DMX-driven fixture with pixel RGBW, pan/tilt, zoom, strobe
- **UMVRStageSetupComponent** — Stage setup helper
- **UMVRVideoScreenComponent** — Video screen plane (assign material with NDI texture)
- **UNDIReceiverComponent** — Receives NDI video stream into a UTexture2DDynamic (macOS only, requires NDI Advanced SDK for Apple)

## NDI Receiver (macOS)
- Dynamically loads `/Library/NDI Advanced SDK for Apple/lib/macOS/libndi_advanced.dylib` at runtime
- No link-time dependency — graceful no-op if SDK not installed
- Set `SourceName` to filter NDI sources, or leave empty for auto-connect
- `OutputTexture` property is the live video texture (BGRA, auto-resizing)
- Uses FrameSync for smooth playback at ~60Hz tick
- Headers: MIT-licensed NDI SDK headers in `Source/ThirdParty/NDI/Include/`

## Rebuilding the Plugin

**When adding new .h/.cpp files**, UE will NOT pick them up automatically. The stale `.dylib` cached in the project's `Binaries/Mac/` gets loaded instead of recompiling.

### Steps:
1. **Close Unreal Editor**
2. Run the rebuild script:
   bash /Users/pkmiecinski/Projekty/Unreal/Plugins/MVRFixtureViz/rebuild_plugin.sh
3. **Reopen the project** — UE will recompile the plugin from scratch

### What the script does:
- Removes stale `UnrealEditor-MVRFixtureViz.dylib` from project `Binaries/Mac/`
- Wipes plugin `Intermediate/` and `Binaries/` directories
- Cleans project-level MVRFixtureViz intermediates
- Verifies all source files are present

### Why this is needed:
UE caches the compiled `.dylib` in `SimpleStage/Binaries/Mac/`. Hot Reload and Live Coding only detect changes to **existing** files. New `.cpp`/`.h` files are invisible until the cached binary is deleted and UE is forced to do a full recompile.

`GenerateProjectFiles.sh` alone does NOT fix this — the `.rsp` response files also cache the source file list.

## Build Requirements
- Engine: `/Users/Shared/Epic Games/UE_5.6/`
- Dependencies: DMXRuntime, DMXProtocol, RenderCore, RHI, NDISDK (Mac only)
- NDI: `/Library/NDI Advanced SDK for Apple/` (installed separately from ndi.video)
- Python 3.12+ for StageParser

## Build Command
```bash
"/Users/Shared/Epic Games/UE_5.6/Engine/Build/BatchFiles/Mac/Build.sh" SimpleStageEditor Mac Development \
  -Project="/Users/pkmiecinski/Projekty/Unreal/VirtualSets/SimpleStage/SimpleStage.uproject" \
  -Plugin="/Users/pkmiecinski/Projekty/Unreal/Plugins/MVRFixtureViz/MVRFixtureViz.uplugin"
```
