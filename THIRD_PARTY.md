# Third-party software

CorgiDesk uses the following components. Copyright 2026 CorgiDesk contributors, licensed under [GPL-2.0-or-later](LICENSE). Upstream copyrights and license terms are retained. Open **About → Licenses** in the standalone executable to read the GPL v2 and the notices for the WebView2 Loader, remotex / zDesk, OrchardScreen, zlib and winpthreads offline.

| Component | Version | Use and notices |
| --- | --- | --- |
| [remotex / zDesk](https://github.com/andrewtheguy/zdesk/tree/a05fb45ec8d19768bff1c819659996ce7ce231ab) | a05fb45 | Apple Adaptive decoder, AVConference media offer, packet framing and rate feedback adapted to C++. The WebCodecs AAC-ELD configuration follows the measurements in zDesk. Copyright 2026 Andrew Chen, [MIT](licenses/remotex-MIT.txt). |
| [OrchardScreen](https://github.com/shenxianovo/OrchardScreen/tree/7e0b6b957245bd90171ec269341a095aaa7f598d) | 0.4.3 | Protocol reference for dynamic virtual displays, window sizing, media renegotiation, drag events and destination replies. CorgiDesk uses its own C++ session and Windows decoders. Copyright 2026 shenxianovo, [MIT](licenses/OrchardScreen-MIT.txt). |
| [Microsoft WebView2 Loader](https://packages.msys2.org/packages/mingw-w64-ucrt-x86_64-webview2-loader) | 1.0.3912.50 | Microsoft Corporation, BSD 3-Clause. The executable embeds the loader DLL. See `licenses/webview2-loader/LICENSE` in the Windows package. |
| [zlib](https://zlib.net/) | 1.4 | Compression streams. See `licenses/zlib/LICENSE` in the Windows package. |
| [Nettle and Hogweed](https://www.lysator.liu.se/~nisse/nettle/) | 4.0 | Authentication primitives, distributed under the GPL v2 or later option. |
| [GMP](https://gmplib.org/) | 6.3.0 | Multiprecision arithmetic, distributed under the GPL v2 or later option. |

The offline source archive includes the [MSYS2 UCRT64 packages](https://repo.msys2.org/mingw/ucrt64/) for zlib, Nettle, GMP and the WebView2 loader, along with their [source packages](https://repo.msys2.org/mingw/sources/) and build recipes. The executable links zlib, Nettle and GMP statically. Windows Media Foundation provides video decoding. The separately installed Microsoft Edge WebView2 Runtime provides WebCodecs audio decoding. Neither runtime is included in the distribution.

The compiler runtime is supplied by GCC and MinGW-w64, including winpthreads. See the [GCC Runtime Library Exception](https://www.gnu.org/licenses/gcc-exception-3.1.html) and [winpthreads notices](licenses/winpthreads.txt). Windows system libraries are supplied by the operating system.

The Apple clipboard and session code is implemented in C++. Protocol references include si-mods' Apple clipboard code (commit 932d4b206a80a1548c5b8d7e7bcbade90c39199d) and kitknox's session negotiation code (commit c05a8abdd1758eb1f6cc9620a22ae4811d2de9a4). Neither implementation is linked or bundled.

The file transfer message layout was studied in [Marionette's AppleScreenSharing package](https://github.com/TuringSoftware/Marionette/blob/854290c3f68b9f6e46e73fc097eb10842d10f0ac/Packages/AppleScreenSharing/Sources/ARDProtocol/FileTransfer.swift). No Swift code is linked.

CorgiDesk is an independent viewer and has no affiliation with the upstream projects or Apple.

## Linux desktop preview

The Linux build dynamically links Qt 6 (Core, Gui, Widgets, Svg, Concurrent and Network), GLib/GIO, libsecret, zlib, GMP, Nettle/Hogweed, FFmpeg (libavcodec, libavutil and libswscale) and ALSA (libasound). The optional Avahi service browser runs separately. The DEB uses distribution packages. The revised AppImage includes shared libraries and Qt plugins from Ubuntu 22.04. The published beta.33 image used Debian 12. The package and source version list and copyright files are inside `usr/share/doc/corgidesk/licenses/`. The AppImage runtime is [type2-runtime fedfad5](https://github.com/AppImage/type2-runtime/tree/fedfad5). See [its license and dependencies](licenses/appimage-runtime.txt). The Linux source archive includes the application sources and build scripts. Build dependencies are supplied by the distribution.
