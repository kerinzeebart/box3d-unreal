# Building the Box3D plugin from source

Most users do **not** need this — the plugin package ships precompiled binaries
and the prebuilt native library (see the [README](../README.md#install)). This
document is for developers who are building the plugin (and its native Box3D
library) from the source tree.

The plugin lives at `repo/unreal/HostProject/Plugins/Box3D`. It has four modules;
`Box3DLibrary` is an *External* module that wraps a **prebuilt native Box3D
library**. That native library is a build artifact and is **not** committed to
git — you build it once, then build the Unreal modules against it.

- [Why double precision](#why-double-precision)
- [Step 1 — build the native library](#step-1--build-the-native-library)
- [Step 2 — build the plugin modules](#step-2--build-the-plugin-modules)
- [Verify native provenance](#verify-native-provenance)
- [Deploying into another project](#deploying-into-another-project)
- [Where the artifacts land](#where-the-artifacts-land)

## Why double precision

The native library **must** be built with `BOX3D_DOUBLE_PRECISION=ON` to match
UE5's Large World Coordinates. This is not optional: Box3D renames `b3CreateWorld`
per precision, so a precision mismatch fails at **link time** by design (a
link-guard). `Box3DLibrary.Build.cs` and `Box3DRuntime.Build.cs` both define
`BOX3D_DOUBLE_PRECISION=1`; the build scripts pass the matching CMake flag.

## Step 1 — build the native library

The build scripts compile the library from the upstream Box3D sources in this repo
and copy the result plus the public headers into `Source/Box3DLibrary/`.

### macOS

```sh
cd repo
scripts/build_ue_lib.sh                          # arm64 only (matches UE 5.8 Apple Silicon editor)
UE_LIB_ARCHS="arm64;x86_64" scripts/build_ue_lib.sh   # universal (ship this)
```

The script forces the **Unix Makefiles** generator (the Xcode CMake generator
fails with Xcode 26 — "C compiler identification is unknown"). It also sets a
macOS deployment target (default `14.0`, override with `UE_MACOS_TARGET`) so the
linker doesn't warn about a newer-OS object file.

Output: `Source/Box3DLibrary/lib/Mac/libbox3d.a` (a static lib, position-independent)
and `Source/Box3DLibrary/include/box3d/`. It also writes
`Source/Box3DLibrary/BuildProvenance.txt` with the source revision, CMake
configuration, compiler, platform, and SHA-256 hashes for the library and
copied public headers.

### Windows (Win64) — implemented, not yet validated

```bat
cd repo
scripts\build_ue_lib.bat
```

On Windows the library is built as a **DLL** (`BUILD_SHARED_LIBS=ON`), not a static
lib: UE modular/editor builds need each module that calls `b3*` to resolve those
symbols, and Windows DLLs don't re-export symbols the way Mac/Linux dylibs do.
Building `box3d.dll` keeps Box3D's global state in exactly one place; every UE
module imports it via `__declspec(dllimport)` (the `BOX3D_DLL` define). The build
uses the `/MD` (MultiThreadedDLL) runtime because UE links against the DLL CRT —
the repo default `/MT` would fail with `LNK2038`.

Outputs:
- `Source/Box3DLibrary/lib/Win64/box3d.lib` — the **import** lib (link time).
- `Source/Box3DLibrary/bin/Win64/box3d.dll` — the runtime DLL, staged next to the
  plugin binaries by `Box3DLibrary.Build.cs` and loaded explicitly by
  `Box3DRuntimeModule::StartupModule`.

> **Status:** the Win64 DLL path is wired through the `Build.cs` files and the
> runtime module loader, but no Windows binary has been built or validated on this
> machine. See [Limitations → Platforms](Limitations.md#platforms).

### Linux

`build_ue_lib.sh` also handles Linux (it detects the platform via `uname`),
producing `Source/Box3DLibrary/lib/Linux/libbox3d.a`. This slot exists but is
unverified.

## Step 2 — build the plugin modules

With the native library in place, build the Unreal editor target. For the bundled
host project on macOS:

```sh
"/Users/Shared/Epic Games/UE_5.8/Engine/Build/BatchFiles/Mac/Build.sh" \
    HostProjectEditor Mac Development \
    -project="$(pwd)/unreal/HostProject/HostProject.uproject" -waitmutex
```

(Use the corresponding `Win64/Build.bat` / `Linux/Build.sh` on other platforms and
your own project/target names.) Then open the project in UE 5.8.

## Verify native provenance

Before distributing a source-built macOS/Linux package, inspect the generated
`Source/Box3DLibrary/BuildProvenance.txt`. It must show
`BOX3D_DOUBLE_PRECISION=ON`, `BOX3D_DISABLE_SIMD=OFF`, and a source revision
that matches the headers used to build the plugin. The header and library hashes
make a stale or hand-replaced native artifact reviewable.

The Win64 build path is not validated yet; validate its DLL/import-library
artifact and record equivalent provenance before listing Windows as supported.

## Deploying into another project

`scripts/deploy_umcp.sh` copies the plugin into a target project as `BOX3D-UMCP`,
rewrites the `.uplugin` descriptor, registers it in the target `.uproject`, and
builds the editor target. It rsyncs the working tree (excluding `Binaries/` and
`Intermediate/`), so **run `build_ue_lib.sh` first** if the native lib is missing
(the script does this for you if `lib/Mac/libbox3d.a` is absent).

```sh
scripts/deploy_umcp.sh                              # default target project
UMCP_PROJECT=/path/to/YourProject scripts/deploy_umcp.sh
```

> The editor **must be closed** while deploying — an in-use plugin binary cannot be
> overwritten.

## Where the artifacts land

| Artifact | Path (under `Source/Box3DLibrary/`) | Platform |
|---|---|---|
| Static lib | `lib/Mac/libbox3d.a` | macOS (universal if built with `UE_LIB_ARCHS="arm64;x86_64"`) |
| Import lib | `lib/Win64/box3d.lib` | Windows |
| Runtime DLL | `bin/Win64/box3d.dll` | Windows |
| Static lib | `lib/Linux/libbox3d.a` | Linux |
| Public headers | `include/box3d/` | all (copied from upstream, unmodified) |
| Build provenance | `BuildProvenance.txt` | macOS/Linux source builds |

None of these are committed to git; they are regenerated by the build scripts.
