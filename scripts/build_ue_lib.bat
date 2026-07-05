@echo off
rem Builds the Box3D static library for the Unreal Engine plugin (Win64) and
rem copies the lib + public headers into Source/Box3DLibrary.
rem
rem Requirements baked in (see PLAN.md):
rem   - BOX3D_DOUBLE_PRECISION=ON (matches UE5 Large World Coordinates)
rem   - /MD runtime (MultiThreadedDLL) -- UE links against the DLL CRT; the
rem     repo default is /MT which would fail with LNK2038.
setlocal
set REPO_ROOT=%~dp0..
set BUILD_DIR=%REPO_ROOT%\build-ue
set PLUGIN_SRC=%REPO_ROOT%\unreal\HostProject\Plugins\Box3D\Source\Box3DLibrary

cmake -S "%REPO_ROOT%" -B "%BUILD_DIR%" ^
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
if not exist "%PLUGIN_SRC%\include" mkdir "%PLUGIN_SRC%\include"

copy /Y "%BUILD_DIR%\src\Release\box3d.lib" "%PLUGIN_SRC%\lib\Win64\box3d.lib"
if errorlevel 1 (
	echo box3d.lib not found at expected path; searching...
	for /r "%BUILD_DIR%" %%f in (box3d.lib) do copy /Y "%%f" "%PLUGIN_SRC%\lib\Win64\box3d.lib"
)

if exist "%PLUGIN_SRC%\include\box3d" rmdir /s /q "%PLUGIN_SRC%\include\box3d"
xcopy /E /I /Y "%REPO_ROOT%\include\box3d" "%PLUGIN_SRC%\include\box3d"

echo OK: %PLUGIN_SRC%\lib\Win64\box3d.lib
endlocal
