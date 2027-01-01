# MotorStorm: Pacific Rift for PS5 (unofficial recompilation)

MotorStorm: Pacific Rift (PS3, 2008) as a native program for a jailbroken PS5, with 60 pictures a second in 4K. It is not an emulator. The game's PowerPC and SPU code is translated to C and C++ ahead of time and compiled for the PS5. It is built on two Linux PC ports, [motorstorm-pacific-rift-pc](https://github.com/millennium-h4x0r/motorstorm-pacific-rift-pc) and [motorstorm-apocalypse-pc](https://github.com/millennium-h4x0r/motorstorm-apocalypse-pc), and the [ps3recomp](https://github.com/sp00nznet/ps3recomp) toolkit.

**No game files are included.** You need your own copy of the European disc, BCES00129. This is a fan project and has nothing to do with Sony Interactive Entertainment or Evolution Studios.

## What works

- Menus, videos, music, sound, saving, controller and Free-Play races
- The game's 50 trophies go into the PS5's own trophy list (see [Trophies](#trophies))
- 60 pictures a second in races. The game itself works out 30 a second, as on the PS3. The other half are made in between, by drawing the scene again with the camera and everything in it moved halfway. Steering responds as it does at 30
- The 3D picture is drawn at 3840x2160; the PS3 drew up to 1280x720 and made it smaller in busy scenes

Tested so far on one PS5 with firmware 12.40. What to expect:

- Only some of the tracks have been raced so far. If one gives you trouble, please open an issue and say which
- An object can show up a moment late the first time you see it, while its shaders are made in the background
- Split-screen hasn't been tested on the PS5. Online play doesn't work

## What you need

- A jailbroken PS5 that runs homebrew apps from `/data/homebrew/`, with about 12 GB free
- The European disc, **BCES00129 version 01.00**, as a decrypted `.iso` or a folder with `PS3_GAME` in it (one that RPCS3 can start). Other editions and the game's updates don't work
- On a PC: Python 3.8 or newer, and [RPCS3](https://rpcs3.net) with the PS3 firmware installed. RPCS3 decrypts the game's program, and the game loads fonts, certificates and its music decoder from the firmware

## Install

1. Download the zip from the latest release and unpack it.
2. In the unpacked folder, run this with your own paths:

   ```
   python setup.py PPSA30485 "D:\MotorStorm Pacific Rift.iso" "D:\rpcs3"
   ```

   It checks that it's the right game, copies about 11 GB into the `PPSA30485` folder and makes the home screen pictures from the ones on your disc.
3. Copy the `PPSA30485` folder to `/data/homebrew/` on the PS5 and start the game from the home screen. If the tile doesn't show up with ShadowMount+, it looked before the copy was finished: open its page (`http://<PS5 address>:10101`), tick the option to reset attempts and scan again.

The release itself comes with a plain icon, because the game's artwork can't be shared. The PS5 keeps the icon it saw when the game was added, so if the plain one shows, delete the tile and add the game again.

If you installed the app from a store on the PS5, you still need the game's files: do the same steps on a PC and copy the finished `PPSA30485` folder over the installed one.

To update, copy the new files over the old ones, but keep your own `sce_sys` folder. Your saves are in `PPSA30485/user`.

Settings are in `PPSA30485/ms-env.txt`: `PS3RECOMP_RES_SCALE=2` draws for 1440p instead of 4K, `PS3RECOMP_FI=0` turns the pictures in between off.

After `setup.py` the folder holds the game's files, so don't pass it on.

## Trophies

At start-up the game makes a PS5 trophy set from the one on your disc. A game may not write to the console's trophy storage itself, so it sends a small helper program to the payload loader on port 9021 (elfldr). The helper adds two folders for this game and ends:

- `/user/trophy2/nobackup/conf/NPWR99214_00`
- `/user/home/<your user>/trophy2/nobackup/data/NPWR99214_00`

It reads the trophy file of another PS5 game on your account as a pattern and changes nothing in it, so your account needs at least one PS5 game with trophies. Without that or without the loader, you get a plain notification instead. Earned trophies are also kept in the app's own folder.

So far the set shows up in the PS5's trophy list, and the trophy message was checked with the same code in the Apocalypse port. An unlock during play hasn't been checked yet. The trophies aren't real PSN trophies and this hasn't been tried on a console that is signed in to PSN, so stay offline. `MS_NATIVE_TROPHIES=0` in `ms-env.txt` turns it off, and deleting the two folders removes the game from the list.

## Build it yourself

You need Ubuntu 24.04 (WSL is fine), about 15 GB of space, 12 to 16 GB of free memory (WSL only gets half of the PC's memory unless you change it), and your own copy of the game. The game's translated code is made on your machine and is not in this repository.

```bash
sudo ./build.sh packages
./build.sh deps                    # pinned versions of everything below, 15 to 20 minutes
rpcs3 --decrypt PS3_GAME/USRDIR/EBOOT.BIN        # on a copy of the file
./build.sh lift EBOOT.elf
./build.sh compile
./build.sh package                 # work/dist/PPSA30485, then setup.py as above
```

| Folder | What's in it |
|---|---|
| `toolkit/` | the changes to the Apocalypse PC port and its copy of ps3recomp: this game's hooks, the pictures in between, 4K drawing, memory, speed |
| `lift/` | fits the translated code to the PS5, and reads the disc |
| `port/` | the PS5 side: start-up, threads, memory, screen, sound and controller, and the MP3 decoder |

## Credits

- [motorstorm-pacific-rift-pc](https://github.com/millennium-h4x0r/motorstorm-pacific-rift-pc) and [motorstorm-apocalypse-pc](https://github.com/millennium-h4x0r/motorstorm-apocalypse-pc) by millennium-h4x0r: the PC ports this is built on. Most of the work of getting the game to run is theirs
- [ps3recomp](https://github.com/sp00nznet/ps3recomp) by sp00nznet and contributors: the recompiler and the PS3 system libraries
- [PS5_Vulkan](https://github.com/mihawk-99/PS5_Vulkan), PS5_Mesa and PS5_PayloadSDK by mihawk-99: the Vulkan driver and platform layer
- [PS5 Payload SDK](https://github.com/ps5-payload-dev/sdk) by John Törnblom and contributors, and BlackBearReloaded's PS5 native app start-up code
- [RecompTrophy](https://github.com/cptlamarca/RecompTrophy) by lamarking: how to put trophies into the PS5's own trophy list
- [minimp3](https://github.com/lieff/minimp3) by lieff: the music decoder
- Mesa, glslang, FFmpeg and zlib

The port was made with Claude Code.

## Licence

GPL-3.0-or-later (see `LICENSE`), because the PS5 program is linked with GPL code. Parts from other projects keep their own licences, see `THIRD_PARTY.md`. None of this covers the game: MotorStorm: Pacific Rift, its code and its data belong to their owners.
