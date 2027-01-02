#!/bin/sh
# mkvar.sh NAME PAD [WHERE] -- a copy of the build's CMMC program with PAD unused bytes
# in front of the code (WHERE=front) or behind the start-up code (WHERE=after:SECTIONLINE)
. /tmp/claude-1000/s/669111639997/scratchpad/arch/wt-env.sh
B=build/w; V=$B/v/$1; N=$2
mkdir -p $V/cmmc
ln -sfn ../../host $V/host; ln -sfn ../../gen $V/gen
printf '\t.section .text.aaa_gus_pad,"ax"\n\t.globl gus_pad\ngus_pad:\n\t.space %d\n' $N > $V/pad.S
$NBTOOLS/m68010--netbsdelf-gcc -c -o $V/pad.o $V/pad.S
{ echo ".text : {"; echo "  *pad.o(.text.aaa_gus_pad)"; tail -n +2 $B/cmmc/order.ld; } > $V/order.ld
INC=$(ls -d src/*/ | sed 's,/$,,;s,^,-I,' | tr '\n' ' ')
$NBTOOLS/m68010--netbsdelf-gcc -std=c89 --sysroot=$NBDEST -m68010 -Os -fno-pic -ffunction-sections -fdata-sections -Wall -Wextra -Wno-unused-parameter $INC -Itests/unit -I$B/gen -DGUS_UNIX=1 -static -Wl,--gc-sections -Wl,-u,gus_pad -Wl,--section-ordering-file=$V/order.ld -o $V/cmmc/gus src/main/main.c $V/pad.o $B/cmmc/libgus.a 2>&1 | grep -v "^$" | head -5
$NBTOOLS/m68010--netbsdelf-nm $V/cmmc/gus | grep -E " gus_pad$| app_main$| _end$| __data_start$|T main$"
