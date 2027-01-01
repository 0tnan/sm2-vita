# source env27.sh : the console's way of running, on the Mac, with the names of the VU1 programs
D=$HOME/Documents/Projects/sm2-vita/ps2/port/maccheck
export SM2_VU1_TABLE=$D/vu1table.txt SM2_EE_NATIVE=${EELIB:-$D/st-docteur/libcheck.dylib} SM2_CLOCK=8 SM2_EARLY=0 SM2_STREAMER=0 SM2_VIF1=2 SM2_VIF1_WINDOW=65536
unset SM2_SPLIT SM2_SOUND SM2_LIMIT SM2_NODRAW SM2_VU1_DROP SM2_VU1_MARK SM2_VU1_ONLY SM2_PICTURES
# console : its speed as well: SM2_SLOW (ms of geometry) is left to the caller
console() { unset SM2_EARLY SM2_STREAMER SM2_VU1_TABLE SM2_VIF1_WINDOW; export SM2_SPLIT=1 SM2_VIF1=3 SM2_SOUND=1 SM2_LIMIT=1 SM2_NODRAW=1 SM2_EE_NS=18 SM2_STEP_NS=29000; }
