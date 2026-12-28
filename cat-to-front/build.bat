@echo off
REM Optional MSVC build on Windows (x64 Native Tools Command Prompt). Output: CatToFront.dll
cl /LD /O2 /MT /GS- /W3 /D_CRT_SECURE_NO_WARNINGS /TC src\main.c src\front_logic.c /Fe:CatToFront.dll
del /Q *.obj CatToFront.lib CatToFront.exp 2>nul
