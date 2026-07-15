# Box3D-UMCP

Box3D-UMCP is a UE 5.8 bolt-on rigid-body solver built with Erin Catto's [Box3D](https://github.com/erincatto/box3d). It complements Unreal's Chaos physics; it does not replace it.

`Box3D-UMCP` is the production plugin name. **Pharaon Physics** is the boat tech demo supplied by `Box3DDemos` and is not the runtime API or plugin identity.

## Requirements

- Unreal Engine 5.8.
- A prebuilt Box3D native artifact that matches `BOX3D_DOUBLE_PRECISION=ON`.
- macOS is the validated development platform. Win64 and Linux build paths exist but require platform CI validation before release claims.

## Install

For a packaged build, copy the `Box3D` plugin directory into your project's `Plugins/` directory, enable it in **Edit → Plugins**, and restart the editor.

For source builds, build the C17 Box3D library first, then the editor target:

```sh
cd repo
scripts/build_ue_lib.sh
"/Users/Shared/Epic Games/UE_5.8/Engine/Build/BatchFiles/Mac/Build.sh" \
  HostProjectEditor Mac Development \
  -project="$(pwd)/unreal/HostProject/HostProject.uproject"
```

See [Docs/Building.md](Docs/Building.md) for platform details and deployment into an existing project.

## Quick start

1. Add a `Box3D Body Component` to a mesh actor.
2. Set the body type to **Dynamic** and start PIE or Simulate.
3. With no explicit shapes, Box3D-UMCP derives ordered sphere, box, capsule, and convex shapes from physics-enabled `UBodySetup` simple collision.
4. For compound collision, attach Box, Sphere, or Capsule Box3D shape components under the body component.

Explicit Box3D shape children take priority. A static mesh that has no simple
collision uses a bounds-box fallback.

Box3D-UMCP promotes a dynamic driven component to `Movable` and disables active **Chaos Simulate Physics** on that primitive, so exactly one solver owns transform motion. UE collision and overlap configuration remains available to gameplay.

## Features

- One fixed-step Box3D world per supported game/PIE world.
- Central UE cm / Box3D m and handedness conversion, double-precision world positions, move-event synchronization, and render interpolation.
- Box, sphere, and capsule components; simple-collision auto shapes (sphere, box, capsule, convex); instanced bodies for large scenes.
- Contact, sensor, hit, raycast, force/impulse, sleep, and joint runtime APIs.
- Simulate interaction: Shift+LMB shoots and Ctrl+LMB drags Box3D bodies.
- Tier-1 Take Recorder workflow and Box3DDemos, including the Pharaon boat tech demo.

## Configuration and debugging

Configure the solver under **Project Settings → Plugins → Box3D-UMCP**. Fixed
Hz, substeps, workers, gravity policy, and hit-event threshold are sampled when
a game/PIE world is created, so restart Play or Simulate after changing them.
Debug draw is live. The same controls remain available as `box3d.*` console
variables for automation and command-line workflows. Use debug draw to confirm
Box3D is simulating an actor.

## Caveats

- This is a bolt-on solver: Box3D and Chaos bodies do not collide with one another.
- Auto collision maps physics-enabled `UBodySetup` spheres, boxes, capsules, and convex hulls in stable asset order. Query-only elements are skipped, and non-mass-contributing elements remain colliders without affecting mass. Tapered capsules, level sets, triangle meshes, terrain, skeletal meshes, and collision cooking are not production-ready paths yet.
- Explicit child shape offsets are relative to the body component. When root-driving a mesh actor, keep the body component at identity relative transform.
- Debug draw of large static geometry is intentionally a development tool, not a production renderer.
- Deterministic replay requires stable call order, fixed settings, and platform FP policy; see [Docs/Determinism.md](Docs/Determinism.md).

## Validation

The current development workflow builds the editor and runs:

```sh
"/Users/Shared/Epic Games/UE_5.8/Engine/Binaries/Mac/UnrealEditor-Cmd" \
  "$(pwd)/unreal/HostProject/HostProject.uproject" \
  -ExecCmds="Automation RunTests Box3D; Quit" \
  -unattended -nullrhi -nosplash -stdout -FullStdOutLogOutput
```

See [Docs/Limitations.md](Docs/Limitations.md), [Docs/Changelog.md](Docs/Changelog.md), and [Docs/ThirdPartyNotices.md](Docs/ThirdPartyNotices.md) before shipping.

## Licensing

Box3D is MIT-licensed, © Erin Catto. Box3D-UMCP is an unofficial integration and is not affiliated with or endorsed by Erin Catto or the Box3D project. The bundled upstream headers remain unmodified; see [Docs/ThirdPartyNotices.md](Docs/ThirdPartyNotices.md) and the plugin `LICENSE` for redistribution terms.
