@echo off
setlocal
set "WEASEL_VS=%LX_VS%"
if not defined WEASEL_VS for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath`) do set "WEASEL_VS=%%i"
call "%WEASEL_VS%\VC\Auxiliary\Build\vcvarsall.bat" x64 >nul
if errorlevel 1 exit /b 1
if not exist "%~dp0build-logs\b2-tmp" mkdir "%~dp0build-logs\b2-tmp"
set "TEMP=%~dp0build-logs\b2-tmp"
set "TMP=%TEMP%"
chcp 936 >nul
cd /d "%~dp0deps\boost_1_84_0"
if not exist b2.exe call bootstrap.bat vc143 >"%~dp0build-logs\boost-bootstrap.log" 2>&1
if errorlevel 1 exit /b 1
b2.exe --reconfigure -j8 --with-filesystem --with-json --with-locale --with-regex --with-serialization --with-system --with-thread define=BOOST_USE_WINAPI_VERSION=0x0603 toolset=msvc architecture=x86 address-model=64 variant=release link=static runtime-link=static threading=multi stage >"%~dp0build-logs\boost-x64.log" 2>&1
if errorlevel 1 exit /b 1
b2.exe --reconfigure -j8 --with-filesystem --with-json --with-locale --with-regex --with-serialization --with-system --with-thread define=BOOST_USE_WINAPI_VERSION=0x0603 toolset=msvc architecture=x86 address-model=32 variant=release link=static runtime-link=static threading=multi stage >"%~dp0build-logs\boost-Win32.log" 2>&1
exit /b %errorlevel%
