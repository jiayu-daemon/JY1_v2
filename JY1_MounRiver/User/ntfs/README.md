# Embedded NTFS reader

This directory vendors the NTFS reader from
[`thsmi/EmbeddedFileSystems`](https://github.com/thsmi/EmbeddedFileSystems/tree/981dc8f79ed9e1784219e9e2a8f9957f200e50a4),
commit `981dc8f79ed9e1784219e9e2a8f9957f200e50a4`.

The reader is read-only and distributed under AGPLv3. The upstream
`LICENSE.md`, the full `AGPL-3.0.txt`, and the upstream source-file notices are
preserved. Review the AGPLv3 obligations before distributing firmware that
includes this code.

## Project layout

- `libs/ntfs/lib/src/`: NTFS volume, file, attribute, record, and data-run code.
- `libs/core/lib/src/`: shared disk types, status, buffer, and debug helpers.
- `libs/partition/lib/src/mbr/`: MBR partition parsing used to locate NTFS volumes.

Add these include paths to MounRiver:

- `User/ntfs/libs/ntfs/lib/src/`
- `User/ntfs/libs/core/lib/src/`
- `User/ntfs/libs/partition/lib/src/`

Compile the C sources under `libs/ntfs/lib/src/`, plus
`libs/core/lib/src/utils/diskDebug.c` and
`libs/partition/lib/src/mbr/mbrRecord.c`.

## Platform work still required

The upstream code only supplies the filesystem layer. The firmware must
implement the disk API declared in
`libs/core/lib/src/disk/diskRecord/diskRecord.h` and connect it to the USB MSC
backend. The memory helper hooks declared in
`libs/core/lib/src/utils/diskUtils.h` also have no platform implementation
here. None of these hooks are connected to `main.c` yet.

Upstream documents read access only, a need to buffer at least two clusters
(typically 8 KB), and roughly 10 KB total RAM use. It also relies on C99
64-bit arithmetic. This has not been validated against the board's available
SRAM or target toolchain.
