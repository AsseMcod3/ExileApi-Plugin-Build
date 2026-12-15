@echo off
setlocal enabledelayedexpansion

set "VCVARS="
if exist "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" set "VCVARS=C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"
if not defined VCVARS if exist "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" set "VCVARS=C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
if not defined VCVARS if exist "C:\Program Files\Microsoft Visual Studio\2022\Professional\VC\Auxiliary\Build\vcvars64.bat" set "VCVARS=C:\Program Files\Microsoft Visual Studio\2022\Professional\VC\Auxiliary\Build\vcvars64.bat"
if not defined VCVARS if exist "C:\Program Files\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" set "VCVARS=C:\Program Files\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
if not defined VCVARS (
    for /f "usebackq tokens=*" %%I in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath 2^>nul`) do (
        if exist "%%I\VC\Auxiliary\Build\vcvars64.bat" set "VCVARS=%%I\VC\Auxiliary\Build\vcvars64.bat"
    )
)
if not defined VCVARS (
    echo [!] vcvars64.bat not found!
    exit /b 1
)
call "%VCVARS%" >nul 2>&1
if errorlevel 1 (
    echo [!] vcvars64 initialization failed!
    exit /b 1
)

set "ROOT=%~dp0"
if "%ROOT:~-1%"=="\" set "ROOT=%ROOT:~0,-1%"
set "IMGUI=%ROOT%\..\VolsnapFn\overlay\imgui"
set "OUT=%ROOT%\..\builds\robrun.dll"
set "OBJ=%ROOT%\obj"

if not exist "%OBJ%" mkdir "%OBJ%"
if not exist "%ROOT%\..\builds" mkdir "%ROOT%\..\builds"

echo [*] Building robrun.dll (C++23 / x64 / MT)...
cl.exe /nologo /LD /O1 /Os /GR- /Gw /GF /Zc:inline /MT /EHsc /guard:cf- /std:c++latest /Zc:threadSafeInit- /W3 /MP ^
    /DWIN32_LEAN_AND_MEAN /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS ^
    /DIMGUI_DISABLE_DEMO_WINDOWS /DIMGUI_DISABLE_DEBUG_TOOLS /DIMGUI_DISABLE_OBSOLETE_FUNCTIONS ^
    /I"%ROOT%" /I"%IMGUI%" ^
    /Fo"%OBJ%\\" ^
    "%ROOT%\dllmain.cpp" ^
    "%ROOT%\core\config.cpp" ^
    "%ROOT%\core\il2cpp.cpp" ^
    "%ROOT%\core\dx11_hook.cpp" ^
    "%ROOT%\core\menu_ui.cpp" ^
    "%ROOT%\game\robrun_sdk.cpp" ^
    "%ROOT%\features\aim_combat.cpp" ^
    "%ROOT%\features\visuals_esp.cpp" ^
    "%ROOT%\features\world_cosmetics.cpp" ^
    "%IMGUI%\imgui.cpp" ^
    "%IMGUI%\imgui_draw.cpp" ^
    "%IMGUI%\imgui_tables.cpp" ^
    "%IMGUI%\imgui_widgets.cpp" ^
    "%IMGUI%\imgui_impl_dx11.cpp" ^
    /link /OUT:"%OUT%" /OPT:REF /OPT:ICF /GUARD:NO /NODEFAULTLIB:d3dcompiler.lib ^
    d3d11.lib dxgi.lib user32.lib advapi32.lib uuid.lib

if errorlevel 1 (
    echo [!] Build failed!
    exit /b 1
)

echo [+] Build succeeded: %OUT%
endlocal
exit /b 0
