# Box3D for Unreal Engine 5.8

A plugin that runs the [Box3D](https://github.com/erincatto/box3d) rigid-body
physics engine (MIT, © Erin Catto) as the simulation backend for Unreal actors,
with the Unreal Editor as the authoring frontend. Box3D drives the transforms of
your actors; Chaos is not involved.

> **Status: working in-house tool (beta), macOS.** The physics backend and the
> editor authoring flow are verified end-to-end in UE 5.8 on macOS. It is **not**
> a marketplace release — see [Docs/Limitations.md](Docs/Limitations.md) for what
> is and isn't done (Windows lib, Blueprint API breadth, joints, etc.).

## What you get

- **Add-a-component-and-go authoring.** Drop a `Box3DBodyComponent` onto any
  actor that has a Static Mesh and press *Simulate* — a collision box is
  auto-derived from the mesh bounds and Box3D takes over the actor. No manual
  shape setup required. ([verified](Docs/Usage.md#quick-start))
- **A fixed-timestep world per level** (`UBox3DWorldSubsystem`, 60 Hz, runs in
  PIE / Simulate-In-Editor), tunable via `box3d.*` console variables.
- **Body, shape, and instanced-bodies components** for hand-authored or
  high-body-count scenes.
- **Four ported demo scenes** (box stack, falling boxes, large pyramid,
  dominoes) with in-viewport preview before Simulate.
- **In-Simulate interaction:** Shift+LMB shoots a projectile, Ctrl+LMB grabs and
  drags a body.
- **Take Recorder capture** of a running simulation into a Level Sequence (tier 1).

## Requirements

- Unreal Engine **5.8** (installed at `/Users/Shared/Epic Games/UE_5.8` on this
  machine).
- macOS (Apple Silicon or Intel — the shipped static lib is universal). Windows
  and Linux are **not** currently supported for the editor build; see
  [Limitations](Docs/Limitations.md#platforms).
- The Box3D static library is built with **double precision** to match UE5 Large
  World Coordinates. A link guard turns a precision mismatch into a link error.

## Install / deploy

The plugin source lives at `repo/unreal/HostProject/Plugins/Box3D`. The native
static library (`Source/Box3DLibrary/lib/Mac/libbox3d.a`) is a build artifact and
is **not** in git — build it once, then deploy into your project.

```sh
# 1. Build the double-precision native lib (universal on Mac):
cd repo
UE_LIB_ARCHS="arm64;x86_64" scripts/build_ue_lib.sh

# 2a. To work in the bundled HostProject, just open it in UE 5.8. Or:
# 2b. Deploy into the UMCP test project as "BOX3D-UMCP" and build it
#     (the editor MUST be closed during deploy — see Usage doc):
scripts/deploy_umcp.sh
```

To add the plugin to your own project: copy the `Box3D` folder into your
project's `Plugins/`, ensure `libbox3d.a` is present under `Source/Box3DLibrary/lib/Mac/`,
enable the plugin, and rebuild the editor target.

## Documentation

- **[Docs/Usage.md](Docs/Usage.md)** — how to use it: the authoring workflow,
  every component and its properties, console variables, the demo scenes, the
  Take Recorder flow, coordinate conventions, and the Blueprint surface.
- **[Docs/Limitations.md](Docs/Limitations.md)** — current limitations and known
  issues, stated honestly.

## Licensing / attribution

Box3D is MIT-licensed, © Erin Catto. This plugin is an **unofficial** integration
that wraps a prebuilt Box3D static library and adds Unreal-side code. It is not
affiliated with or endorsed by the Box3D author. The Box3D headers under
`Source/Box3DLibrary/include/box3d/` are unmodified upstream code.
