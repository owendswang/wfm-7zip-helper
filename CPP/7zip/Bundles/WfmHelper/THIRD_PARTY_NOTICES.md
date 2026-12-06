# WFM 7-Zip helper third-party notices

The helper is built from 7-Zip 26.06 source at upstream commit
`d3296e39e1f1f92c7b41c0c3848e65640428d42d` plus the WFM-specific changes
listed below. The corresponding source tree must be distributed with, or made
available alongside, the helper binary.

## 7-Zip

Copyright (C) Igor Pavlov and other 7-Zip contributors.

Most 7-Zip source is licensed under GNU LGPL-2.1-or-later. The authoritative
license text and component exceptions are in the repository's
`DOC/License.txt`.

7-Zip's RAR/RAR5 unpacking source carries the additional unRAR restriction: it must
not be used to reverse engineer the RAR compression algorithm or to develop a
RAR-compatible archiver. This helper exposes extraction only and contains no
RAR encoder or archive creation interface.
These 7-Zip RAR handlers and decoders remain in the upstream source tree but
are no longer linked into this helper.

Additional decoder files currently linked by this extraction-only bundle:

- `CPP/7zip/Compress/LzfseDecoder.cpp`: BSD-3-Clause
- `C/ZstdDec.c`: BSD-3-Clause
- `C/Xxh64.c`: BSD-2-Clause

Their copyright and license notices remain in the corresponding source files.

## RARLAB UnRAR

Copyright (C) Alexander Roshal. The helper uses the official
`unrarsrc-7.2.3.tar.gz` source package, whose `version.hpp` identifies it as
UnRAR 7.20 beta 3 (December 18, 2025):
https://www.rarlab.com/rar/unrarsrc-7.2.3.tar.gz

SHA-256: `3995af0aa32b1505a566da053725551a1f0698dc42b2fdf7ba7d65db0d004e33`.

This component is under the separate UnRAR License, not LGPL. Its complete
license is preserved in `UNRAR-LICENSE.txt` and must accompany releases.
The repository contains the integration patch, not a copy of upstream source.
Make downloads, verifies and patches the source for the build. This source
acquisition method does not remove license obligations for helper binaries.
The following paragraph is reproduced in full as required by that license:

UnRAR source code may be used in any software to handle
RAR archives without limitations free of charge, but cannot be
used to develop RAR (WinRAR) compatible archiver and to
re-create RAR compression algorithm, which is proprietary.
Distribution of modified UnRAR source code in separate form
or as a part of other software is permitted, provided that
full text of this paragraph, starting from "UnRAR source code"
words, is included in license, or in documentation if license
is not available, and in source code comments of resulting package.

Local modifications cap the native thread count at four, use UTF-8 paths
without changing the process locale, and supply SDK-compatible CPUID detection
on PS5. The WFM adapter uses native test/skip
operations and output callbacks; it never requests native filesystem extraction.
No RAR compressor is included. See `UNRAR.md` for details.

## WFM modifications

- Added `CPP/7zip/Bundles/WfmHelper/`: Unix-socket daemon, private framed IPC,
  task retention/attachment, extraction adapter, destination confinement,
  overwrite confirmation enforcement and PS5/Linux build files.
- Added extraction-only registration glue and an explicit extraction-only
  object list.
- Added guarded `Z7_EXTRACT_ONLY` exclusions to ZIP, TAR, GZIP and BZIP2
  handlers so update/create interfaces are not linked.
- Added guarded PS5 opt-outs for unavailable VAES and SHA-512 hardware
  intrinsic paths while retaining software fallback implementations.
- No decoder algorithm was reimplemented by WFM.
- Added helper input prefetch/output buffering and direct split-7z input.
  Release preparation removed the temporary performance instrumentation and
  legacy RAR comparison changes; upstream file streams and the unused upstream
  RAR5 decoder retain their original behavior.

The helper does not include the 7-Zip GUI, FileManager, Agent, SFX, benchmark,
archive update/create code, or encoders. `wfm-7zip-helper.elf` and
`web-file-mgr.elf` are separately distributed programs communicating only over
a private Unix socket.
