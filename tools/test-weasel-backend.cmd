@echo off
setlocal
cd /d "%~dp0.."
if not exist build\weasel-backend mkdir build\weasel-backend
call "%~dp0find-vs.cmd"
if errorlevel 1 exit /b 1
call "%LX_VS%\VC\Auxiliary\Build\vcvars64.bat" >nul
cl /nologo /std:c++17 /EHsc /utf-8 /MT /O2 /DUNICODE /D_UNICODE /Ivendor\weasel\include /Ivendor\weasel\librime\include /Ivendor\weasel\deps\boost_1_84_0 tests\weasel_backend_tests.cpp /Fe:build\weasel-backend\tests.exe /Fo:build\weasel-backend\ /link /LIBPATH:vendor\weasel\deps\boost_1_84_0\stage\lib /LIBPATH:vendor\weasel\lib64 vendor\weasel\msbuild\Release\x64\RimeWithWeasel.lib vendor\weasel\msbuild\Release\x64\WeaselUI.lib vendor\weasel\msbuild\Release\x64\WeaselIPC.lib rime.lib normaliz.lib user32.lib gdi32.lib ole32.lib oleaut32.lib shell32.lib advapi32.lib shcore.lib comctl32.lib version.lib imm32.lib usp10.lib uuid.lib >build\weasel-backend\build.log 2>&1
if errorlevel 1 (type build\weasel-backend\build.log & exit /b 1)
build\weasel-backend\tests.exe
