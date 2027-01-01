#!/bin/zsh
# ./run.sh : builds memtest and runs it on the console in place of the game (then: ../banc.sh push to put the game back)
cd "$(dirname "$0")"; V=$(cd ../../../tools/vitasdk/bin && pwd); C=192.168.1.85
$V/arm-vita-eabi-g++ -O2 -fpermissive -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=softfp -Wl,-q memtest.cpp -o memtest.elf -lSceKernelThreadMgr_stub -lSceSysmem_stub -lSceProcessmgr_stub -lSceIofilemgr_stub -lScePower_stub -lSceLibKernel_stub -lScePerf_stub_weak -lSceSysmodule_stub -lSceKernelModulemgr_stub || exit 1
$V/vita-elf-create memtest.elf memtest.velf > /dev/null && $V/vita-make-fself -c memtest.velf memtest.bin > /dev/null || exit 1
(cd ..; EBOOT=memtest/memtest.bin ./banc.sh push > /dev/null)
curl -s "ftp://$C:1337/" -Q "DELE ux0:/data/sm2vita/banc/mem.txt" > /dev/null
(echo "launch PSTV00002"; sleep 0.4) | nc -w 3 $C 1338; sleep ${1:-12}
curl -s -m 20 ftp://$C:1337/ux0:/data/sm2vita/banc/mem.txt | tee mem.txt
