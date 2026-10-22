# UnRAR dependency

The helper uses exactly this source package:

- URL: https://www.rarlab.com/rar/unrarsrc-7.2.3.tar.gz
- SHA-256: `3995af0aa32b1505a566da053725551a1f0698dc42b2fdf7ba7d65db0d004e33`
- Package identifier: `7.2.3`. Upstream `version.hpp` reports **7.20 beta 3**,
  December 18, 2025; the package identifier is not a claim of RAR 7.23.
- License: `UNRAR-LICENSE.txt`, copied verbatim from the package.

The repository keeps the adapter, license and
`patches/unrar-7.2.3-wfm.patch`. It does not include upstream source or a
prebuilt UnRAR library. The build host needs Python 3, curl, tar and patch.

## Download and build

Make invokes `PrepareUnrar.py` before compiling the adapter or native library.
It checks the SHA-256 of `downloads/unrarsrc-7.2.3.tar.gz` on every build,
including when no compilation is needed. A missing archive is downloaded to a
temporary path, verified, then atomically published to the shared cache. A
cached file with a different hash stops the build; delete that file and rerun
Make to download a fresh copy. Unverified content is never unpacked or compiled.

Linux and PS5 use separate patched source directories under
their respective build directories. A lock protects the shared download cache
from parallel Make processes. The script applies the patch with zero fuzz to a
fresh tree and checks that upstream's license matches `UNRAR-LICENSE.txt`.
Archive and patch hashes are recorded in the preparation stamp; unchanged inputs
retain its timestamp, so an incremental build does not reapply the patch or
recompile native sources.

`make clean` removes objects, binaries and extracted source directories. It
preserves the cached source archive, avoiding a second download on the next
build. Git ignores the entire `downloads/` directory and the build directories.

## Local patch

- `options.cpp`: cap the detected native thread count at four using
  `WFM_UNRAR_THREADS`.
- `unicode.cpp`: use UnRAR's UTF-8 conversion functions on Unix with
  `WFM_UNRAR_UTF8`, avoiding global locale changes.
- `system.cpp`, `rijndael.cpp`: use CPUID under `WFM_UNRAR_PS5` because the SDK
  does not provide the compiler CPU-model runtime. PS5 SIMD dispatch is capped
  at SSE4.1; AES-NI is detected separately and remains available.

The adapter `WfmUnrar.cpp` serializes native sessions because of UnRAR's global
error handler, while retaining the internal RAR5 workers within a session.
All output bytes pass through WFM's confined temporary-file output streams.

## Distribution

Fetching and patching sources during a build changes repository contents, not
the licensing of the linked helper. Preserve `UNRAR-LICENSE.txt` and
`THIRD_PARTY_NOTICES.md` with binary releases, and continue to satisfy the
LGPL obligations for 7-Zip and the WFM code. The UnRAR restriction is also
reproduced in `WfmUnrar.cpp` source comments. No RAR compressor is included.
