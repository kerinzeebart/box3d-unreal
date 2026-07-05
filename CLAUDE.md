# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project

Fork of erincatto/box3d (MIT, pure C17 physics library) whose purpose is to add an Unreal Engine 5.8 plugin under `unreal/`. The authoritative implementation plan lives in `../PLAN.md` (workspace root, one level above this repo): module architecture, phase ordering, verified API facts, and a risk table that constrains design decisions. **Read it before starting any task.**

## Commands

Build (CMake presets; on macOS this uses the Xcode generator):

```sh
cmake --preset macos
cmake --build --preset macos-release        # or macos-debug
# Windows: --preset windows / windows-release; Linux: linux-release
```

**Known issue on this machine:** the Xcode CMake generator fails with Xcode 26 ("C compiler identification is unknown"). Use the Makefiles fallback instead — binaries then land in `build/bin/` without the `Release/` subdirectory:

```sh
cmake -S . -B build -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/bin/test
```

UE plugin builds:

```sh
./scripts/build_ue_lib.sh   # double-precision static lib + headers → Source/Box3DLibrary (uses build-ue/)
"/Users/Shared/Epic Games/UE_5.8/Engine/Build/BatchFiles/Mac/Build.sh" HostProjectEditor Mac Development \
  -project="$(pwd)/unreal/HostProject/HostProject.uproject"
```

Test (unit tests build by default, `BOX3D_UNIT_TESTS=ON`):

```sh
./build/bin/Release/test                    # macOS/Windows; Linux: ./build/bin/test
./build/bin/Release/test MathTest           # single test: pass the suite name as argv[1]
```

Suite names are the `*Test` functions in `test/main.c` (e.g. `BodyTest`, `JointTest`, `DeterminismTest`, `RecordingTest`); each maps to a `test/test_*.c` file.

Samples app (sokol + imgui GUI, 153 demo scenes): `./build/bin/Release/samples` — must be run from the repo root (loads `data/`).

Key CMake options: `BOX3D_DOUBLE_PRECISION` (OFF by default; **the UE plugin build requires ON** — a link-guard renames `b3CreateWorld` so a mismatch fails at link time), `BOX3D_VALIDATE` (heavy checks, default ON), `BOX3D_SANITIZE`, `BOX3D_SAMPLES`, `BOX3D_DISABLE_SIMD`.

Style: C17, formatted with the repo's `.clang-format`, no compiler warnings (`BOX3D_COMPILE_WARNING_AS_ERROR` available; CI builds with sanitizers on several platforms).

## Architecture

### Box3D library (`src/`, public API `include/box3d/`)

- Handle-based C API: `b3WorldId` / `b3BodyId` / `b3ShapeId` / `b3JointId` — no pointers to internals cross the API boundary. Internals in `src/*.c` are data-oriented (arenas, block allocators, SoA solver sets).
- World lifecycle: `b3DefaultWorldDef()` → `b3CreateWorld()` → `b3World_Step(world, dt, subStepCount)` → `b3DestroyWorld()`. Up to 128 independent worlds.
- Events are **polled after each step**, not called back mid-step: `b3World_GetBodyEvents` (move/sleep), `b3World_GetContactEvents`, `b3World_GetSensorEvents`, `b3World_GetJointEvents`. Never call world APIs while `b3World_Step` is running.
- Threading: `b3WorldDef.workerCount > 1` uses the internal scheduler (`src/scheduler.c`) unless `enqueueTask`/`finishTask` callbacks are supplied.
- Native deterministic recording/replay: `b3World_StartRecording/StopRecording`, `.b3rec` files via `b3SaveRecordingToFile`, playback via `b3RecPlayer` — this underpins the planned Sequencer import path.
- Units: meters/kg/s, right-handed, gravity is a free vector (no built-in up axis).

### Samples framework (`samples/`)

`Sample` base class in `samples/sample.h` with `CreateWorld()`/`Step()`/`UpdateGui()`; scenes self-register via `RegisterSample("Category", "Title", createFcn)` in `sample_*.cpp` (19 categories). The sokol/imgui host lives in `samples/host/` and `samples/gfx/` — for UE demo ports, port the scene-building code only, not the host.

### UE plugin (`unreal/`, see PLAN.md §2–3 for full detail)

`unreal/HostProject/Plugins/Box3D/` with four modules: `Box3DLibrary` (External module wrapping the prebuilt static lib, `BOX3D_DOUBLE_PRECISION=1` in PublicDefinitions), `Box3DRuntime` (`UBox3DWorldSubsystem` fixed-timestep loop, body/shape components, instanced-mesh path for large scenes), `Box3DDemos` (ported samples), `Box3DEditor` (Take Recorder / `.b3rec` importer). `scripts/build_ue_lib.{sh,bat}` builds the static lib and copies it plus headers into `Box3DLibrary`.

Non-negotiable design rules from PLAN.md:

- **All unit/handedness conversion lives in one header** (`Box3DMath.h`): UE cm/Z-up/left-handed ↔ Box3D m/right-handed; mirror the Y axis (`b3 = (X·s, −Y·s, Z·s)`, quat `(−X, Y, −Z, W)`). Never convert anywhere else. Handedness errors are silent (mirrored worlds still "work"), so functional tests (precession direction) are mandatory, not just round-trip tests.
- Build the static lib with double precision to match UE 5 Large World Coordinates.
- Transforms sync from Box3D via move events only — do not iterate all bodies per frame.
- Take Recorder API names must be verified against the installed UE 5.8 headers before writing `Build.cs` or recorder subclasses.
- **UX north star (PLAN.md §Phase 5, tracked as a parity bug): authoring must match native UE physics.** Add a Box3D body component to any mesh actor in the editor and it simulates — shapes auto-derived from the mesh, working in Simulate-In-Editor, with a visible indication of when Box3D (not Chaos) is driving an actor. The current explicit body+shape-children hierarchy is scaffolding toward that, not the final authoring flow. Weigh API/design decisions against this goal.

## Upstream contribution rules

`CONTRIBUTING.md` applies to PRs against the upstream repo: discuss in an issue first and wait for the `ready-for-pr` label, CLA required, `Closes #N` enforced by CI. Work on this fork's `unreal/` tree does not go upstream.
