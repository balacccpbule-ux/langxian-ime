@echo off
setlocal
cd /d "%~dp0.."
if not exist build\weasel-probe mkdir build\weasel-probe
call "%~dp0find-vs.cmd"
if errorlevel 1 exit /b 1
call "%LX_VS%\VC\Auxiliary\Build\vcvars64.bat" >nul
cl /nologo /std:c++17 /EHsc /utf-8 /MT /O2 /DUNICODE /D_UNICODE /Ivendor\weasel\include /Ivendor\weasel\deps\boost_1_84_0 tools\weasel_probe.cpp /Fe:build\weasel-probe\probe.exe /Fo:build\weasel-probe\ /link /LIBPATH:vendor\weasel\deps\boost_1_84_0\stage\lib vendor\weasel\msbuild\Release\x64\WeaselIPC.lib vendor\weasel\msbuild\Release\x64\WeaselUI.lib user32.lib gdi32.lib ole32.lib oleaut32.lib advapi32.lib shell32.lib shcore.lib comctl32.lib version.lib imm32.lib usp10.lib uuid.lib >build\weasel-probe\build.log 2>&1
if errorlevel 1 (type build\weasel-probe\build.log & exit /b 1)
