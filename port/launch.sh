#!/bin/bash
# compiler start: some files need an extra switch, the runtime also gets a profile (how often each part ran in a race of MotorStorm Apocalypse, the same runtime)
X=(); f=${!#}
case $f in */ps3recomp/runtime/*.c|*/ps3recomp/runtime/*.cpp|*/ps3recomp/libs/*.c|*/ps3recomp/libs/*.cpp) [ -z "$RACE_PROFILE" ] || X+=(-fprofile-use="$RACE_PROFILE" -Wno-profile-instr-out-of-date -Wno-profile-instr-unprofiled -Wno-backend-plugin -ffunction-sections -fsplit-machine-functions);; esac
case $f in */recomp/ppu_recomp_*.cpp) X+=(-mllvm -dom-tree-reachability-max-bbs-to-explore=1000);; */runtime/spu/spu_cold.c) X+=(-mllvm -x86-use-vzeroupper=0);; esac
c=$1; shift; exec "$c" "${X[@]}" "$@"
