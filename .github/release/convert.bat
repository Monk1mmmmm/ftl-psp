@echo off
rem Makes FTLPSP.PAK from your own FTL install. Usage: convert.bat ["path\to\ftl.dat"]
rem Needs Python 3.10+ (python.org). Output: output\FTLPSP.PAK, a copy of the game exe, and (with
rem EBOOT.PBP in this folder, as in the release zip) output\EBOOT.PBP with the XMB icon and background.
setlocal
cd /d "%~dp0"
set "DAT=%~1"
if "%DAT%"=="" set "DAT=C:\Program Files (x86)\Steam\steamapps\common\FTL Faster Than Light\ftl.dat"
if not exist "%DAT%" (echo ftl.dat not found: "%DAT%" & echo Usage: convert.bat "path\to\ftl.dat" & exit /b 1)
if not exist .venv\Scripts\python.exe (
  py -3 -m venv .venv 2>nul || python -m venv .venv || (echo Python 3.10+ is required & exit /b 1)
)
.venv\Scripts\python.exe -m pip install -q -r requirements.txt || exit /b 1
if not exist output mkdir output
rem Mods: every .ftl / .zip in the mods folder, in file name order (see mods\README.txt).
set "MODS="
if exist mods\ set "MODS=--mods-dir mods"
.venv\Scripts\python.exe -I tools\convert.py --ftl-dat "%DAT%" --out output\FTLPSP.PAK %MODS% || exit /b 1
for %%F in ("%DAT%") do set "GAMEDIR=%%~dpF"
if exist "%GAMEDIR%FTLGame.exe" copy /y "%GAMEDIR%FTLGame.exe" output\ >nul
echo.
if exist output\EBOOT.PBP (
  echo Done. Copy everything in output ^(EBOOT.PBP, FTLPSP.PAK, FTLGame.exe^) to ms0:/PSP/GAME/FTLPSP/.
) else (
  echo Done. Copy output\FTLPSP.PAK and output\FTLGame.exe to ms0:/PSP/GAME/FTLPSP/ next to EBOOT.PBP.
)
