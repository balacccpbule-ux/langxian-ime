@echo off
setlocal
cd /d "%~dp0.."
if not exist build\weasel-tsf mkdir build\weasel-tsf
call "%~dp0find-vs.cmd"
if errorlevel 1 exit /b 1
call "%LX_VS%\VC\Auxiliary\Build\vcvars64.bat" >nul
set "WEASEL_INC=/Ivendor\weasel\include /Ivendor\weasel\librime\include /Ivendor\weasel\deps\boost_1_84_0"
set "WEASEL_LIB=/LIBPATH:vendor\weasel\deps\boost_1_84_0\stage\lib /LIBPATH:vendor\weasel\lib64"
set "WIN_LIB=normaliz.lib user32.lib gdi32.lib ole32.lib oleaut32.lib shell32.lib advapi32.lib shcore.lib comctl32.lib version.lib imm32.lib usp10.lib uuid.lib"
cl /nologo /std:c++17 /EHsc /utf-8 /MT /O2 /DUNICODE /D_UNICODE %WEASEL_INC% tests\weasel_test_server.cpp /Fe:build\weasel-tsf\server.exe /Fo:build\weasel-tsf\ /link %WEASEL_LIB% vendor\weasel\msbuild\Release\x64\RimeWithWeasel.lib vendor\weasel\msbuild\Release\x64\WeaselUI.lib vendor\weasel\msbuild\Release\x64\WeaselIPC.lib vendor\weasel\msbuild\Release\x64\WeaselIPCServer.lib rime.lib %WIN_LIB% >build\weasel-tsf\server-build.log 2>&1
if errorlevel 1 (type build\weasel-tsf\server-build.log & exit /b 1)
cl /nologo /std:c++17 /EHsc /utf-8 /MT /O2 /DUNICODE /D_UNICODE %WEASEL_INC% tests\weasel_tsf_tests.cpp /Fe:build\weasel-tsf\tests.exe /Fo:build\weasel-tsf\ /link %WEASEL_LIB% vendor\weasel\msbuild\Release\x64\WeaselIPC.lib vendor\weasel\msbuild\Release\x64\WeaselUI.lib %WIN_LIB% >build\weasel-tsf\tsf-build.log 2>&1
if errorlevel 1 (type build\weasel-tsf\tsf-build.log & exit /b 1)
copy /y vendor\weasel\output\weaselx64.dll build\weasel-tsf\ >nul
copy /y vendor\weasel\output\rime.dll build\weasel-tsf\ >nul
if not exist build\weasel-tsf\langxian-assets mkdir build\weasel-tsf\langxian-assets
copy /y data\lexicon.tsv build\weasel-tsf\langxian-assets\ >nul
xcopy /e /i /y /q build\weasel-data build\weasel-tsf\data >nul
build\weasel-tsf\tests.exe
