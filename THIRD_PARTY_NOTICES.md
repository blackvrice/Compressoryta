# Third-Party Notices

Compressoryta 0.1.0 compiles the following third-party libraries **into the Compressoryta library itself**
(static and shared builds). Their headers are not installed and their symbols are not exported from the shared
library (see docs/Dependencies.md). Redistributing a binary that contains Compressoryta therefore redistributes
these libraries in binary form, and their notices must be reproduced. The full license texts are in `licenses/`
of the binary package and in `third_party/*/LICENSE` of the source tree. Exact tags and commits:
`third_party/dependencies.json`.

| Library | Version | Upstream | License | Used for |
|---|---|---|---|---|
| LZ4 | 1.11.1 (tag v1.11.1, aa4647f) | https://github.com/lz4/lz4 | BSD-2-Clause | LZ4 Block, LZ4 Frame, LZ4 HC levels |
| Zstandard | 1.6.0 (tag v1.6.0, 916e8e7) | https://github.com/facebook/zstd | BSD-3-Clause (dual-licensed BSD-3-Clause OR GPL-2.0-only; Compressoryta uses it under **BSD-3-Clause**) | Zstandard frames |
| zlib | 1.4 (tag v1.4, 99623ef) | https://github.com/madler/zlib | Zlib | Raw DEFLATE, zlib, gzip |
| xxHash | 0.8.4 (tag v0.8.4, c87183a) | https://github.com/Cyan4973/xxHash | BSD-2-Clause | XXH32 / XXH64 / XXH3 checksums (header-only, inlined) |

Test-only (not part of any binary package):

| Library | Version | License |
|---|---|---|
| doctest | 2.5.3 (2d0a935) | MIT |

## Redistribution summary (not legal advice)

- **BSD-2-Clause / BSD-3-Clause** (LZ4, xxHash, Zstandard): binary redistribution must reproduce the copyright
  notice, the list of conditions and the disclaimer in the documentation or other materials. BSD-3-Clause also
  forbids using the copyright holders' names to endorse derived products.
- **Zlib**: the notice must not be removed from source distributions; altered versions must be marked. No
  attribution is required in binary distributions, but it is appreciated (it is included here).
- **MIT** (Compressoryta itself, doctest): include the copyright and permission notice.

All four licenses permit commercial use, modification, static linking and redistribution. None is copyleft
(Zstandard's GPL-2.0 option is **not** used).

## Notices

LZ4 Library — Copyright (c) 2011-2020, Yann Collet. All rights reserved. (BSD-2-Clause, `licenses/lz4/LICENSE`)

Zstandard — Copyright (c) Meta Platforms, Inc. and affiliates. All rights reserved. (BSD-3-Clause,
`licenses/zstd/LICENSE`)

zlib — (C) 1995-2026 Jean-loup Gailly and Mark Adler. (Zlib license, `licenses/zlib/LICENSE`)

xxHash Library — Copyright (c) 2012-2021 Yann Collet. All rights reserved. (BSD-2-Clause, `licenses/xxhash/LICENSE`)
