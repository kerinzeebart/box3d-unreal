# Box3D for Unreal — Current Limitations & Known Issues

Written for the working in-house build (UE 5.8, macOS). Ordered roughly by how
likely they are to affect you. Nothing here is hidden — if a section says "not
implemented," it means the code isn't there yet, not that it's undocumented.

## Platforms

- **macOS only, in practice.** The plugin is built and verified on macOS with a
  universal (arm64 + x86_64) double-precision static lib.
- **Windows (Win64) is not usable for the editor build.** Two blockers: (1) the
  Win64 static lib has not been built here, and (2) the design links the Box3D
  static lib into the `Box3DRuntime` module only and re-exports its `b3*` symbols
  via default visibility — this works for Mac/Linux dylibs but **not** for
  Windows DLLs (modular editor builds). Solving it requires building Box3D as a
  DLL with `dllexport`. Monolithic (packaged-game) Windows builds may work before
  that; the editor build is the case that breaks.
- **Linux** has a lib slot in `Box3DLibrary.Build.cs` but no lib is built or
  verified.
- The library is only linked on Win64/Mac/Linux; packaging for iOS/Android/console
  fails at link with undefined `b3*` symbols. There is no `SupportedTargetPlatforms`
  allowlist in the `.uplugin` yet.

## Blueprint API is minimal

- Exactly **one** `BlueprintCallable` runtime function exists
  (`UBox3DInstancedBodiesComponent::AddBox3DInstance`).
- Component properties are `BlueprintReadOnly` — editable in the Details panel,
  not writable from a graph at runtime.
- **No Blueprint nodes for:** applying impulses/forces, setting/getting
  velocities, raycasts/overlap queries, or reading contact/sensor events (those
  are native C++ delegates only), and no interaction (shoot/grab) nodes.
- Consequence: meaningful runtime gameplay logic currently requires C++ that calls
  the Box3D C API through the exposed handles.

## No joints exposed

The Box3D C library has 7 joint types. **None are exposed** as components or
Blueprint types. The only joint the plugin creates internally is the motor joint
used by the Ctrl+LMB grab interaction. Ragdolls, hinges, springs, etc. are not
authorable yet.

## Authoring / shapes

- **Auto-shape is box-only.** When you add a `Box3DBodyComponent` with no shape
  children, a collision shape is auto-derived only if the driven component is a
  `UStaticMeshComponent`, and only as a **box hull from the mesh's local bounds**.
  There is no convex-hull, per-poly, sphere, or capsule auto-derivation. A concave
  or round mesh gets a box approximation.
- A **dynamic body with no shapes and no auto-shape** (e.g. a body component on a
  non-mesh component) gets Box3D's default unit mass and **no collision**; a
  warning is logged. It will fall through everything.
- **Explicit shape-child offset caveat (v1):** an explicit shape child computes
  its local offset relative to the **body component**, not the driven root. When
  the body drives the owner's root, keep the body component at the root origin or
  shape offsets are biased. The auto-shape path is unaffected.
- The visual mesh on `ABox3DBodyActor` is **not** auto-sized to the collision
  shapes — you size the mesh yourself.

## Simulation model

- **One world per UWorld, game/PIE/Simulate only.** There is no Box3D simulation
  in a non-playing editor world; a `Box3DBodyComponent` does nothing until you
  press Simulate/Play. (Up to 128 independent Box3D worlds are supported by the
  library.)
- **Fixed 60 Hz step**, read once at world creation from `box3d.Hz`. Changing the
  CVar mid-session has no effect until the next world is created.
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
- Recorded takes have used a 24 fps display rate; 60 fps (so keys land on
  simulation frames) is desired but not enforced.

## Demos

- **Four** scenes are ported (box stack, falling boxes, large pyramid, dominoes)
  out of the ~150 upstream samples. There is **no in-editor demo picker/registry**
  — you place a demo actor by class.
- Ported demos are the **mirror image** of the upstream sample (Y is mirrored);
  irrelevant for these symmetric scenes but worth knowing if you compare
  side-by-side with the Box3D samples app.

## Open issue to investigate

- **Body-count reporting anomaly.** In one Simulate session a `Box3DBoxStackDemo`
  set to `BoxCount = 20` showed **56** `Box3DBodyActor` instances in the PIE
  world, one of them far outside the stack. `BuildScene()` only loops `BoxCount`,
  so this is unexplained by the demo source and may be stale/duplicate actors from
  a long-running editor session rather than a plugin bug — **not yet root-caused.**
  If you see body counts that don't match a demo's parameter, suspect leftover
  actors in the saved map first.
- *(Fixed)* The demo build previously logged a misleading `"built demo scene with
  0 bodies"` in actor-body mode because it printed the instanced-mesh count
  regardless of mode; it now reports the correct count and the active mode.

## Not started (from the implementation plan)

- Phase 2 remaining sample ports and a demo registry/picker.
- Phase 3 tiers 2–3 (custom `UTakeRecorderSource` for instanced bodies; `.b3rec`
  importer).
- Phase 4 polish and Windows support.
- Marketplace/FAB readiness (copyright headers, icon, `.uplugin` metadata,
  bundled LICENSE, third-party declaration) — this build targets in-house use.
