FTL-PSP - put this folder at ms0:/PSP/GAME/FTLPSP/ (memory stick root /PSP/GAME/FTLPSP/).

The EBOOT.PBP here has no XMB icon or background (they would be game art). The converter
writes a copy that has them, made from your own game files: use that one instead.

It also needs, in the same folder:
  FTLPSP.PAK   - made by the converter (separate download) from your own copy of FTL
  FTLGame.exe  - the game executable from the same install the PAK was made from
                 (or FTL from a Linux / macOS install; keep the file name the converter saw)

Target: any PSP with custom firmware. PSP-1000 (32 MB) works in emulation, untested on hardware.
