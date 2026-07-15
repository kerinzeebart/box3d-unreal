# Changelog

All notable changes to the Box3D plugin. This project uses Box3D (MIT, © Erin
Catto) as its simulation backend; see [README](../README.md) for attribution.

## 0.2.0 — beta (in development)

Marketplace-readiness pass plus runtime ownership-safety updates.

- **Collision authoring:** a body without explicit Box3D shape children now
  derives physics-enabled `UBodySetup` simple collision in deterministic
  sphere → box → capsule → convex order. Query-only elements are excluded and
  non-mass-contributing elements retain collision with zero Box3D density. A
  bounds box remains only the fallback for a static mesh with no simple
  collision. Tapered capsules, level sets, skinned geometry, triangle meshes,
  terrain, and skeletal cooking remain unsupported automatic paths. Automation
  covers scaled and rotated primitive/convex mapping in
  `Box3D.Parity.AutoShapeFromSimpleCollision`.
- **Runtime safety:** explicit Box/Sphere/Capsule shape components now retain
  their native IDs, honor local offset/rotation, and destroy native shapes on
  unregister. Box3D takes exclusive transform ownership by disabling active
  Chaos simulation on the driven primitive while preserving UE collision and
  overlap configuration. Added Automation coverage for both behaviors.
- **Conversion:** `Box3DMath` now names every scalar/vector contract used at
  Box3D API boundaries: length/extent, velocity, force, linear impulse, torque,
  and acceleration, in addition to contact-hit speed. Shape/joint/demos and
  water paths no longer apply ad-hoc length factors at native calls; known-value
  tests cover extent (no Y mirror), force, torque, and scalar lengths.
- **World lifecycle:** creation and teardown now assert that this subsystem
  changes Box3D's native world count by exactly one. Teardown diagnostics log
  the native body/shape/joint counters before `b3DestroyWorld`, while
  `Box3D.World.MultiWorldIsolation` verifies independent worlds, their bodies,
  and full count recovery after both are destroyed. `Box3D.World.PIERecreateLifecycle`
  additionally exercises two transient PIE start → tick → stop cycles, checking
  that each old native handle is invalidated and the native-world count returns
  to baseline before the next cycle.
- **Tick contract:** simulation now runs through a dedicated game-thread
  `FTickFunction` pinned to `TG_PrePhysics` (and unable to defer past it), not
  the unordered tickable-subsystem slot. C++ producers and consumers can add
  explicit prerequisites through `GetPrePhysicsTickFunction`; Automation proves
  a real world tick executes the solver once after an explicit producer.
- **Configuration:** added **Project Settings → Plugins → Box3D-UMCP** for
  fixed Hz, substeps, workers, gravity policy, hit-event threshold, debug draw,
  and the development smoke test. World-creation settings retain the existing
  `box3d.*` CVar contract; an optional fixed UE-space gravity vector is covered
  by Automation along with the CVar bindings.
- **Native ABI:** the macOS/Linux native build now pins static linkage and
  enabled SIMD instead of inheriting stale CMake-cache values. It generates a
  packaged `BuildProvenance.txt` with source revision, CMake options, compiler,
  and SHA-256 hashes for the archive and copied headers.
- **Product docs:** added a plugin quickstart under `README.md` using the
  production name **Box3D-UMCP**. `Pharaon Physics` is documented as the boat
  tech demo, not the plugin or public API name.

- **Docs restructure:** developer/build workflow moved out of the README into a
  dedicated `Docs/Building.md`; README install flow rewritten for a Fab buyer
  (enable plugin → restart). Added this `Docs/Changelog.md`.
- **Tests:** 7 new automation tests covering previously shipped-but-untested
  surface (body sleep/wake, contact-end delegate, sensor overlap, force
  accelerates, multi-world isolation, contact-end on destroy during contact,
  auto-shape from non-cube meshes).
- **Plugin metadata:** `Box3D.uplugin` gains marketplace fields —
  `EngineVersion` 5.8.0, `SupportedTargetPlatforms` (Win64/Mac/Linux),
  `CreatedBy` kerinzeebart, `DocsURL`; version bumped to 0.2.0.
- **Licensing:** per-file copyright headers across all seller-authored source;
  bundled `LICENSE` (plugin MIT grant + upstream Box3D MIT, © Erin Catto) and
  `Docs/ThirdPartyNotices.md`.

## 0.1.0 — beta (in development)

First working build: Box3D drives Unreal actor transforms end-to-end, verified in
UE 5.8 on macOS. Reconstructed from the plugin's development history.

### Core simulation

- `UBox3DWorldSubsystem`: one Box3D world per game/PIE/Simulate world, stepped on a
  fixed 60 Hz timestep with an accumulator, event polling after each step, and
  render interpolation between fixed-step poses. Tunable via `box3d.*` console
  variables (`Hz`, `SubSteps`, `Workers`, `DebugDraw`, `SmokeTest`).
- `Box3DMath.h`: the single unit/handedness conversion layer between UE
  (cm, Z-up, left-handed) and Box3D (m, right-handed), with automation tests
  including functional handedness checks.
- Body and shape components: `UBox3DBodyComponent` plus box / sphere / capsule
  shape components, and the `ABox3DBodyActor` convenience actor.
- `UBox3DInstancedBodiesComponent` for high-body-count scenes (one instanced-mesh
  instance per body, batched move-event sync).
- Debug draw of joints, shape bounds, and contacts.
- Auto-promotion of a driven component to *Movable* mobility for non-static bodies.

### Authoring parity (Simulate-in-Editor)

- Add a `Box3DBodyComponent` to a mesh actor and press Simulate — a box collision
  shape is auto-derived from the mesh bounds; no manual shape setup required.
- Editor gizmo write-back during Simulate (teleport + zero velocities).
- In-Simulate interaction: Shift+LMB shoots a projectile, Ctrl+LMB grabs and drags
  a body.
- Visual-only preview of demo scenes before Simulate.

### Blueprint / scripting surface

- Runtime physics on `UBox3DBodyComponent`: impulses, force, torque, angular
  impulse, linear/angular velocity get/set, sleep control, and mass.
- Per-body contact-begin / contact-end delegates.
- `LineTraceSingle` ray cast on the world subsystem returning `FBox3DHitResult`.

### Joints

- `UBox3DJointComponent` base + `UBox3DRevoluteJointComponent` (hinge).
- Revolute angle limits (`bEnableLimit`, `LowerAngle`/`UpperAngle` in degrees) with
  the handedness-of-angle sign verified by a functional test.
- `GetCurrentAngleDegrees` (`BlueprintCallable`) reads the live hinge angle.

### Demos

- Four ported sample scenes: box stack, falling boxes, large pyramid, dominoes,
  each with a tunable parameter and a ground slab.

### Recording

- Take Recorder tier-1 auto-recording of `ABox3DBodyActor` instances into a Level
  Sequence (`bUseActorBodies` + `bAutoRecordTake`).

### Platform / build

- Four-module plugin (`Box3DLibrary` / `Box3DRuntime` / `Box3DDemos` /
  `Box3DEditor`) with `build_ue_lib.{sh,bat}` scripts building the required
  double-precision native library.
- Fix: exactly one copy of Box3D's global state across modules (Mac/Linux link the
  static lib privately into `Box3DRuntime` and re-export `b3*`).
- Win64 DLL export path drafted (`box3d.dll` + import lib, `BOX3D_DLL`, delay-load,
  explicit `StartupModule` load) so modular/editor builds resolve `b3*` — not yet
  built or validated on Windows.
- `Config/FilterPlugin.ini`, explicit includes for standalone game-target builds,
  and the `Takes` plugin dependency declared in `Box3D.uplugin`.

### Docs & QA

- Usage and Limitations documentation.
- Live-simulation eval suite; move-event dispatch guarded against mid-dispatch body
  destruction.
- Fixes: misleading demo body-count log, and the `box3d.Workers` CVar help text.
