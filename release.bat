@echo off
set "GAME_EXE=GettingUp"
cd /d "%~dp0"
set "OUT=out\build\release"
rem the same names in every release: RecompLauncher finds the downloads by them
set "ZIP=%GAME_EXE%.zip"
set "D3DCOMPILER=%ProgramFiles(x86)%\Windows Kits\10\Redist\D3D\x64\d3dcompiler_47.dll"
if not exist "%D3DCOMPILER%" (echo d3dcompiler_47.dll not found: install the Windows SDK from the Visual Studio Installer & exit /b 1)
rem the Visual C++ runtime beside the executable, so a fresh Windows install needs nothing more
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -property installationPath`) do set "VSDIR=%%i"
for /d %%v in ("%VSDIR%\VC\Redist\MSVC\1*") do for /d %%c in ("%%v\x64\Microsoft.VC*.CRT") do set "VCRUNTIME=%%c"
if not exist "%VCRUNTIME%\vcruntime140.dll" (echo Visual C++ runtime not found: install Visual Studio with the C++ workload & exit /b 1)
if not exist "%OUT%\%GAME_EXE%.exe" call build.bat || exit /b 1
rem the configure step writes where the SDK is
if not exist "%OUT%\sdk_dir.txt" cmake --preset release >nul || exit /b 1
if not exist "%OUT%\sdk_dir.txt" echo %OUT%\sdk_dir.txt was not written, update the SDK. && exit /b 1
set /p SDK=<out\build\release\sdk_dir.txt
del /q "%ZIP%" 2>nul
rem what goes in the zip is gathered in one folder, with an empty assets folder where the game (files or .iso) goes
set "STAGE=%OUT%\release"
rd /s /q "%STAGE%" 2>nul
mkdir "%STAGE%\assets"
rem only the runtime DLLs the executables import; xbe_recomp.exe needs its own copy, Windows only looks beside the
rem exe it starts
del /q "%OUT%\compiler\*.dll" 2>nul
for %%f in (msvcp140 vcruntime140) do copy /y "%VCRUNTIME%\%%f.dll" "%OUT%\compiler\" >nul
rem the compiler folder without its work folder: no game code goes in the zip, the first start builds it
robocopy "%OUT%\compiler" "%STAGE%\compiler" /e /xd work /njh /njs /ndl /nfl >nul
if errorlevel 8 exit /b 1
robocopy "%OUT%\prompts" "%STAGE%\prompts" /e /njh /njs /ndl /nfl >nul
if errorlevel 8 exit /b 1
for %%f in ("%OUT%\%GAME_EXE%.exe" "%OUT%\%GAME_EXE%Launcher.exe" "%OUT%\dxcompiler.dll" "%OUT%\dxil.dll" README.md recomplauncher.json "%SDK%\THIRD_PARTY.txt" "%D3DCOMPILER%" "%VCRUNTIME%\msvcp140.dll" "%VCRUNTIME%\vcruntime140.dll" "%VCRUNTIME%\vcruntime140_1.dll") do copy /y "%%~f" "%STAGE%\" >nul || (echo could not copy %%~f & exit /b 1)
copy /y "%SDK%\LICENSE" "%STAGE%\SDK-LICENSE.txt" >nul || exit /b 1
rem the tar that comes with Windows writes zip files too
rem by name and not as ".", which would put "./" before every name in the zip: programs look for recomplauncher.json
setlocal enabledelayedexpansion
set "NAMES="
for /f "delims=" %%f in ('dir /b "%STAGE%"') do set NAMES=!NAMES! "%%f"
"%SystemRoot%\System32\tar.exe" -a -c -f "%ZIP%" -C "%STAGE%" !NAMES! || exit /b 1
echo %ZIP% written
