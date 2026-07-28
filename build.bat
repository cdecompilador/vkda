@echo off

rm vulkan_drawing_app.exe
rm vulkan_drawing_app.pdb

echo [codegen] font splines
python scripts\ttf_2_c.py data\ComicShannsMono-Regular.ttf > code\render\comic_sans_font.gen.c

echo [fwd] generating forward declarations
third_party\fwd.exe code\vkda\vkda.c code\vkda\win32_vkda.c code\os\os.c code\base\base.c code\render\render.c code\render\sw_render.c code\render\win32_render.c code\fnt\font.c code\draw\draw.c > code\fwd.h
if errorlevel 1 (
	echo fwd.exe failed
	exit /b 1
)

if "%1"=="release" (
	echo [clang] building release
    clang %CFLAGS% -Os -Wall -Wextra -std=c11 ^
        -fno-asynchronous-unwind-tables -fno-ident -Wno-unused ^
        -DVKDA_WIN -DVKDA_SW_R ^
        -DUNICODE -D_UNICODE ^
        -lkernel32 -luser32 -lgdi32 -lwinmm -Wl,/NODEFAULTLIB:libcmt -lmsvcrt ^
        -Wl,/SUBSYSTEM:WINDOWS,/ENTRY:mainCRTStartup,/MERGE:.rdata=.text,/MERGE:.pdata=.text,/OPT:REF,/OPT:ICF ^
        code/vkda/vkda.c -o vkda.exe
) else (
	echo [clang] building debug
    clang %CFLAGS% -g -Wall -Wextra -std=c11 ^
		-Wno-unused ^
        -DVKDA_WIN -DVKDA_SW_R ^
        -DUNICODE -D_UNICODE ^
        -lkernel32 -luser32 -lgdi32 -lwinmm ^
        -Wl,/SUBSYSTEM:WINDOWS,/ENTRY:mainCRTStartup,/DEBUG,/PDB:vkda.pdb ^
        -DDEBUG ^
        code/vkda/vkda.c -o vkda.exe
)
