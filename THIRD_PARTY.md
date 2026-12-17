# Third-party software

CorgiDesk uses the following components. Copyright 2026 FrameFit, PomeDesk, KoalaDesk and CorgiDesk contributors, licensed under [GPL-2.0-or-later](LICENSE). Upstream copyrights and license terms are retained. The Windows package is distributed with a corresponding source package. Open **About → Licenses** in the standalone executable to read the GPL v2 and the notices for the WebView2 Loader, remotex / zDesk, zlib and winpthreads offline.

| Component | Version | Use and notices |
| --- | --- | --- |
| [remotex / zDesk](https://github.com/andrewtheguy/zdesk/tree/a05fb45ec8d19768bff1c819659996ce7ce231ab) | a05fb45 | Apple Adaptive decoder, AVConference media offer, packet framing and rate feedback adapted to C++. The WebCodecs AAC-ELD configuration follows the measurements in zDesk. Copyright 2026 Andrew Chen, [MIT](licenses/remotex-MIT.txt). |
| [Microsoft WebView2 Loader](https://packages.msys2.org/packages/mingw-w64-ucrt-x86_64-webview2-loader) | 1.0.3912.50 | Microsoft Corporation, BSD 3-Clause. The executable embeds the loader DLL. See `licenses/webview2-loader/LICENSE` in the Windows package. |
| [zlib](https://zlib.net/) | 1.4 | Compression streams. See `licenses/zlib/LICENSE` in the Windows package. |
| [Nettle and Hogweed](https://www.lysator.liu.se/~nisse/nettle/) | 3.10.2 | Authentication primitives, distributed under the GPL v2 or later option. |
| [GMP](https://gmplib.org/) | 6.3.0 | Multiprecision arithmetic, distributed under the GPL v2 or later option. |

The offline source archive includes the [MSYS2 UCRT64 packages](https://repo.msys2.org/mingw/ucrt64/) for zlib, Nettle, GMP and the WebView2 loader, along with their [source packages](https://repo.msys2.org/mingw/sources/) and build recipes. The executable links zlib, Nettle and GMP statically. Windows Media Foundation provides video decoding. The separately installed Microsoft Edge WebView2 Runtime provides WebCodecs audio decoding. Neither runtime is included in the distribution.

The compiler runtime is supplied by GCC and MinGW-w64, including winpthreads. See the [GCC Runtime Library Exception](https://www.gnu.org/licenses/gcc-exception-3.1.html) and [winpthreads notices](licenses/winpthreads.txt). Windows system libraries are supplied by the operating system.

The Apple clipboard and session code is implemented in C++. Protocol references include si-mods' Apple clipboard code (commit 932d4b206a80a1548c5b8d7e7bcbade90c39199d) and kitknox's session negotiation code (commit c05a8abdd1758eb1f6cc9620a22ae4811d2de9a4). Neither implementation is linked or bundled.

The file transfer message layout was studied in [Marionette's AppleScreenSharing package](https://github.com/TuringSoftware/Marionette/blob/854290c3f68b9f6e46e73fc097eb10842d10f0ac/Packages/AppleScreenSharing/Sources/ARDProtocol/FileTransfer.swift). No Swift code is linked.

CorgiDesk is an independent viewer and has no affiliation with the upstream projects or Apple.
