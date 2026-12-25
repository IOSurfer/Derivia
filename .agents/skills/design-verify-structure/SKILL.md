---
name: design-verify-structure
description: >-
  Design, author, tune, and verify modular 1890s architectural kits (ArchKit), playable Tier-A
  building templates (structure_templates_1890s.json), terrain-adaptive curved Tier-B spline
  structures (spline_structures_1890s.json), planetary placement rules (structure_sets.json),
  Beardifier terrain pads, hinged doors, exclusive work zones, and unified InteractableComponent
  bindings in Derivia + The Uncharted Earth using Structure Studio Lab.
---

# Structure Design, Curved Splines, Unified Interaction & Verification

Use this skill whenever adding, tuning, or auditing architectural kits, Tier-A playable building templates, Tier-B curved civil-engineering splines, regional/civilization palettes, or planetary placement rules (`structure_sets.json`). Every new structure MUST preserve the **1880s–1914 Belle Époque & Scientific Expedition aesthetic** (unless explicitly tagged as an ancient ruin), **zero floating corners/piers on slopes**, **clean Sims-4 cutaway layers**, **unified `InteractableComponent` interactions**, and **full Structure Studio Lab + headless test verification**.

## 1. Three-Layer Architecture

```mermaid
flowchart LR
    subgraph CPP["1. Derivia C++ Authority (StructureSystem)"]
        RULES["structure_sets.json\n(LoadStructureRulesJson /\nHot-Reload)"]
        POP["PopulatePlanetStructures\n(Salted Grid + River Channel\nSampleWorldSurface)"]
        BEARD["Beardifier Pads &\nSpline Abutments\n(3D KD-Tree)"]
        LOC["StructureLocator\n(/locate #tag search)"]
        RULES --> POP --> BEARD
        POP --> LOC
    end

    subgraph GEO["2. Godot 3D Assembly"]
        KIT["ArchKitBuilder\n(12 Modular 1890s Kits +\nOptional .glb Overrides)"]
        TPL["ArchTemplateBuilder\n(Tier-A Templates +\n5 Cutaway Layers + Hinged Doors)"]
        SPL["SplineStructureBuilder\n(Tier-B Curved Splines:\nstepped / bridged / conforming)"]
        PAL["BuildingMaterialLibrary\n(4 Regional 1890s Palettes)"]
        PAL --> KIT --> TPL
        PAL --> SPL
    end

    subgraph SIM["3. Unified Interaction & AI"]
        IC["InteractableComponent\n(Common Base Class)"]
        ENT["InteractableEntity\n(Multi-Component Union)"]
        WZ["ExclusiveWorkZone\n(Player + AI Mutex)"]
        NAV["TownNavGrid AStar3D\n(Door Lock Blocking)"]
        PIE["InteractionPieMenu\n(Sims-4 Radial Wheel)"]
        IC --> ENT
        WZ --> IC
        ENT --> PIE
        ENT --> NAV
    end

    BEARD -->|"query_structures_in_region"| TPL
    BEARD -->|"query_structures_in_region"| SPL
    TPL --> ENT
```

## 2. Era Lock, Tagging & Regional Palettes

- **Primary Era Aesthetic**: Late 19th Century (**1880s–1914 Belle Époque & Scientific Expedition**) — limestone stucco, red brick quoins, wrought-iron Juliet balconies, mansard slate roofs, verdigris copper domes, brass scientific instruments, warm gas streetlamps, striped canvas awnings.
- **Ruins Rule**: Any pre-industrial ruin or weathered historic structure MUST be tagged `#ancient_ruin` in `structure_sets.json` so `/locate #ancient_ruin` and expedition filters stay strictly accurate.
- **4 Built-In Regional Palettes** (`BuildingMaterialLibrary.get_1890s_regional_palette()`):
  - `coastal_limestone` (Mediterranean/harbor limestone, terracotta tile, blue shutters)
  - `alpine_boreal` (granite plinth, timber half-framing, steep slate gable, snow cover)
  - `sandstone_oasis` (ochre sandstone, flat parapet with cedar vigas, striped desert awnings)
  - `bamboo_highland` (dark cedar stilt veranda, upturned hip roof, warm paper lanterns)
- When adding a new regional/civilization palette, register it in `Resolve1890sRegionPreset()` (`StructureSystem.cpp`), `BuildingMaterialLibrary`, and `StructureStudioLab.REGION_PRESETS` without altering existing preset IDs.

## 3. Declarative JSON Schemas & Beardifier Modes

1. **`game/config/worldgen/structure_sets.json`** (planetary placement rules):
   - Required fields: `id`, `name`, `name_zh`, `kind` (`"template"` | `"spline"` | `"ruin"`), `template_id`, `sim_tier` (`"SIM_TOWN_FINE"` | `"SIM_WILDERNESS_COARSE"`), `beardifier`, `footprint_half_w`, `footprint_half_d`, `blend_skirt_m`, `min_elev_m`, `max_elev_m`, `max_instances`, `min_spacing_play_m`, `tags`.
   - Optional filters: `require_river`, `require_coast`, `require_slope`, `allow_ocean`, `preferred_biomes`, `preferred_landforms`, `exclude_biomes`, `min_relief_1ring_m`, `max_relief_1ring_m`, `weight`, `salt`.
   - Spline extras: `spline_control_count`, `spline_span_m`, `deck_clearance_m`.
   - Hot-reload at runtime via `DeriviaEngine.reload_structure_rules(rules_json, true)`.

2. **Beardifier Mode Table**:

| Mode | Effect on Heightfield | Best Used For |
| :--- | :--- | :--- |
| `none` | No terrain modification | Lightweight floating/aerial markers |
| `bury` | Subterranean/cliffside anchor | Mine adits, caves, retaining anchors |
| `beard_thin` | Gentle flat pad + compact C1 Hermite skirt | Small towers, mills, observatories |
| `beard_box` | Full flat rounded-box pad + C1 Hermite skirt | Multi-story hotels, workshops, lodges |
| `spline_abutment` | Flattens ONLY endpoint abutments + clears corridor flora (never fills riverbeds!) | Curved viaducts, promenades, cliffside walkways |

3. **`game/config/worldgen/structure_templates_1890s.json`** (Tier-A templates):
   - Define `id`, `name`, `name_zh`, `footprint_m`, `stories`, `sim_tier`, `default_region`, `tags`, `rooms[]` (`id`, `name_zh`, `floor`, `bounds: [x0,z0,x1,z1]`), `smart_objects[]` (`id`, `room`, `pos: [x,y,z]`, `capacity`, `ads`).

4. **`game/config/worldgen/spline_structures_1890s.json`** (Tier-B curved splines):
   - Define `id`, `mode` (`"stepped"` | `"bridged"` | `"conforming"`), `bay_length_m`, `width_m`, `min_skirt_below_terrain_m`, optional `corner_tower_angle_deg`, `pavilion_interval_bays`, `lamp_interval_bays`, `deck_clear_above_water_m`.

## 4. Cutaway Layers, Hinged Doors & Unified Interactions

- **5 Cutaway Layers** (`ArchTemplateBuilder.apply_cutaway_mode(root, mode)`):
  - `PlinthAndFloors` (always visible; deep skirt `>= 2.5 m` below `y = 0`!)
  - `LowerWalls` (rear/side U-walls, always visible)
  - `FrontLowerWalls` (hidden in Mode 2 `Walls Down`)
  - `InteriorFurnishings` (1F furniture only, always visible)
  - `UpperWalls` (2F walls, 2F floor deck, AND **2F furniture** — never place 2F beds/desks in `InteriorFurnishings`!)
  - `RoofAssembly` (visible only in Mode 0 `Full`)
  - `Doors` (real hinged `LeftLeafPivot` / `RightLeafPivot` mounted via `ArchTemplateBuilder.mount_hinged_door`, visible across cutaway modes; pass `{"omit_door_leaf": true}` to `kit_portal_brick_fanlight` and `omit_door_leaf = true` to `emit_door_wall` so static slabs never overlap live leaves!)
  - `WorkZoneMarkers`: tag each `WZ_*` child with `floor_idx` so Mode 2 automatically sets `cutaway_hidden = true` on `floor_idx >= 1`.
- **Unified Interaction Contract**:
  - Every door, workstation, need provider, container, NPC, and inspectable prop composes subclasses of `InteractableComponent` inside an `InteractableEntity` (`InteractableFactory`).
  - Exclusive workstations (`capacity = 1`) MUST attach an `ExclusiveWorkZone` enforcing mutual exclusion across BOTH NPC Utility AI and `InteractionPieMenu`. Non-exclusive components (`ContainerStorageComponent`, `InspectableComponent`) remain enabled even while occupied.
  - Register live `InteractableEntity` references in `WorldECS` via `"entity_ref"` (stored in `_entity_refs`, never deep-copied inside `_meta`).

## 5. Curve & Slope Adaptation Standards

- **Vertical-Up Frenet Frame**: All spline archetypes keep posts, balustrades, and lamp masts strictly plumb vertical (`up = Vector3.UP`), never tilting into slopes.
- **Fast River Channel Detection**: In C++ `StructureSystem`, search river channels using `SampleWorldSurface()` (`~0.03 ms/call`), reserving `SampleAuthoritativeSurface()` for a single mid-span confirmation so worldgen stays fast.
- **Pier Embedding & Smooth Decks**: Embed every spline pier at least `min_skirt_below_terrain_m` (`2.5–3.5 m`) below local terrain so steep slopes (`0–32°`) never reveal floating pier bottoms. Use continuous curved `deck_ribbon` + smooth iron handrails on bridges/viaducts (`grade <= 0.18`).

## 6. Interactive Tuning & Mandatory Verification Checklist

1. **Interactive Authoring in Structure Studio Lab** (`WorldGenLab -> Mode 7 结构工坊`):
   - **套件 (ArchKit)**: Verify silhouette vs 1.8 m scale ref, regional palettes, dusk glow, snow cover, and `omit_door_leaf`.
   - **模板 (Templates)**: Audit cutaway 0/1/2, hinged door open/close/lock, `ExclusiveWorkZone` + `InteractionPieMenu`, live `SIM_TOWN_FINE` AI, and tilted slope Beardifier corner gaps (`worst_corner_gap_m < 0.05 m`).
   - **样条 (Splines)**: Test `s_curve`, `arc`, `sharp_bend`, `closed_ring` across `river_valley`, `steep_slope`, `rolling_hills`, and `cliff_face` (`zero_floating_piers == true`).
   - **分布 (Dist)**: Edit `structure_sets.json`, click **应用到星球** for instant C++ hot-reload, test `/locate #tag`, then click **保存 JSON**.

2. **Before Committing**:
   - **C++**: `clang-format --style=file --dry-run --Werror` across `DeriviaCore`, `Tests`, `DeriviaApps`; build `GeoTests` and run `ctest --test-dir D:\CProject\Derivia\build\world --output-on-failure` (100% pass).
   - **GDExtension**: Rebuild via `powershell -ExecutionPolicy Bypass -File "D:\CProject\TheUnchartedEarth\tools\build_native.ps1"`.
   - **Godot Headless Tests**: Run `test_phase4_structure_lab.gd`, `test_phase4_interaction_pie_doors.gd`, `test_lab_context_reset.gd`, `test_phase3_sim_and_viaduct.gd`, `test_phase2_structure_system.gd`, `test_phase1_arch_structures.gd`, `test_settlement_wfc.gd`, `test_npc_needs_nav.gd` (0 failures, 0 script errors).
   - **Visual Audit & Package**: Inspect live RTX 4070 renders for zero floating corners/piers, zero z-fighting, clean Chinese UI typography, and run `powershell -ExecutionPolicy Bypass -File "D:\CProject\TheUnchartedEarth\tools\package_client.ps1" -PackOnly` (`PACK_EXIT=0`).
