# MVR Fixture Visualizer — Setup Guide

## What This Plugin Does

`MVRFixtureViz` bridges **Datasmith-imported geometry** with **DMX fixture patches** to create a working stage visualizer in Unreal Engine 5. When DMX data arrives (e.g. from TouchDesigner via Art-Net), the plugin drives:

- **Light intensity** (Dimmer) — SpotLight/PointLight intensity + emissive material brightness
- **Color** (Red/Green/Blue/White/Amber) — Light color + emissive material color
- **Pan/Tilt** — Rotation of designated sub-components
- **Zoom** — SpotLight cone angle
- **Shutter/Strobe** — Light on/off strobe

---

## Prerequisites

1. **DMXProtocol** and **DMXFixtures** plugins enabled (already done in .uproject)
2. Your MVR file imported (Datasmith for geometry, MVR import for DMX Library)
3. TouchDesigner (or other DMX source) sending **Art-Net** to this machine

---

## Critical Fix Already Applied: DMX Network Config

The original project had the Art-Net input port set to `InternalOnly`, which means **only DMX sent from within the engine was received**. This has been changed to `Broadcast` in `Config/DefaultEngine.ini` so external Art-Net from TouchDesigner is now accepted.

If you need to change network settings later, go to:
**Project Settings → Plugins → DMX → Input Ports**

---

## Step-by-step Setup

### Step 1: Generate Project Files & Compile

Since we added a C++ plugin, you need to compile:

```bash
# On macOS, open the project in Xcode:
# Right-click MyProject2.uproject → Generate Xcode Project
# Then build from Xcode

# OR from the editor: File → Refresh/Generate Project Files, then build
```

If `DMXRuntime` module is not found during compilation, try changing it to `DMXEngine` in `Plugins/MVRFixtureViz/Source/MVRFixtureViz/MVRFixtureViz.Build.cs`.

### Step 2: Verify DMX Reception

1. Open UE Editor
2. Open **Window → DMX → DMX Control Console**
3. Send DMX from TouchDesigner (Art-Net, Universe 1)
4. You should see values changing in the DMX Control Console
5. If not: check **Project Settings → Plugins → DMX → Input Ports** — ensure the port is set to **Broadcast** (not InternalOnly)

### Step 3: Set Up Fixtures (Manual Method)

For each Datasmith-imported fixture actor:

1. **Select the fixture actor** in the World Outliner
2. **Add Component → DMXComponent** (from the DMX category)
3. In the DMXComponent details, set the **Fixture Patch** to the matching patch from your DMX Library
4. **Add Component → MVR DMX Fixture** (from the DMX category)
5. The MVR DMX Fixture component will auto-discover lights, meshes, and set up everything
6. **Play** — the fixture should now respond to DMX!

### Step 3 (Alternative): Batch Setup with Stage Manager

1. Create an **empty actor** in the level, name it "StageManager"
2. **Add Component → MVR Stage Setup** (from the DMX category)
3. In the component details, assign your **DMX Library** asset
4. Click **"Setup All Fixtures"** button in the Details panel
5. The component will try to match fixture patch names with actor names and auto-wire everything
6. Check the **Output Log** for matching results

### Step 4: Fine-tune

Select any fixture actor and adjust the **MVR DMX Fixture** component settings:

| Parameter | Description | Default |
|-----------|-------------|---------|
| `MaxLightIntensity` | Candelas at 100% dimmer | 80,000 |
| `MaxEmissiveIntensity` | Material emissive multiplier | 50 |
| `MinBeamAngle` / `MaxBeamAngle` | Zoom range in degrees | 3.7° – 35° |
| `PanRange` / `TiltRange` | Movement range in degrees | 540° / 270° |
| `EmissiveMeshNameFilters` | Substrings to identify glowing meshes | lens, led, head, beam... |
| `bCreateLightIfMissing` | Auto-create a SpotLight | true |

---

## How It Works

### DMX Data Flow

```
TouchDesigner (Art-Net UDP)
    ↓
UE5 DMX Protocol Plugin (receives Art-Net on port 6454)
    ↓
DMX Input Port (now set to Broadcast)
    ↓
UDMXEntityFixturePatch (maps raw channels to named attributes via GDTF)
    ↓
UDMXComponent (on the fixture actor, bound to the patch)
    ↓
UMVRDMXFixtureComponent (reads attributes, drives visuals)
    ↓
SpotLight + Dynamic Materials (visible result)
```

### GDTF → UE Attribute Mapping

Your GDTF files define channel functions like `ColorAdd_R`. The UE DMX settings (in DefaultEngine.ini) map these to UE attribute names via keywords:

| UE Attribute | GDTF Keywords |
|-------------|---------------|
| Dimmer | Intensity, Strength, Brightness |
| Red | ColorAdd_R |
| Green | ColorAdd_G |
| Blue | ColorAdd_B |
| White | ColorAdd_W |
| Pan | Pan |
| Tilt | Tilt |
| Shutter | Strobe |
| Zoom | Zoom |

### Component Auto-Discovery

The component finds sub-components on the actor by matching their names (case-insensitive) against configurable filter lists:

- **Emissive meshes**: names containing "lens", "led", "light", "head", "beam", "emitter", "glass", "diffuser"
- **Pan target**: names containing "yoke", "base", "pan"
- **Tilt target**: names containing "head", "tilt"

If no mesh names match, it falls back to treating all meshes as emissive (for fixtures with ≤4 meshes).

---

## TouchDesigner Art-Net Setup

Make sure TouchDesigner is configured to output Art-Net:

1. **CHOP → DMX Out** node
2. Protocol: **Art-Net**
3. **Network**: 
   - If same machine: `127.0.0.1` or `localhost`
   - If different machine: target machine's IP
4. **Universe**: Must match the fixture patch universe (typically starting at 1)
5. **Channels**: Must match the fixture patch starting address

---

## Troubleshooting

| Problem | Solution |
|---------|----------|
| DMX Control Console shows no values | Check Input Port: must be Broadcast, not InternalOnly. Check that TD sends to the correct IP/port (6454 for Art-Net) |
| Values appear in Console but fixture doesn't respond | Verify the UDMXComponent has the correct Fixture Patch assigned |
| SpotLight doesn't appear | Ensure `bCreateLightIfMissing` is true on the MVR DMX Fixture component |
| Emissive materials don't glow | The material must have a parameter named "EmissiveColor" or "EmissiveIntensity". Create a compatible material |
| Compilation error: DMXRuntime not found | Change `DMXRuntime` → `DMXEngine` in MVRFixtureViz.Build.cs |
| Fixtures turn on but wrong color | Check the DMX attribute mapping in Project Settings → DMX → Attributes |

---

## Creating an Emissive Material

For the best visual result, create a material with these parameters:

1. **Content Browser → Add → Material**, name it `M_DMXEmissive`
2. Set **Shading Model** to **Unlit** (or Default Lit with emissive)
3. Add a **Vector Parameter** named `EmissiveColor` (default: white)
4. Add a **Scalar Parameter** named `EmissiveIntensity` (default: 0)
5. Multiply EmissiveColor × EmissiveIntensity → plug into **Emissive Color** output
6. Apply this material to the lens/LED mesh of your fixture
7. The MVR DMX Fixture component will automatically create a Dynamic Material Instance and drive these parameters

---

## File Structure

```
Plugins/MVRFixtureViz/
├── MVRFixtureViz.uplugin
└── Source/MVRFixtureViz/
    ├── MVRFixtureViz.Build.cs
    ├── Public/
    │   ├── MVRFixtureVizModule.h
    │   ├── MVRDMXFixtureComponent.h    ← Main fixture visualizer component
    │   └── MVRStageSetupComponent.h    ← Batch setup helper
    └── Private/
        ├── MVRFixtureVizModule.cpp
        ├── MVRDMXFixtureComponent.cpp
        └── MVRStageSetupComponent.cpp
```
