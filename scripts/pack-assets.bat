@echo off
rem Packs a folder of assets into one pack file with engine_pack.exe (docs/asset-packs.md).
rem
rem Usage: scripts\pack-assets.bat [assets folder [output.pak [key file key id]]]
rem   scripts\pack-assets.bat                                    game\assets -> build\assets.pak (plain, readable)
rem   scripts\pack-assets.bat game\assets out\assets.pak         plain pack (--no-encrypt), readable in a text editor
rem   scripts\pack-assets.bat game\assets out\assets.pak game.packkey 1   encrypted with that key and id
rem   scripts\pack-assets.bat --make-key game.packkey            writes a new key file (won't overwrite)
rem
rem Finds engine_pack.exe in build\msvc (Release first, then Debug); build it first with
rem   cmake --preset msvc && cmake --build --preset release --target engine_pack

setlocal EnableExtensions
cd /d "%~dp0.."

set "PACKER="
for %%c in (Release Debug RelWithDebInfo MinSizeRel) do (
    if not defined PACKER if exist "build\msvc\tools\pack\%%c\engine_pack.exe" set "PACKER=build\msvc\tools\pack\%%c\engine_pack.exe"
)
if not defined PACKER (
    echo error: engine_pack.exe not found under build\msvc\tools\pack
    echo build it first: cmake --preset msvc ^&^& cmake --build --preset release --target engine_pack
    exit /b 1
)

if /i "%~1"=="--make-key" goto makekey

set "FOLDER=%~1"
if "%FOLDER%"=="" set "FOLDER=game\assets"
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
