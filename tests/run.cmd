@echo off
setlocal EnableExtensions DisableDelayedExpansion
cd /d "%~dp0.." || exit /b 1

rem Find both full Visual Studio and standalone Build Tools, including custom installs.
set "vswhere=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%vswhere%" set "vswhere=vswhere.exe"
set "vsroot="
for /f "usebackq delims=" %%i in (`"%vswhere%" -latest -products * -version 18.0 -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "vsroot=%%i"
if not defined vsroot (
    echo ERROR: vswhere could not find Visual Studio 18+ with the x86/x64 C++ tools. Install MSVC v145 and the Windows SDK. 1>&2
    exit /b 1
)
call "%vsroot%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x86 -host_arch=x64 || exit /b 1

echo Building the Win32 release and regression tests...
msbuild d2lootfilter.vcxproj /p:Configuration=Release /p:Platform=Win32 /p:PostBuildEventUseInBuild=false /v:quiet || exit /b 1
if not exist Release\tests mkdir Release\tests || exit /b 1
set obj=d2lootfilter\Release
cl /nologo /std:c++20 /EHsc /MT /UNDEBUG /I. /FoRelease\tests\regression.obj /FeRelease\tests\regression.exe tests\regression.cpp %obj%\Action.obj %obj%\Condition.obj %obj%\Expression.obj %obj%\Globals.obj %obj%\Hooking.obj %obj%\dllmain.obj %obj%\Rule.obj %obj%\Utils.obj %obj%\ItemFilter.obj %obj%\Configuration.obj user32.lib /link /LTCG || exit /b 1
cd Release\tests || exit /b 1
if not exist persistence mkdir persistence || exit /b 1
pushd persistence || exit /b 1
for %%s in (initial locked filtered disabled all off invalid profile-save profile-restore profile-disabled profile-default level-save level-restore save-init save-reuse save-restart cleanup properties vendor difficulty) do (
    echo Testing restart scenario: %%s
    ..\regression.exe --label-restart %%s || exit /b 1
)
popd
echo Display persistence across games and process restarts passed
regression.exe %* || exit /b 1
exit /b 0
