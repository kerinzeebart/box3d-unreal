# Box3D Plugin — Current Limitations & Known Issues

Last verified against commit 1cf824c (2026-07-17).

> **Naming note:** the product name is under review and not final. The plugin
> folder is `Plugins/Box3D`, the `.uplugin` FriendlyName currently reads
> "Pharaon Physics", and the README quickstart uses "Box3D-UMCP". This document
> refers to "the Box3D plugin" after the plugin folder name throughout.

Written for the working in-house build (UE 5.8, macOS). Ordered roughly by how
likely they are to affect you. Nothing here is hidden — if a section says "not
implemented," it means the code isn't there yet, not that it's undocumented.

## Platforms

- **macOS only, in practice.** The plugin is built and verified on macOS with a
  universal (arm64 + x86_64) double-precision static lib.
- **Windows (Win64): DLL export path implemented, binary not yet built or
  validated.** The original blocker — the design linked the Box3D static lib into
  the `Box3DRuntime` module only and re-exported its `b3*` symbols via default
  visibility, which works for Mac/Linux dylibs but **not** for Windows DLLs
  (modular editor builds) — is now resolved in-tree by building Box3D as a DLL:
    - `Box3DLibrary.Build.cs` has a Win64 branch that links `box3d.lib` as an
      **import** lib, defines `BOX3D_DLL` (so the headers use
      `__declspec(dllimport)`), delay-loads `box3d.dll`, and stages it next to the
      plugin binaries via `RuntimeDependencies`.
    - `Box3DRuntime.Build.cs` makes `Box3DLibrary` a **public** dependency on
      Win64, so the import lib and `BOX3D_DLL` define propagate to the sibling
      modules (they all bind to the one `box3d.dll` — a single copy of Box3D's
      global state).
    - `Box3DRuntimeModule::StartupModule` explicitly loads `box3d.dll` from the
      plugin's `Binaries/Win64` under `PLATFORM_WINDOWS` (the Windows loader
      searches next to the executable, not next to a plugin module).
  **What remains:** the Win64 `box3d.dll` / `box3d.lib` have not been built on
  this machine and no Windows editor build has been run, so the path is
  **unvalidated pending validation on a Windows machine.**
- **Linux** has a lib slot in `Box3DLibrary.Build.cs` but no lib is built or
  verified.
- The library is only linked on Win64/Mac/Linux. The `.uplugin` now declares a
  `SupportedTargetPlatforms` allowlist (`Win64`, `Mac`, `Linux`), so other
  platforms (iOS/Android/console) are excluded up front rather than failing at
  link with undefined `b3*` symbols.

## Blueprint API — partial

Runtime physics **is** now exposed to Blueprint (see
[Usage → Blueprint surface](Usage.md#blueprint--scripting-surface)): impulses,
force, **torque, angular impulse**, linear/angular velocity get-set, sleep
control, mass, a `LineTraceSingle` ray cast returning `FBox3DHitResult`,
per-body **contact-begin / contact-end** delegates, a per-body **hit** delegate
(`OnBox3DHit`, above-threshold collision impacts, with `SetHitEventsEnabled`
to toggle live), and runtime joint **`AttachTo` / `Detach`**. Still missing:

- **Sensor events** in Blueprint — only the native C++ `OnSensorEvents` delegate
  exists (contact and hit events are exposed).
- Component authoring properties are still `BlueprintReadOnly` (set in the
  Details panel, not writable from graphs at runtime).
- No overlap/sweep queries (only single-line ray casts). Joints are **authored**
  as components, not graph nodes — but a joint can be attached/released at
  runtime via `AttachTo`/`Detach`, and the revolute joint's current angle is
  readable from Blueprint via `GetCurrentAngleDegrees` (see [Joints](#joints)).

## Joints

The Box3D C library has 7 joint types. **Two are exposed so far** on a reusable
`UBox3DJointComponent` base (see [Usage → Joints](Usage.md#joints)):

- `UBox3DRevoluteJointComponent` (hinge) — angle limits are done
  (`bEnableLimit` + Lower/Upper, with the handedness-of-angle sign verified by
  a functional test), and its current hinge angle is readable from Blueprint
  via the `BlueprintCallable` `GetCurrentAngleDegrees`.
- `UBox3DDistanceJointComponent` — rigid rod, soft spring
  (hertz + damping ratio), min/max length limit, and a **motor** (powered
  winch: motor speed + max force).

Still to do:

- **Revolute motor** — a drive motor (speed + max torque) for the hinge is
  still to add (its speed sign needs the same handedness care as the limits).
  The distance joint already has its motor.
- **The other five types** — prismatic, spherical, weld, wheel, motor — each a
  small subclass of the same base, following the existing pattern.
- **World anchor** — pin-to-world is done by connecting to a Static body; there
  is no implicit world-anchor shortcut yet.

## Authoring / shapes

- **Auto-shape derives from authored simple collision, with two fallbacks.**
  When a `Box3DBodyComponent` has no explicit Box3D shape children:
    - If the driven component is a primitive with **authored simple collision**
      (`UBodySetup`), Box3D shapes are derived from it in deterministic
      sphere → box → capsule → convex order. Query-only elements are excluded;
      unsupported element types (tapered capsules, level sets, skinned
      geometry, triangle meshes) are skipped with a warning — only sphere, box,
      capsule, and convex are auto-derived.
    - A static mesh with **no simple collision at all** falls back to a **box
      hull from the mesh's local bounds**.
    - If the driven component is not a primitive (the `ABox3DBodyActor`
      pattern: body-component root + visual-only child mesh), auto-shape falls
      back to the **first child `UStaticMeshComponent`** (breadth-first) and
      derives from that. v1 caveat: the child is assumed to sit at the body's
      origin (identity relative transform) — the same offset limitation as
      explicit shape children below.
  There is still **no per-poly/triangle-mesh, terrain, or skeletal**
  auto-derivation; a concave mesh without authored simple collision gets a box
  approximation of its bounds.
- A **dynamic body with no shapes and no auto-shape source** (no authored
  collision and no mesh anywhere to derive from) gets Box3D's default unit mass
  and **no collision**; a warning is logged. It will fall through everything.
- **Explicit shape-child offset caveat (v1):** an explicit shape child computes
  its local offset relative to the **body component**, not the driven root. When
  the body drives the owner's root, keep the body component at the root origin or
  shape offsets are biased. The auto-shape path is unaffected.
- `ABox3DBodyActor` now ships with a **default engine cube mesh**
  (`/Engine/BasicShapes/Cube.Cube`), so a freshly placed body actor is visible
  and simulates immediately; swapping the mesh re-derives collision via the
  child-mesh auto-shape. The visual mesh is still **not** auto-sized to match
  **explicit** shape children — with explicit shapes you size the mesh yourself.

## Simulation model

- **One world per UWorld, game/PIE/Simulate only.** There is no Box3D simulation
  in a non-playing editor world; a `Box3DBodyComponent` does nothing until you
  press Simulate/Play. (Up to 128 independent Box3D worlds are supported by the
  library.)
- **Fixed 60 Hz step (default)**, read once at world creation from `box3d.Hz`.
  Simulation Hz, substeps, workers, gravity policy, hit-event threshold, debug
  draw, and the smoke test are also editable in **Project Settings → Plugins →
  Box3D-UMCP** (CVar-backed). Changing the step-rate values mid-session has no
  effect until the next world is created (restart Play/Simulate); debug draw is
  read live.
- **Instanced bodies do not interpolate** — they snap to the latest fixed-step
  pose each frame. Per-body `Box3DBodyComponent`s do interpolate.
- Editor gizmo write-back during Simulate **teleports** the body and **zeroes its
  velocities** — it is a reposition, not a throw.

## Recording

- **Take Recorder is tier 1 only:** it records `ABox3DBodyActor` instances as
  actor sources. **Instanced-mode bodies cannot be recorded** — the demo must set
  `bUseActorBodies = true`, which caps practical body counts at the low hundreds.
- The **offline `.b3rec` → Level Sequence importer (tiers 2–3) is not
  implemented.** The native Box3D deterministic recording/replay APIs
  (`b3World_StartRecording`, `.b3rec` files, `b3RecPlayer`) exist in the library
  but are not wired into an Unreal import path.
- The auto-record path now **sets the take frame rate to 60 fps** (matching the
  fixed simulation step, so keys land on simulation frames) instead of the
  Take Recorder default of 24 fps.

## Demos

- **Four** upstream sample scenes are ported (box stack, falling boxes, large
  pyramid, dominoes) out of the ~150 upstream samples. There is **no in-editor
  demo picker/registry** — you place a demo actor by class.
- Ported demos are the **mirror image** of the upstream sample (Y is mirrored);
  irrelevant for these symmetric scenes but worth knowing if you compare
  side-by-side with the Box3D samples app.
- Separately from the sample ports, the `Box3DDemos` module also contains the
  **Pharaon boat tech demo** (ship pawns, cannon combat, hull damage) built on
  the `Box3DWater` module (buoyancy/flooding); it is demo content, not part of
  the core runtime API.

## Resolved notes

- **Body-count "anomaly" — resolved, not a bug.** A long interactive Simulate
  session once showed 56 `Box3DBodyActor` instances for a `BoxCount = 20` stack.
  Root cause: `ShootProjectile` (Shift+LMB) spawns one `Box3DBodyActor` per shot,
  so an interactive session accumulates projectile actors on top of the demo's
  bodies; one stray actor far from the stack was a fired projectile at rest. The
  saved map is clean (one demo actor, zero persisted body actors) and
  `BuildScene()` spawns exactly `BoxCount`. **Takeaway:** the live actor count in
  an interactive session = demo bodies + projectiles you fired; it is not a
  leak.
- **Misleading "0 bodies" log — fixed.** The demo build previously printed the
  instanced-mesh count regardless of mode, showing `"built demo scene with 0
  bodies"` in actor mode; it now reports the correct count and the active mode.

## Not started (from the implementation plan)

- Phase 2 remaining sample ports and a demo registry/picker.
- Phase 3 tiers 2–3 (custom `UTakeRecorderSource` for instanced bodies; `.b3rec`
  importer).
- Phase 4 polish. Windows support is **in progress** — the DLL export path is
  implemented but not yet built/validated on Windows (see [Platforms](#platforms)).
- Marketplace/Fab readiness — mostly done: per-file copyright headers, bundled
  `LICENSE`, `Docs/ThirdPartyNotices.md`, and `.uplugin` metadata
  (`EngineVersion`, `SupportedTargetPlatforms`, `CreatedBy`, `DocsURL`,
  `VersionName` 0.2.0) are in place. Still missing: a plugin icon
  (`Resources/Icon128.png` — no `Resources/` directory exists), and the final
  product-name decision (see the naming note at the top).
