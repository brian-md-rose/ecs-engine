@echo off
rem Packs a folder of assets into one pack file with engine_pack.exe (docs/asset-packs.md).
rem
rem Usage: scripts\pack-assets.bat [assets folder [output.pak [key file key id]]]
rem Relative paths are relative to the folder you run it from; the default assets folder is this checkout's game\assets.
rem   scripts\pack-assets.bat                                    game\assets -> build\assets.pak (plain, readable)
rem   scripts\pack-assets.bat game\assets out\assets.pak         plain pack (--no-encrypt), readable in a text editor
rem   scripts\pack-assets.bat game\assets out\assets.pak game.packkey 1   encrypted with that key and id
rem   scripts\pack-assets.bat --make-key game.packkey            writes a new key file (won't overwrite)
rem
rem Finds engine_pack.exe in this order: the ENGINE_PACK environment variable (a full path), build\msvc of this
rem checkout (Release first, then Debug), then a search of the build folder under the folder you ran it from, so a
rem game that fetches the engine can use it (build the target first: cmake --build <build folder> --target engine_pack).
rem   cmake --preset msvc && cmake --build --preset release --target engine_pack

setlocal EnableExtensions
set "CALLER=%CD%"
set "ROOT=%~dp0.."

set "PACKER="
if defined ENGINE_PACK if exist "%ENGINE_PACK%" set "PACKER=%ENGINE_PACK%"
for %%c in (Release Debug RelWithDebInfo MinSizeRel) do (
    if not defined PACKER if exist "%ROOT%\build\msvc\tools\pack\%%c\engine_pack.exe" set "PACKER=%ROOT%\build\msvc\tools\pack\%%c\engine_pack.exe"
)
if not defined PACKER if exist "%CALLER%\build\" (
    for /f "delims=" %%p in ('dir /s /b "%CALLER%\build\engine_pack.exe" 2^>nul') do (
        if not defined PACKER set "PACKER=%%p"
    )
)
if not defined PACKER (
    echo error: engine_pack.exe not found: set ENGINE_PACK to its path, or build the engine_pack target
    echo for this checkout: cmake --preset msvc ^&^& cmake --build --preset release --target engine_pack
    exit /b 1
)

if /i "%~1"=="--make-key" goto makekey

set "FOLDER=%~1"
if "%FOLDER%"=="" set "FOLDER=%ROOT%\game\assets"
set "OUTPUT=%~2"
if "%OUTPUT%"=="" set "OUTPUT=build\assets.pak"

for %%d in ("%OUTPUT%") do if not exist "%%~dpd" mkdir "%%~dpd"

if "%~3"=="" (
    "%PACKER%" --no-encrypt "%FOLDER%" "%OUTPUT%"
) else (
    if "%~4"=="" goto usage
    "%PACKER%" --key "%~3" --key-id %~4 "%FOLDER%" "%OUTPUT%"
)
exit /b %errorlevel%

:makekey
if "%~2"=="" goto usage
"%PACKER%" --make-key "%~2"
exit /b %errorlevel%

:usage
echo usage: scripts\pack-assets.bat [assets folder [output.pak [key file key id]]]
echo        scripts\pack-assets.bat --make-key ^<key file^>
exit /b 2
