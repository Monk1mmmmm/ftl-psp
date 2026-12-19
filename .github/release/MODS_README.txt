Mods (optional)
===============

Put Slipstream mods (.ftl or .zip files, the kind the Slipstream Mod Manager installs) in this
folder, then run convert.bat / convert.sh again. They are built into FTLPSP.PAK.

Load order is file name order. To change it, rename the files: 01_first.ftl, 02_second.ftl, ...
An unpacked mod folder works too.

Not supported: mods that need Hyperspace (Multiverse, Fishier Than Light, Forgemaster and others).
Hyperspace changes the PC game program itself. The converter names such mods and stops; take them
out of this folder and convert again.

The PSP port plays mods with its own engine: content that needs a game feature the port doesn't
have yet does nothing. To check mods without converting:  python tools/mods.py check mods/*
