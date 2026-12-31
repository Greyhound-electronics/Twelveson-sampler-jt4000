# Every byte of code is a byte less for samples. engine.c, which runs in the audio interrupt, asks for -O2 itself.
# It must end below 0x9000, where a flash page does: one byte more, and 2 KB of samples go. JT_CAPS: half the font;
# JT_IRQS: the vectors up to TIM7's.
OPT := -DJT_CAPS -DJT_IRQS=56 -Os -fno-inline-functions-called-once -fno-schedule-insns2 -fno-move-loop-invariants -fno-tree-loop-im -fno-tree-pre
