#!/bin/sh
# uso: ./build.sh  -> regenera o C e compila em paralelo (teste em Linux)
set -e
cd "$(dirname "$0")"
rm -rf out; python3 lift.py orig.exe orig.asm out | head -1
cp runtime/recomp.h runtime/shim.h runtime/runtime.c out/
cd out
ls gen_funcs_*.c gen_table.c gen_imports.c runtime.c | xargs -P 8 -I{} gcc -O0 -w -I. -c {} -o {}.o
gcc -o htruck_linux *.o -lm
