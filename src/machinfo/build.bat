@echo off
setlocal EnableExtensions
set TOOL_NAME=machinfo
set SOURCE_FILES=machinfo.c
set LIBS=-ltbs -liphlpapi -ladvapi32 -lnetapi32 -lws2_32
set MSVC_LIBS=tbs.lib iphlpapi.lib advapi32.lib netapi32.lib ws2_32.lib
set NO_INSTALL=0
set CLEAN=0
:parse
if "%~1"=="" goto configure
if /i "%~1"=="clean" goto set_clean
if /i "%~1"=="--clean" goto set_clean
if /i "%~1"=="-Clean" goto set_clean
if /i "%~1"=="--no-install" goto set_no_install
if /i "%~1"=="-NoInstall" goto set_no_install
echo Unknown option: %1
exit /b 1
:set_clean
set CLEAN=1
shift /1
goto parse
:set_no_install
set NO_INSTALL=1
shift /1
goto parse
:configure
pushd "%~dp0" || exit /b 1
if "%CLEAN%"=="1" goto clean
where clang >nul 2>nul
if not errorlevel 1 goto clang
where cl.exe >nul 2>nul
if not errorlevel 1 goto msvc
if exist "%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" goto msvc
where gcc >nul 2>nul
if not errorlevel 1 goto gcc
echo No suitable C compiler found (clang, cl.exe, or gcc required).
set RESULT=1
goto done
:clang
clang -std=c99 -O2 -DWIN32_LEAN_AND_MEAN -DNOMINMAX -o "%TOOL_NAME%.exe" %SOURCE_FILES% %LIBS%
goto compiled
:msvc
where cl.exe >nul 2>nul
if not errorlevel 1 goto msvc_build
for /f "usebackq tokens=*" %%I in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSINSTALL=%%I"
if not defined VSINSTALL (
    echo Visual Studio C++ Build Tools could not be located.
    set RESULT=1
    goto done
)
call "%VSINSTALL%\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 (
    echo Failed to initialize the Visual Studio compiler environment.
    set RESULT=1
    goto done
)
:msvc_build
cl.exe /nologo /std:c17 /O2 /DWIN32_LEAN_AND_MEAN /DNOMINMAX "/Fe:%TOOL_NAME%.exe" %SOURCE_FILES% /link %MSVC_LIBS%
goto compiled
:gcc
gcc -std=c99 -O2 -DWIN32_LEAN_AND_MEAN -DNOMINMAX -o "%TOOL_NAME%.exe" %SOURCE_FILES% %LIBS%
:compiled
set RESULT=%errorlevel%
if not "%RESULT%"=="0" goto done
echo [%TOOL_NAME%] Build successful: %TOOL_NAME%.exe
if "%NO_INSTALL%"=="1" goto done
if not exist "..\..\bin" mkdir "..\..\bin"
copy /y "%TOOL_NAME%.exe" "..\..\bin\%TOOL_NAME%.exe" >nul
set RESULT=%errorlevel%
if "%RESULT%"=="0" echo [%TOOL_NAME%] Installed to ..\..\bin\%TOOL_NAME%.exe
goto done
:clean
del /q *.obj *.o "%TOOL_NAME%.exe" *.pdb *.ilk 2>nul
set RESULT=0
:done
popd
exit /b %RESULT%
