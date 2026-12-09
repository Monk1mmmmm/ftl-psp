#!/bin/sh
# Packages the asset converter: Python sources, the audio helper prebuilt for Linux and Windows
# (plus its C sources as a fallback), launch scripts. Usage: package_converter.sh OUTDIR
set -eu
out="$1/ftlpsp-converter"
rm -rf "$out"; mkdir -p "$out/tools/native" "$out/src/third_party" "$out/src/audio"
cp tools/*.py "$out/tools/"
cp tools/native/ftlaudio.c "$out/tools/native/"
cp src/third_party/stb_vorbis.c "$out/src/third_party/"
cp src/audio/ima_adpcm.h "$out/src/audio/"
cc -O2 -shared -fPIC -fvisibility=hidden -o "$out/tools/libftlaudio.so" tools/native/ftlaudio.c -lm
x86_64-w64-mingw32-gcc -O2 -shared -static-libgcc -o "$out/tools/ftlaudio.dll" tools/native/ftlaudio.c -lm
cp .github/release/convert.bat .github/release/convert.sh .github/release/CONVERTER_README.txt "$out/"
chmod +x "$out/convert.sh"
printf 'Pillow>=10\nnumpy>=1.24\n' > "$out/requirements.txt"
