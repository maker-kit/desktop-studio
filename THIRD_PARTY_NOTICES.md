# Cavo Studio third-party notices

The packaged application uses dynamically linked Qt 6.12 libraries from the
Qt open-source distribution. The Qt modules used by this application are Qt
Core, GUI, Network, QML, Quick, and Quick Controls 2. They are available under
the licenses published by The Qt Company, including LGPL-3.0 for the modules
used here. The corresponding Qt 6.12.0 source archive and license texts are
available from https://download.qt.io/official_releases/qt/6.12/6.12.0/.

Users may replace the Qt dynamic libraries in
`Cavo Studio.app/Contents/Frameworks`. On macOS, a modified bundle must then be
signed again with the user's own identity or an ad-hoc signature. Cavo Studio's
terms do not prohibit debugging, modification, or reverse engineering needed
to exercise LGPL rights.

The bundle may also contain these project runtime libraries:

- `maker-sdk`, licensed Apache-2.0 OR MIT.
- `iot-app-ffi` from iot-kit/sdk, licensed MIT.
- `mako-core`, licensed MIT.

Their exact source revisions and packaged binary SHA-256 values are recorded in
`runtime-manifest.txt`, generated from the build inputs. Transitive dependencies
remain subject to their own notices; release packaging must retain the notices
emitted or required by each upstream project.

Cavo Studio itself is licensed under the MIT license in the adjacent `LICENSE`
file.
