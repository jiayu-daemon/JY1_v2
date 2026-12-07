# lwext4 source import

This directory contains the upstream `gkostka/lwext4` source, pinned to
commit `b2d8fe025940cf4091fc40334aedd64d56034cdc`. It provides ext2, ext3,
and ext4 support, including partition scanning.

## Status in JY-1

The 22 C source files compile with the embedded-oriented configuration below,
but lwext4 is not added to the active MounRiver target. USB Host MSC and an
`ext4_blockdev` adapter are still missing, so this does not yet mount a USB
drive or provide usable filesystem support in firmware. There has been no
target cross-build or hardware test.

For a host syntax/compile check, the tested configuration was:

```text
CONFIG_USE_DEFAULT_CFG=1
CONFIG_JOURNALING_ENABLE=0
CONFIG_DEBUG_PRINTF=0
CONFIG_DEBUG_ASSERT=0
CONFIG_BLOCK_DEV_CACHE_SIZE=8
CONFIG_EXT4_BLOCKDEVS_COUNT=1
CONFIG_EXT4_MOUNTPOINTS_COUNT=1
```

`CONFIG_USE_DEFAULT_CFG=1` selects defaults in `include/ext4_config.h`; the
other definitions override selected defaults. Add `include/` to the include
path and compile the required files from `src/` when integrating. The
upstream CMake configuration is preserved as `UPSTREAM_CMakeLists.txt`.

## RAM and licensing

Upstream estimates, for Cortex-M4 with optimization and debug output disabled,
are 13 KB RAM for the minimum 8 x 1 KB block cache and 19 KB with journaling
and extents enabled; about 2 KB stack is recommended. It also reports
approximately 48 KB text for ext2-only and 65 KB for the full ext4 feature
set. These estimates are not measurements on the JY-1 target; check the
firmware's SRAM map before enabling the library.

Upstream states that some source files are GPLv2 and that including them makes
the whole library GPLv2; the remaining modules and headers are BSD-3-Clause.
The upstream license files and per-file notices are retained. The firmware is
currently marked proprietary, so obtain a licensing decision before linking
or distributing lwext4 as part of it. See `LICENSE` and `UPSTREAM_README.md`.
