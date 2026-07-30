@echo off
setlocal
cd /D "%~dp0"

:: -- unpack arguments
for %%a in (%*) do set "%%a=1"
if not "%release%"=="1" set debug=1

set auto_compile_flags=
if "%asan%"=="1" set auto_compile_flags=-fsanitize=address && echo [asan enabled]

:: NOTE: el runtime de asan necesita la CRT por defecto, no se puede excluir libcmt
set release_crt_flags=-Wl,/NODEFAULTLIB:libcmt -lmsvcrt
if "%asan%"=="1" set release_crt_flags=

del /q vkda.exe vkda.pdb 2>nul

:: NOTE: se genera a un temporal y solo se mueve si el script termina bien, porque
:: font_data.gen.c esta en el repo y una redireccion directa lo truncaria al fallar
echo [codegen] font splines
python scripts\ttf_2_c.py data\ComicShannsMono-Regular.ttf > code\fnt\font_data.gen.c.tmp
if errorlevel 1 (
	echo ttf_2_c.py failed
	del /q code\fnt\font_data.gen.c.tmp 2>nul
	exit /b 1
)
move /y code\fnt\font_data.gen.c.tmp code\fnt\font_data.gen.c >nul

if "%release%"=="1" (
	echo [clang] building release
    clang %CFLAGS% %auto_compile_flags% -Os -Wall -Wextra -std=c11 ^
        -fno-asynchronous-unwind-tables -fno-ident -Wno-unused -Wno-initializer-overrides ^
        -DVKDA_WIN -DVKDA_SW_R ^
        -DUNICODE -D_UNICODE ^
        -lkernel32 -luser32 -lgdi32 -lwinmm %release_crt_flags% ^
        -Wl,/SUBSYSTEM:WINDOWS,/ENTRY:mainCRTStartup,/OPT:REF,/OPT:ICF ^
        code/vkda/vkda.c -o vkda.exe || exit /b 1
) else (
	echo [clang] building debug
    clang %CFLAGS% %auto_compile_flags% -g -Wall -Wextra -std=c11 ^
		-Wno-unused -Wno-initializer-overrides ^
        -DVKDA_WIN -DVKDA_SW_R ^
        -DUNICODE -D_UNICODE ^
        -DDEBUG ^
        -lkernel32 -luser32 -lgdi32 -lwinmm ^
        -Wl,/SUBSYSTEM:WINDOWS,/ENTRY:mainCRTStartup,/DEBUG,/PDB:vkda.pdb ^
        code/vkda/vkda.c -o vkda.exe || exit /b 1
)

if "%asan%"=="1" call :copy_asan_runtime
goto :eof

:copy_asan_runtime
for /f "delims=" %%c in ('where clang') do set clang_exe=%%c
for %%c in ("%clang_exe%") do set llvm_root=%%~dpc..
for /f "delims=" %%d in ('dir /b /s "%llvm_root%\lib\clang\clang_rt.asan_dynamic-x86_64.dll" 2^>nul') do copy /y "%%d" . >nul
if not exist clang_rt.asan_dynamic-x86_64.dll echo [asan] no se encontro clang_rt.asan_dynamic-x86_64.dll, el exe no arrancara
goto :eof
