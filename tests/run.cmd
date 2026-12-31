@echo off
setlocal
cd /d "%~dp0.."
call "%ProgramFiles(x86)%\Microsoft Visual Studio\18\BuildTools\Common7\Tools\VsDevCmd.bat" -arch=x86 -host_arch=x64 >nul
if errorlevel 1 exit /b 1
msbuild d2lootfilter.vcxproj /p:Configuration=Release /p:Platform=Win32 /p:PostBuildEventUseInBuild=false /v:quiet || exit /b 1
if not exist Release\tests mkdir Release\tests
set obj=d2lootfilter\Release
cl /nologo /std:c++20 /EHsc /MT /I. /FoRelease\tests\regression.obj /FeRelease\tests\regression.exe tests\regression.cpp %obj%\Action.obj %obj%\Condition.obj %obj%\Expression.obj %obj%\Globals.obj %obj%\Hooking.obj %obj%\dllmain.obj %obj%\Rule.obj %obj%\Utils.obj %obj%\ItemFilter.obj %obj%\Configuration.obj user32.lib /link /LTCG || exit /b 1
cd Release\tests
if not exist persistence mkdir persistence
pushd persistence || exit /b 1
for %%s in (initial locked filtered disabled all off invalid profile-save profile-restore profile-disabled profile-default level-save level-restore save-init save-reuse save-restart cleanup properties vendor difficulty) do (
    ..\regression.exe --label-restart %%s || exit /b 1
)
popd
echo Display persistence across games and process restarts passed
regression.exe %*
