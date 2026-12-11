cmake_minimum_required(VERSION 3.16)
project(HTruckRecomp C)
# Compilador: MinGW-w64 (gcc) ou clang. Precisa de extensoes GNU (may_alias, _Thread_local).
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_FLAGS_RELEASE "-O1")      # -O1: compila bem mais rapido que -O2 com 4k funcoes geradas
file(GLOB GEN_SRC ${CMAKE_SOURCE_DIR}/out/gen_funcs_*.c)
add_executable(htruck_recomp
  ${CMAKE_SOURCE_DIR}/runtime/runtime.c
  ${CMAKE_SOURCE_DIR}/runtime/winshim.c
  ${CMAKE_SOURCE_DIR}/out/gen_table.c
  ${CMAKE_SOURCE_DIR}/out/gen_imports.c
  ${GEN_SRC})
target_include_directories(htruck_recomp PRIVATE ${CMAKE_SOURCE_DIR}/runtime ${CMAKE_SOURCE_DIR}/out)
target_compile_options(htruck_recomp PRIVATE -w)
if(WIN32)
  target_link_libraries(htruck_recomp PRIVATE user32 gdi32 winmm ole32 advapi32)
  # a imagem do guest ocupa 0x400000; o exe nativo deve ficar fora da faixa baixa
  # build de 32 bits: exe longe de 0x400000; use um toolchain i686 (ou -DCMAKE_C_FLAGS=-m32)
  target_compile_options(htruck_recomp PRIVATE -m32 -msse2 -mfpmath=sse -mstackrealign)
  target_link_options(htruck_recomp PRIVATE -m32 -Wl,--image-base,0x10000000 -Wl,--disable-dynamicbase -Wl,--disable-high-entropy-va)
else()
  target_link_libraries(htruck_recomp PRIVATE m)
endif()
