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
lightly): `BOX3D_DOUBLE_PRECISION=ON` (matches UE5 Large World Coordinates — a
mismatch renames `b3CreateWorld` and fails at link) and
`-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL` i.e. `/MD` (UE links the DLL
CRT; `/MT` would fail with `LNK2038`).

## Expected result — the Win64 blocker

The **editor / modular** build (2a, and the editor target inside 2b) is
**expected to fail** to link the `b3*` symbols today. This is the known Win64
blocker, not a regression:

- The lib is linked into **exactly one** module (`Box3DRuntime`) so Box3D's
  global world table isn't duplicated per-module; `Box3DRuntime` re-exports the
  `b3*` symbols via **default visibility**. That works for Mac/Linux dylibs but
  **not** Windows DLLs (which export nothing by default).
- Fix direction: build box3d as a **DLL** with `BOX3D_EXPORT` (`__declspec(dllexport/dllimport)`)
  for modular/editor builds. See the comment in
  `unreal/HostProject/Plugins/Box3D/Source/Box3DRuntime/Box3DRuntime.Build.cs`
  and the Win64 risk-table row in `PLAN.md` (workspace root, macOS side).
- Do **not** "fix" the link error by linking the lib into more modules — that
  duplicates global state and segfaults at runtime.

Monolithic (packaged game) Win64 builds may succeed before the dllexport work
is done; the modular editor build is the case that breaks.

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
