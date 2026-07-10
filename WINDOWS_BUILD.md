# Building the Box3D UE plugin on Windows (Win64)

This is the private working copy of the `box3d-unreal` fork for producing the
**Win64** build of the UE 5.8 plugin. Development happens on macOS; the Windows
build is done here. The plugin work lives on branch **`feature/ue-plugin`**.

## Prerequisites (on the Windows machine)

- Windows 10/11 x64
- **Unreal Engine 5.8** installed (default: `C:\Program Files\Epic Games\UE_5.8`)
- **Visual Studio 2022** with the *Desktop development with C++* and *Game
  development with C++ (Unreal)* workloads
- **CMake** 3.20+ on `PATH` (used by `build_ue_lib.bat`)
- Git

## Manual build (fastest way to "take it from there")

From a Developer Command Prompt / PowerShell at the repo root:

```bat
git checkout feature/ue-plugin

:: 1) Build the Box3D static lib (double precision + /MD CRT baked in).
::    Produces Source\Box3DLibrary\lib\Win64\box3d.lib + copies headers.
scripts\build_ue_lib.bat

:: 2a) Editor (modular) build — the real integration test:
"C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat" ^
  HostProjectEditor Win64 Development ^
  -project="%CD%\unreal\HostProject\HostProject.uproject"

:: 2b) FAB-style packaging build (compiles editor + game targets standalone):
"C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\RunUAT.bat" ^
  BuildPlugin ^
  -Plugin="%CD%\unreal\HostProject\Plugins\Box3D\Box3D.uplugin" ^
  -Package="%TEMP%\Box3DPluginWin64" ^
  -TargetPlatforms=Win64
```

Key build requirements (already set inside `build_ue_lib.bat`, do not change
lightly): `BUILD_SHARED_LIBS=ON` (builds `box3d.dll` — see below),
`BOX3D_DOUBLE_PRECISION=ON` (matches UE5 Large World Coordinates — a mismatch
renames `b3CreateWorld` and fails at link) and
`-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL` i.e. `/MD` (UE links the DLL
CRT; `/MT` would fail with `LNK2038`).

## Win64 = box3d.dll (the modular-build fix, now drafted)

Windows DLLs don't re-export imported symbols the way Mac/Linux dylibs do, so
the old "link the static lib into one module and re-export via default
visibility" trick doesn't resolve `b3*` for `Box3DDemos`/`Box3DEditor` in a
**modular/editor** build. The fix (implemented in this branch) builds Box3D as a
**DLL** so there is one copy of Box3D's global state in `box3d.dll` and every UE
module imports it:

- **`scripts/build_ue_lib.bat`** builds shared → produces `lib/Win64/box3d.lib`
  (import lib) and `bin/Win64/box3d.dll`. `box3d`'s public API is already tagged
  `B3_API`/`BOX3D_EXPORT`; `BUILD_SHARED_LIBS=ON` turns that into
  `__declspec(dllexport)` automatically (`include/box3d/base.h`).
- **`Box3DLibrary.Build.cs`** (Win64) links the import lib, defines `BOX3D_DLL`
  (`__declspec(dllimport)`), delay-loads `box3d.dll`, and stages it next to the
  plugin binaries via `RuntimeDependencies`.
- **`Box3DRuntime.Build.cs`** makes `Box3DLibrary` a **public** dep on Win64 (it
  stays private on Mac/Linux) so the import lib + `BOX3D_DLL` propagate to
  `Box3DDemos`/`Box3DEditor`, which call `b3*` directly.
- **`Box3DRuntimeModule.cpp`** loads `box3d.dll` explicitly in `StartupModule`
  (the Windows loader searches next to the `.exe`, not next to a plugin module),
  so every delay-load thunk resolves against the same instance.

Mac/Linux are **unchanged** (static lib, private link, default-visibility
re-export). This preserves architecture-contract invariant #1 (exactly one copy
of Box3D's global world table) — on Windows that single copy lives in
`box3d.dll` rather than in one linked module. Do **not** "fix" anything here by
linking the lib into more modules on Mac/Linux — that duplicates state and
segfaults.

### What to validate on the Windows machine

1. `scripts\build_ue_lib.bat` produces **both** `box3d.lib` and `box3d.dll`.
2. The **editor** build (2a) now links (this was the blocker). If a specific
   `b3*` symbol is still unresolved, check it is tagged `B3_API` in
   `include/box3d/*.h` — a public function missing that tag won't be exported
   from the DLL.
3. At editor startup, `LogBox3D` shows **no** "failed to load box3d.dll" error,
   and a Box3D demo actually simulates (proves the DLL loaded and global state
   is shared across modules).
4. Packaging build (2b) stages `box3d.dll` into the packaged `Binaries/Win64`.

## Self-hosted runner CI (optional, automated)

`.github/workflows/ue-windows.yml` runs steps 1 + 2b on a **self-hosted**
Windows runner (GitHub-hosted runners have no engine, so they can't do this).

1. Repo **Settings → Actions → Runners → New self-hosted runner** (Windows
   x64). During setup, give it the labels: `self-hosted`, `windows`, `box3d`.
2. If UE 5.8 is not at the default path, set repo **Settings → Secrets and
   variables → Actions → Variables**, new variable `UE_ROOT` =
   `D:\Path\To\UE_5.8` (or wherever).
3. Run it: **Actions → UE Windows Plugin Build → Run workflow** (manual by
   default; uncomment the `push:` trigger in the yml to build on every push).

The workflow uploads the packaged plugin as the `Box3D-Win64` artifact when the
build succeeds; until the dllexport blocker is resolved, expect the BuildPlugin
step to fail at the editor link (that failure is the signal to do the dllexport
work).

> The other workflow in this repo (`.github/workflows/build.yml`) is the
> upstream Box3D C-library CI (all GitHub-hosted, no engine needed). It runs on
> pushes/PRs to `main` only and is unrelated to the plugin build.
