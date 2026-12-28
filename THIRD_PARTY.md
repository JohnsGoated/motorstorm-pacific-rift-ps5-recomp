# Parts from other projects

Downloaded by `build.sh` at fixed versions, not copied here: motorstorm-apocalypse-pc, motorstorm-pacific-rift-pc and ps3recomp (MIT), PS5_Vulkan, PS5_PayloadSDK and the PS5 Payload SDK (GPL-3.0-or-later), PS5_Mesa / Mesa (MIT and others), glslang (BSD-3-Clause and others), FFmpeg 6.1.1 (LGPL-2.1-or-later, only the decoders for the game's videos), zlib (zlib licence). The finished `eboot.bin` contains them.

## motorstorm-apocalypse-pc

`toolkit/port.patch` and `toolkit/ps3recomp.patch` change it.

```
MIT License

Copyright (c) 2026 the motorstorm-apocalypse-recomp contributors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## motorstorm-pacific-rift-pc

Its hooks for this game (`port_patches.cpp`) and some of its toolkit changes are in `toolkit/port.patch` and `toolkit/ps3recomp.patch`.

```
MIT License

Copyright (c) 2026 the motorstorm-pacific-rift-pc contributors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## ps3recomp

`toolkit/ps3recomp.patch` changes the PC port's copy of it.

```
MIT License

Copyright (c) 2026 Ned Heller / sp00nznet

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## minimp3

`port/minimp3.h`, unchanged, from https://github.com/lieff/minimp3. Its author gave it to the public domain (CC0 1.0).

## RecompTrophy

`port/trophy_progress.c` is copied from https://github.com/cptlamarca/RecompTrophy (commit f78630c, GPL-3.0), with one fix: the set's extra groups are cleared, not copied from the other game. `port/trophy_relay.c` and `port/ps5_trophies.c` are written after its `relay.c`, `watcher.c` and trophy set tools. What it knows about the console's trophy file comes from Trophy Manager (https://github.com/kauansilvalopes/trophy). The licence text is in `LICENSE`.
