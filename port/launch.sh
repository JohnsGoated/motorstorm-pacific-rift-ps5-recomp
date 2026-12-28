#!/bin/bash
# compiler start: two files need an extra switch
X=(); f=${!#}
case $f in */recomp/ppu_recomp_*.cpp) X+=(-mllvm -dom-tree-reachability-max-bbs-to-explore=1000);; */runtime/spu/spu_cold.c) X+=(-mllvm -x86-use-vzeroupper=0);; esac
c=$1; shift; exec "$c" "${X[@]}" "$@"
