# Box3D for Unreal Engine 5.8

A plugin that runs the [Box3D](https://github.com/erincatto/box3d) rigid-body
physics engine (MIT, © Erin Catto) as the simulation backend for Unreal actors,
with the Unreal Editor as the authoring frontend. Box3D drives the transforms of
your actors; Chaos is not involved.

> **Status: beta, UE 5.8.** The physics backend and the editor authoring flow are
> verified end-to-end on macOS. The Windows (Win64) DLL path is implemented but
> not yet validated on a Windows machine. See
> [Docs/Limitations.md](Docs/Limitations.md) for exactly what is and isn't done
> (platforms, Blueprint API breadth, joints).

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

- Unreal Engine **5.8**.
- **macOS** (Apple Silicon or Intel — the bundled static lib is universal) is the
  validated platform. **Windows (Win64)** has an implemented DLL path that is not
  yet validated; **Linux** has a lib slot but is unverified. See
  [Limitations](Docs/Limitations.md#platforms).

## Install

The plugin package ships with its precompiled binaries and the prebuilt
double-precision native library, so you can drop it in and go:

1. Copy the `Box3D` folder into your project's `Plugins/` directory (create it if
   it doesn't exist) — or install it through the Epic Games Launcher / Fab and add
   it to your project.
2. Launch the project. If the editor prompts to rebuild missing modules, accept.
3. Open **Edit → Plugins**, find **Box3D** under the *Physics* category, enable it,
   and **restart the editor**.

Then follow the [quick start](Docs/Usage.md#quick-start): add a `Box3DBodyComponent`
to a mesh actor and press **Simulate**.

> **Building from source?** The native-library build (`build_ue_lib.sh`), the
> double-precision requirement, per-platform lib slots, and the deploy scripts are
> all covered in **[Docs/Building.md](Docs/Building.md)**.

## Documentation

- **[Docs/Usage.md](Docs/Usage.md)** — how to use it: the authoring workflow,
  every component and its properties, console variables, the demo scenes, the
  Take Recorder flow, coordinate conventions, and the Blueprint surface.
- **[Docs/Limitations.md](Docs/Limitations.md)** — current limitations and known
  issues, stated honestly.
- **[Docs/Building.md](Docs/Building.md)** — for developers: building the native
  double-precision library, per-platform lib slots, and the deploy scripts.
- **[Docs/Changelog.md](Docs/Changelog.md)** — version history.

## Licensing / attribution

The underlying [Box3D](https://github.com/erincatto/box3d) physics engine is
MIT-licensed, © Erin Catto. This plugin is an **unofficial** integration: it wraps
a prebuilt Box3D library and adds the Unreal-side code (world subsystem,
components, demos, editor integration). It is **not affiliated with or endorsed by
Erin Catto or the Box3D project**.

- The Box3D headers under `Source/Box3DLibrary/include/box3d/` are **unmodified**
  upstream code; the native library is built from upstream Box3D sources (see
  [Docs/Building.md](Docs/Building.md)).
- The Unreal-side plugin code is the plugin author's own work.
- Box3D's MIT license is preserved and redistributed with the plugin. When in
  doubt, the upstream project's `LICENSE` governs the Box3D portion.
