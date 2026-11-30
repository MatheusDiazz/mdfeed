# mdfeed

mdfeed is a C++20 MiniITCH feed handler project for x86-64 Linux. The current skeleton
contains shared interfaces, a wire specification, and build and test presets.

Requires CMake 3.20 or later, Ninja, and GCC 11 or Clang 14 or later. CMake uses an
installed GoogleTest when available.

```sh
cmake --preset release
cmake --build --preset release
ctest --preset release
cmake --preset asan
cmake --build --preset asan
ctest --preset asan
```
