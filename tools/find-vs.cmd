@echo off
if defined LX_VS if exist "%LX_VS%\VC\Auxiliary\Build\vcvars64.bat" exit /b 0
set "LX_VS="
for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "LX_VS=%%i"
if defined LX_VS if exist "%LX_VS%\VC\Auxiliary\Build\vcvars64.bat" exit /b 0
echo C++ tools not found. Set LX_VS to a valid Visual Studio directory. 1>&2
exit /b 1
