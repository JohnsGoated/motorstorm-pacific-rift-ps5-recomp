#!/usr/bin/env bash
# MotorStorm: Pacific Rift for PS5: builds eboot.bin from your own copy of the game. Runs on Ubuntu 24.04 (WSL works). Nothing from the game is in this repository.
#
#   ./build.sh packages             what apt has to install (needs root)
#   ./build.sh deps                 fetches and builds the pinned tools: the two PC ports, their toolkit, PS5 SDK, Vulkan driver, glslang, FFmpeg
#   ./build.sh lift <EBOOT.elf>     translates the game's program; EBOOT.elf comes from:  rpcs3 --decrypt EBOOT.BIN
#   ./build.sh compile              compiles and links  -> $WORK/eboot.bin
#   ./build.sh package              puts the app together, without any game file -> $WORK/dist
#
# WORK (default ./work) holds everything that is made: about 15 GB. $WORK/recomp, spu, mspr/work and build hold the game's translated program.
# JOBS: compilers at a time (default: what the memory allows, 2.5 GB each).
set -euo pipefail
here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd); WORK=$(realpath -m "${WORK:-$here/work}")
mem=$(( $(awk '/^MemAvailable/{print $2}' /proc/meminfo) / 2500000 )); JOBS=${JOBS:-$(( mem < 1 ? 1 : mem < $(nproc) ? mem : $(nproc) ))}
export PATH=/usr/lib/llvm-18/bin:$PATH LLVM_CONFIG=/usr/lib/llvm-18/bin/llvm-config
MSA=$WORK/msa KIT=$WORK/msa/ps3recomp RIFT=$WORK/mspr VK=$WORK/deps/PS5_Vulkan SDK=$WORK/deps/PS5_Vulkan/.deps/native/ps5-payload-sdk GL=$WORK/deps/glslang-ps5 FF=$WORK/deps/ffmpeg-ps5
MSA_REV=946d085807a0f021290268fd6aeb435db5d016ab RIFT_REV=5f3c09dcc5b4ad4af6bb90b4aa5fda0df64ba497 VK_REV=7f492b4c6f67a4e8c8c67a4272cfeef22abea9cc MESA_REV=1ba9874f478657ccf6da72ce55f0260164cc0bd0 SDK_REV=b83202be73e930050e00de0f1b4d9ec46c0391bf GL_TAG=15.1.0
FF_SHA=8684f4b00f94b85461884c3719382f1261f0d9eb3d59640a1f4ac0873616f968
say() { printf '[%s] %s\n' "$(date +%T)" "$*"; }
die() { echo "$*" >&2; exit 1; }
quiet() { local log=$WORK/logs/$1.log; shift; mkdir -p "$WORK/logs"; "$@" > "$log" 2>&1 < /dev/null || { tail -n 30 "$log" >&2; die "failed, the whole log is $log"; }; }
pin() { # <folder> <url> <commit>
    [ "$(git -C "$1" rev-parse HEAD 2>/dev/null || true)" = "$3" ] && return; rm -rf "$1"; git init -q "$1"; git -C "$1" remote add origin "$2"; git -C "$1" -c advice.detachedHead=false fetch -q --depth 1 origin "$3"; git -C "$1" -c advice.detachedHead=false checkout -q FETCH_HEAD; }

packages() { apt-get install -y --no-install-recommends clang-18 lld-18 llvm-18 llvm-18-dev git wget curl unzip xz-utils make cmake ninja-build python3 python3-venv python3-mako python3-yaml bison flex pkg-config glslang-tools zlib1g-dev rsync; }

deps() {
    mkdir -p "$WORK/deps"
    say "PC ports and toolkit"; pin "$RIFT" https://github.com/millennium-h4x0r/motorstorm-pacific-rift-pc.git $RIFT_REV
    if ! [ -f "$KIT/.ps5-patched" ]; then
        pin "$MSA" https://github.com/millennium-h4x0r/motorstorm-apocalypse-pc.git $MSA_REV; quiet msa-setup "$MSA/scripts/setup.sh"
        git -C "$KIT" apply --whitespace=nowarn "$here/toolkit/ps3recomp.patch"; git -C "$MSA" apply --whitespace=nowarn "$here/toolkit/port.patch"; touch "$KIT/.ps5-patched"; fi
    say "PS5 SDK and Vulkan driver"; pin "$VK" https://github.com/mihawk-99/PS5_Vulkan.git $VK_REV; pin "$WORK/deps/PS5_PayloadSDK" https://github.com/mihawk-99/PS5_PayloadSDK.git $SDK_REV
    find "$VK/tools" "$VK/tooling" -type f \( -name '*.sh' -o -name 'prospero*' -o -path '*/radv/*' \) -exec chmod +x {} +   # some come without the mark
    [ -x "$SDK/bin/prospero-lld" ] || quiet sdk "$VK/tools/setup-native-dependencies.sh"
    if ! [ -f "$VK/.deps/native/radv-release/lib/libvulkan_radeon.ps5.a" ]; then
        pin "$WORK/deps/PS5_Mesa" https://github.com/mihawk-99/PS5_Mesa.git $MESA_REV; local V=$WORK/deps/venv/bin
        [ -x "$V/meson" ] || { python3 -m venv --system-site-packages "$WORK/deps/venv"; quiet meson "$V/pip" install 'meson>=1.6,<1.10'; }
        # with another LLVM installed beside version 18, meson would take the newer one
        printf "[binaries]\nllvm-config = '%s'\n" "$LLVM_CONFIG" > "$WORK/deps/llvm18.ini"
        printf '#!/bin/bash\nif [ "$1" = setup ]; then shift; exec "%s/meson" setup --native-file "%s" "$@"; fi\nexec "%s/meson" "$@"\n' "$V" "$WORK/deps/llvm18.ini" "$V" > "$WORK/deps/meson18"; chmod +x "$WORK/deps/meson18"
        MESON=$WORK/deps/meson18 quiet radv bash -c "cd '$VK' && tools/build-radv.sh release"; fi
    [ -f "$VK/build/host/ps5-native-tool" ] || { quiet libc bash "$VK/tools/rebuild-libc.sh"; mkdir -p "$VK/build/host"; cp "$VK/build/runtime-shim/ps5-native-tool" "$VK/build/host/"; }
    say "glslang"; if ! [ -d "$GL" ]; then rm -rf "$WORK/deps/glslang"; git clone -q --depth 1 -b $GL_TAG -c advice.detachedHead=false https://github.com/KhronosGroup/glslang.git "$WORK/deps/glslang"
        PS5_PAYLOAD_SDK=$SDK quiet glslang-cfg cmake -S "$WORK/deps/glslang" -B "$WORK/deps/glslang/b" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$SDK/toolchain/prospero.cmake" -DCMAKE_BUILD_TYPE=Release -DENABLE_GLSLANG_BINARIES=OFF -DGLSLANG_TESTS=OFF -DENABLE_OPT=OFF -DBUILD_SHARED_LIBS=OFF -DENABLE_HLSL=ON
        PS5_PAYLOAD_SDK=$SDK quiet glslang cmake --build "$WORK/deps/glslang/b" -j "$JOBS"; cmake --install "$WORK/deps/glslang/b" --prefix "$GL" > /dev/null; fi
    say "FFmpeg (only what the game's videos use)"; [ -f "$FF/lib/libavcodec.a" ] || ffmpeg
    say "deps ready"; }

ffmpeg() {
    local t=$WORK/deps/ffmpeg-6.1.1.tar.xz; [ -f "$t" ] || wget -q -O "$t" https://ffmpeg.org/releases/ffmpeg-6.1.1.tar.xz; echo "$FF_SHA  $t" | sha256sum -c --quiet || die "the FFmpeg download is not the expected file"
    rm -rf "$WORK/deps/ffmpeg-6.1.1"; tar -xJf "$t" -C "$WORK/deps"
    # the SDK's compiler script without the llvm-config call it makes every time (configure runs it hundreds of times)
    cat > "$WORK/deps/ffcc.sh" <<W
#!/bin/bash
L="$SDK/target/lib/crt1.o -lc -lkernel_web -lSceLibcInternal -lSceNet"; T=""
for a in "\$@"; do case "\$a" in -c|-E|-S|-M|-MM) L="";; -nostdlib|-nodefaultlibs) L="";; -*) ;; *) T=1;; esac; done
[ -z "\$T" ] && L=""
exec $SDK/bin/clang --start-no-unused-arguments -target x86_64-sie-ps5 -fvisibility-nodllstorageclass=default -isysroot $SDK -isystem $SDK/target/include -L $SDK/target/lib -fno-stack-protector -fno-plt -femulated-tls -fdenormal-fp-math=ieee --end-no-unused-arguments "\$@" --start-no-unused-arguments --sysroot $SDK \$L --end-no-unused-arguments
W
    chmod +x "$WORK/deps/ffcc.sh"
    (cd "$WORK/deps/ffmpeg-6.1.1"; export PATH=$SDK/bin:$PATH
     quiet ffmpeg-cfg ./configure --prefix="$FF" --enable-cross-compile --target-os=freebsd --arch=x86_64 --cc="$WORK/deps/ffcc.sh" --ar="$SDK/bin/prospero-ar" --ranlib="$SDK/bin/prospero-ranlib" --nm="$SDK/bin/prospero-nm" --strip="$SDK/bin/prospero-strip" \
        --disable-everything --enable-decoder=mpeg2video,mpeg1video,mpeg4,ac3,mp3float --enable-parser=mpegvideo,mpeg4video,ac3,mpegaudio --disable-programs --disable-doc --disable-avdevice --disable-avformat --disable-swresample --disable-swscale --disable-avfilter --disable-network --disable-x86asm --disable-debug --enable-static --disable-shared --pkg-config=false
     quiet ffmpeg make -j "$JOBS"; quiet ffmpeg-install make install); }

lift() {
    [ -f "${1:-}" ] || die "usage: ./build.sh lift <EBOOT.elf>"; case $(sha256sum "$1" | cut -c1-64) in bbb7fe2545e54847483439f59cda54e907db23a111d7afe9a1b655624886b287) ;; *) die "this is not the decrypted program of BCES00129, version 01.00";; esac
    local elf O=$WORK/lifted PY=$MSA/.venv/bin/python; elf=$(realpath "$1"); rm -rf "$O" "$WORK/recomp" "$WORK/spu" "$WORK/build" "$RIFT/work/port/spu"; mkdir -p "$O"; cp "$elf" "$O/EBOOT.elf"
    say "translating the main program"; quiet loader "$PY" "$KIT/tools/ppu_loader.py" "$O/EBOOT.elf" -o "$O"
    quiet lift "$PY" "$KIT/tools/ppu_lifter.py" "$O/EBOOT.elf" --functions "$O/EBOOT.functions.json" --hle-stubs "$O/EBOOT.imports.json" --code-end 0xcc0ddc --local-regs --local-fprs --local-vrs --fast-mm --coh-bytemap --stack-fast --lean-fp --split-xer --chunks 140 --jobs 1 --output "$O/recomp"
    say "translating the SPU programs"; (cd "$RIFT"; PYTHON=$PY PS3RECOMP_DIR=$KIT PS3_DEV_FLASH=$WORK/no-firmware quiet lift-spu work/tools/lift_spu.sh "$O/EBOOT.elf")     # no firmware code gets in, see port/fw_mp3.c
    say "fitting it to the PS5"; quiet hooks python3 "$here/lift/hooks.py" "$RIFT" "$O/recomp"; quiet shrink python3 "$here/lift/shrink.py" "$O/recomp" "$WORK/recomp"; quiet ps5-code python3 "$here/lift/ps5_code.py" "$WORK/recomp" "$RIFT/work/port/spu" "$WORK/spu"
    rm -rf "$O"; say "translated: $(ls "$WORK/recomp" | wc -l) files, $(du -sh "$WORK/recomp" | cut -f1)"; }

compile() {
    [ -f "$WORK/spu/sources.cmake" ] || die "run ./build.sh lift first"; export PS5_PAYLOAD_SDK=$SDK; local P=$WORK/port B=$WORK/build F
    mkdir -p "$P"; rsync -rc --delete "$here/port/" "$P/"; chmod +x "$P/launch.sh"
    export RACE_PROFILE=$WORK/race.profdata      # the profile names files by their place
    xz -dc "$here/profile/runtime.proftext.xz" | sed "s#^@MSA@#$MSA#" > "$WORK/race.proftext"; llvm-profdata merge -o "$RACE_PROFILE.new" "$WORK/race.proftext"; rm "$WORK/race.proftext"; cmp -s "$RACE_PROFILE.new" "$RACE_PROFILE" && rm "$RACE_PROFILE.new" || mv "$RACE_PROFILE.new" "$RACE_PROFILE"
    F="-Xclang -triple -Xclang x86_64-unknown-freebsd9 -D__PROSPERO__=1 -D__SCE__=1 -fshort-wchar -fomit-frame-pointer -include $P/include/ps5_compat.h -I$P/include -march=znver2 -ffp-contract=off -fno-stack-protector"
    [ -f "$B/build.ninja" ] || quiet cmake "$SDK/bin/prospero-cmake" -S "$MSA/work/port" -B "$B" -G Ninja -DCMAKE_BUILD_TYPE=Release -DPS3RECOMP_DIR="$KIT" -DRECOMP_DIR="$WORK/recomp" -DSPU_DIR="$WORK/spu" -DPORT_EXTRA_SOURCES="$P/fw_mp3.c" \
        -DPS3RECOMP_NO_SDL2=ON -DPS3RECOMP_NO_UI=ON -DPS3RECOMP_RSX_VULKAN=ON -DPS3RECOMP_BUILD_TESTS=OFF -DPS3RECOMP_FFMPEG_RUNTIME=ON -DPS3RECOMP_FFMPEG_INCLUDE_DIR="$FF/include" -DPS3RECOMP_VULKAN_INCLUDE_DIR="$VK/.deps/native/radv-release/include" \
        -Dglslang_DIR="$GL/lib/cmake/glslang" -DCMAKE_FIND_ROOT_PATH_MODE_PACKAGE=BOTH -DPython3_EXECUTABLE="$MSA/.venv/bin/python" -DPORT_SPU_MARCH= -DPORT_PPU_MARCH= \
        -DCMAKE_C_COMPILER_LAUNCHER="$P/launch.sh" -DCMAKE_CXX_COMPILER_LAUNCHER="$P/launch.sh" "-DCMAKE_C_FLAGS=$F" "-DCMAKE_CXX_FLAGS=$F" "-DCMAKE_C_FLAGS_RELEASE=-O2 -DNDEBUG" "-DCMAKE_CXX_FLAGS_RELEASE=-O2 -DNDEBUG"
    say "compiling, $JOBS at a time (the PC port's own last link step can't work for a PS5 and is ignored)"; nice ninja -C "$B" -j "$JOBS" -k 0 MotorStormRecomp > "$WORK/logs/compile.log" 2>&1 < /dev/null || true
    if grep -E '(^|[^a-z])error:|Killed' "$WORK/logs/compile.log" | grep -vE 'undefined|ld\.lld|prospero-lld|linker command' | head -n 20 | grep .; then die "compile errors, see $WORK/logs/compile.log (out of memory? try JOBS=2)"; fi
    link; }

link() {
    local L=$WORK/link T=$VK/build/host/ps5-native-tool N=$VK/tooling/native B=$WORK/build P=$WORK/port n; rm -rf "$L"; mkdir -p "$L/o" "$L/stubs"; export L PS5_PAYLOAD_SDK=$SDK
    cc() { sh "$VK/tooling/prospero-clang18" "$@"; }
    cc -std=c++20 -O2 -Wall -fno-exceptions -fno-rtti -c "$P/ap_host.cpp" -o "$L/host.o"; cc -x c -std=gnu17 -O2 -Wall -c "$P/ms_tls.c" -o "$L/tls.o"
    cc -x c -std=gnu17 -O2 -Wall -include "$P/include/ps5_compat.h" -I"$P/include" -I"$FF/include" -I"$VK/.deps/native/radv-release/include" -c "$P/ps5_sdl.c" -o "$L/sdl.o"
    # trophies: a helper program for the payload loader, carried inside the game
    quiet relay "$SDK/bin/prospero-clang" -O2 -Wall -DJOB='"/data/homebrew/PPSA30485/user/ps5-trophies"' -o "$L/trophy_relay.elf" "$P/trophy_relay.c" -lSceNotification; llvm-strip "$L/trophy_relay.elf"
    (cd "$L"; cc -c "$P/trophy_relay.S" -o "$L/relay.o"); cc -x c -std=gnu17 -O2 -Wall -include "$P/include/ps5_compat.h" -I"$P/include" -I"$KIT/libs/codec" -c "$P/ps5_trophies.c" -o "$L/trophies.o"
    for n in app_crt app_cpp_runtime; do cc -std=c++20 -O2 -fno-exceptions -fno-rtti -ffunction-sections -fdata-sections -c "$N/$n.cpp" -o "$L/$n.o"; done
    stub() { cc -std=c11 -O2 -fPIC -c "$VK/vendor/ps5/sdk/stubs/$2" -o "$L/$1_stub.o"; "$SDK/bin/prospero-lld" --shared -soname "$1.prx" -o "$L/stubs/$1.so" "$L/$1_stub.o"; }
    stub libSceAgc agc_canary_link_stub.c; stub libSceAgcDriver agc_driver_canary_link_stub.c
    # thread starts and memory of the game go through the host layer (they don't fit an app's ordinary memory)
    export M="--redefine-sym malloc=ap_malloc --redefine-sym calloc=ap_calloc --redefine-sym realloc=ap_realloc --redefine-sym free=ap_free --redefine-sym pthread_create=ms_pthread_create"
    fix() { local f=$1 n; n=$(echo "$f" | md5sum | cut -c1-10)_$(basename "$f"); case $f in *MotorStormRecomp.dir/main.cpp.o) llvm-objcopy $M --redefine-sym main=ms_game_main "$f" "$L/o/$n";;
        *) if llvm-nm -u "$f" | grep -wE 'pthread_create|malloc|calloc|realloc|free' > /dev/null; then llvm-objcopy $M "$f" "$L/o/$n"; else ln -s "$f" "$L/o/$n"; fi;; esac; }
    export -f fix; find "$B/CMakeFiles/MotorStormRecomp.dir" -name '*.o' -print0 | xargs -0 -P "$JOBS" -I{} bash -c 'fix "$1"' _ {}
    llvm-objcopy $M "$B/ps3recomp_sdk/libps3recomp_runtime.a" "$L/librt.a"; llvm-objcopy --redefine-sym __wrap_pthread_create=ps5plat_pthread_create "$SDK/target/lib/libps5platform.a" "$L/plat.a"
    printf '"%s"\n' "$L"/o/* > "$L/objs.rsp"; printf '{ local: *; };\n' > "$L/local.map"
    set +u; source "$VK/tools/radv-link.sh"; radv_link_recipe "$VK" "$SDK" "$VK/.deps/native/radv-release/lib/libvulkan_radeon.ps5.a"; set -u
    for n in "${!radv_link_inputs[@]}"; do [ "${radv_link_inputs[$n]}" != "$SDK/target/lib/libps5platform.a" ] || radv_link_inputs[$n]=$L/plat.a; done
    say "linking $(wc -l < "$L/objs.rsp") objects"
    quiet link "$SDK/bin/prospero-lld" "${radv_linker_script[@]}" --eh-frame-hdr --no-dynamic-linker -z nodynamic-undefined-weak "${radv_link_flags[@]}" --defsym=isatty=ms_isatty --defsym=pathconf=ms_pathconf --version-script "$N/app-symbols.map" --exclude-libs=ALL --error-limit=0 -e _start -o "$L/pie.elf" \
        --no-dependent-libraries --wrap=radv_ps5_submit --wrap=sceVideoOutSubmitFlip --wrap=clock_gettime --version-script="$L/local.map" "$L/app_crt.o" "$L/app_cpp_runtime.o" "$L/host.o" "$L/tls.o" "$L/sdl.o" "$L/trophies.o" "$L/relay.o" @"$L/objs.rsp" --start-group "$L/librt.a" "$FF/lib/libavcodec.a" "$FF/lib/libavutil.a" \
        "$GL/lib/libglslang.a" "$GL/lib/libglslang-default-resource-limits.a" "$GL/lib/libSPIRV.a" --end-group "$L/stubs/libSceAgc.so" "$L/stubs/libSceAgcDriver.so" "${radv_link_inputs[@]}" --as-needed "$SDK"/target/lib/*.so
    quiet convert "$T" link --in "$L/pie.elf" --out "$L/eboot.elf" --stub-dir "$SDK/target/lib" --stub "$L/stubs/libSceAgc.so" --stub "$L/stubs/libSceAgcDriver.so" --module-sdk 0x02000009 --companion-sdk 0x08050001 --file-name eboot.elf
    quiet sign "$T" self --sign --in "$L/eboot.elf" --out "$WORK/eboot.bin" --magic 0x1D3D154F
    say "$(ls -la "$WORK/eboot.bin" | awk '{print $5}') bytes: $WORK/eboot.bin"; }

package() { python3 "$here/setup.py" package "$WORK" "$VK/runtime/libc.prx"; }

case ${1:-} in packages|deps|lift|compile|link|package) "$@";; *) sed -n '2,13p' "${BASH_SOURCE[0]}"; exit 2;; esac
