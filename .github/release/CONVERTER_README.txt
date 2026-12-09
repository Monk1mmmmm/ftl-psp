FTL-PSP asset converter
=======================

Turns the ftl.dat of YOUR OWN copy of FTL: Faster Than Light (1.6.x, Advanced Edition) into
FTLPSP.PAK, the data file the PSP build reads. No game data ships with FTL-PSP.

Requirements: Python 3.10+ (Windows: python.org installer). Pillow and numpy are installed
automatically into a local .venv on first run.

Windows:  double-click convert.bat (uses the default Steam install), or
          convert.bat "D:\Games\FTL\ftl.dat"
Linux:    ./convert.sh "/path/to/FTL Faster Than Light/ftl.dat"
macOS:    the data file is inside the app bundle (FTL.app/Contents/Resources/ftl.dat);
          pass the game binary with --game-exe if it is not found automatically.

Output (folder "output"): FTLPSP.PAK (~160 MB) and a copy of the game executable.
Copy both to ms0:/PSP/GAME/FTLPSP/ next to EBOOT.PBP. The game checks at start that the
executable matches the one the PAK was made from.

Options: run tools/convert.py --help (e.g. --audio-rate 44100, --no-music).
