@echo off
rem Builds the Box3D shared library (DLL) for the Unreal Engine plugin (Win64)
rem and copies the import lib + DLL + public headers into Source/Box3DLibrary.
rem
rem Why a DLL (not a static lib) on Windows: UE modular/editor builds need each
rem module that calls b3* to resolve those symbols, and Windows DLLs don't
rem re-export symbols the way Mac/Linux dylibs do. Building box3d as box3d.dll
rem puts Box3D's global state in exactly one place; every UE module imports it
rem via __declspec(dllimport) (BOX3D_DLL). See WINDOWS_BUILD.md / PLAN.md.
rem
rem Requirements baked in (see PLAN.md):
rem   - BUILD_SHARED_LIBS=ON -> CMake defines box3d_EXPORTS -> dllexport (base.h)
rem   - BOX3D_DOUBLE_PRECISION=ON (matches UE5 Large World Coordinates)
rem   - /MD runtime (MultiThreadedDLL) -- UE links against the DLL CRT; the
rem     repo default is /MT which would fail with LNK2038.
setlocal
set REPO_ROOT=%~dp0..
set BUILD_DIR=%REPO_ROOT%\build-ue
set PLUGIN_SRC=%REPO_ROOT%\unreal\HostProject\Plugins\Box3D\Source\Box3DLibrary

cmake -S "%REPO_ROOT%" -B "%BUILD_DIR%" ^
	-DBUILD_SHARED_LIBS=ON ^
	-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL ^
	-DBOX3D_DOUBLE_PRECISION=ON ^
	-DBOX3D_SAMPLES=OFF ^
	-DBOX3D_UNIT_TESTS=OFF ^
	-DBOX3D_BENCHMARKS=OFF ^
	-DBOX3D_VALIDATE=OFF
if errorlevel 1 exit /b 1

cmake --build "%BUILD_DIR%" --target box3d --config Release
if errorlevel 1 exit /b 1

if not exist "%PLUGIN_SRC%\lib\Win64" mkdir "%PLUGIN_SRC%\lib\Win64"
if not exist "%PLUGIN_SRC%\bin\Win64" mkdir "%PLUGIN_SRC%\bin\Win64"
if not exist "%PLUGIN_SRC%\include" mkdir "%PLUGIN_SRC%\include"

rem Import library (link time) -> lib\Win64
copy /Y "%BUILD_DIR%\src\Release\box3d.lib" "%PLUGIN_SRC%\lib\Win64\box3d.lib"
if errorlevel 1 (
	echo box3d.lib not found at expected path; searching...
	for /r "%BUILD_DIR%" %%f in (box3d.lib) do copy /Y "%%f" "%PLUGIN_SRC%\lib\Win64\box3d.lib"
)

rem Runtime DLL -> bin\Win64 (staged next to the plugin binaries by Build.cs)
copy /Y "%BUILD_DIR%\src\Release\box3d.dll" "%PLUGIN_SRC%\bin\Win64\box3d.dll"
if errorlevel 1 (
	echo box3d.dll not found at expected path; searching...
	for /r "%BUILD_DIR%" %%f in (box3d.dll) do copy /Y "%%f" "%PLUGIN_SRC%\bin\Win64\box3d.dll"
)

if exist "%PLUGIN_SRC%\include\box3d" rmdir /s /q "%PLUGIN_SRC%\include\box3d"
xcopy /E /I /Y "%REPO_ROOT%\include\box3d" "%PLUGIN_SRC%\include\box3d"

echo OK: %PLUGIN_SRC%\lib\Win64\box3d.lib
echo OK: %PLUGIN_SRC%\bin\Win64\box3d.dll
endlocal
