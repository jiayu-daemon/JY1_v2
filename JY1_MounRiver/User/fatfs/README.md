# FatFs R0.16 with exFAT

FatFs R0.16 already contains the exFAT implementation in `ff.c`. exFAT needs
long-filename support, so `ffunicode.c` is included as the optional Unicode
helper. That helper is from the Zephyr FatFs R0.16 mirror at commit
[`4f60a12c58c3de4246857ad87c40239ecd93349b`](https://github.com/zephyrproject-rtos/fatfs/tree/4f60a12c58c3de4246857ad87c40239ecd93349b/option/ffunicode.c);
its original license notice is preserved.

The project configuration in `ffconf.h` now enables:

- `FF_FS_EXFAT=1` for exFAT.
- `FF_USE_LFN=1` for a static LFN workspace. This uses BSS and is not
  thread-safe; the current firmware filesystem path is single-threaded.
- `FF_LFN_UNICODE=2` so long-name API paths use UTF-8. ASCII paths such as
  `SEND.TXT` remain valid.
- `FF_LBA64=1` for 64-bit sector addresses on large media.

Build as C99 or later. When adding FatFs to a target, compile both `ff.c` and
`ffunicode.c`, together with the platform's `diskio.c` adapter. The 255-code
unit name limit reserves about 1.1 KB of static LFN/exFAT workspace. The
selected code page remains 437 for short-name conversion.

USB Host MSC and the FatFs disk-I/O adapter are not implemented in this
firmware yet. This enables exFAT in the vendored FatFs source but does not yet
mount or access a USB drive from `main.c`. The future MSC adapter must preserve
the 64-bit `LBA_t` sector address.
