# Cavo Studio third-party notices

The packaged application uses dynamically linked Qt 6.12 libraries from the
Qt open-source distribution. The Qt modules used by this application are Qt
Core, GUI, Network, QML, Quick, Quick Controls 2, and SQL (with the QSQLITE
driver for the private local project index). They are available under
the licenses published by The Qt Company, including LGPL-3.0 for the modules
used here. The corresponding Qt 6.12.0 source archive and license texts are
available from https://download.qt.io/official_releases/qt/6.12/6.12.0/.

The QSQLITE driver uses SQLite, which is in the public domain. This macOS build
links the system libsqlite3.dylib dynamically. SQLite source
and its copyright statement are available at https://www.sqlite.org/copyright.html;
the exact bundled source is also included in the corresponding Qt source archive
under qtbase/src/3rdparty/sqlite. No database server or ORM is used.

Users may replace the Qt dynamic libraries in
`Cavo Studio.app/Contents/Frameworks`. On macOS, a modified bundle must then be
signed again with the user's own identity or an ad-hoc signature. Cavo Studio's
terms do not prohibit debugging, modification, or reverse engineering needed
to exercise LGPL rights.

The bundle may also contain these project runtime libraries:

- `maker-sdk`, licensed Apache-2.0 OR MIT.
- `iot-app-ffi` from iot-kit/sdk, licensed MIT.
- `mako-core`, licensed MIT.

Their source checkout revisions at configure time and packaged binary SHA-256
values are recorded in `runtime-manifest.txt`, generated from the build inputs.
Checkout revisions alone do not establish the source revision of prebuilt
runtime libraries. Transitive dependencies
remain subject to their own notices; release packaging must retain the notices
emitted or required by each upstream project.

Interface SVG icons are from Lucide 1.70.0, commit
`b826f0c527e1498f5e46f41ca0277ccab144bf31`, under ISC with the Feather-derived
icons additionally covered by MIT. The complete combined notice is retained in
`LICENSE.lucide` in the application resources and distribution licenses folder.
Original and adapted icon hashes are in `app/shell/assets/icons/lucide-manifest.json`.
Only stroke color and width are adapted; no JavaScript or icon font is used.

When configured with `CAVO_FILAMENT_ROOT`, the macOS arm64 build statically links
Filament 1.80.0, commit `c26a2a880bec5862522af18dcaead96910719fb0`, from the official
`filament-v1.80.0-mac.tgz` distribution. Filament, BlueGL and BlueVK use Apache-2.0.
The linked dependencies include robin-map (MIT), smol-v (MIT or public domain;
the MIT route is retained), zstd (BSD-3-Clause), and Khronos OpenGL registry
declarations (MIT) and Vulkan registry declarations (Apache-2.0). The build also
retains the Abseil Apache-2.0 notice with the approved distribution. Apple Clang
21 adds the compiler-rt `os_version_check.c.o` runtime support object under
Apache-2.0 WITH LLVM-exception. Full notices are in
`app/scene3d/filament-notices.txt`, installed into the bundle's licenses folder.
The distribution, libraries, material compiler and notice provenance are
recorded in `app/scene3d/filament-provenance.json`; configured runtime inputs
are recorded in `runtime-manifest.txt`. The matching `matc` is a build tool,
not a shipped runtime. Source: https://github.com/google/filament/tree/c26a2a880bec5862522af18dcaead96910719fb0.

The independently bundled studio-nameplate and doorplate example projects use
the original Noto Sans variable TTF, version 2.015, under SIL Open Font License
1.1. Source: https://github.com/google/fonts, commit
`8b0a1d0f5983c89bc2b93f1b5fb55f9e252744b5`, directory `ofl/notosans`.
The font is unmodified, SHA-256
`bfb7bb691513f12e734dc346c03a03f784912432d7e3fa8e56efcf906fe86b3d`.
Each project retains the complete copyright and license in `licenses/OFL.txt`,
upstream `METADATA.pb`, and `licenses/font-provenance.json`. These notices are
also manifest-listed assets so SDK archive export retains them with the font.
This font is used for editable example artwork; interface fonts remain system
fonts matching the prototype.

Cavo Studio itself is licensed under the MIT license in the repository's
`../LICENSE` file, installed alongside this notice as `LICENSE` in the bundle.
