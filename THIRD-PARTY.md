# Third-party components

These components retain their own licenses, not the project's MIT or artwork license. In the Windows source tree the notices are in `windows/sdk/`; in the application archive they are in `licenses/`. Preserve the applicable notices when redistributing.

- [Microsoft.Web.WebView2 1.0.3650.58](https://www.nuget.org/packages/Microsoft.Web.WebView2/1.0.3650.58): unmodified `WebView2.h` and x64 `WebView2Loader.dll`. `WebView2-LICENSE.txt` allows source and binary redistribution with conditions, including preserving notices and no implied endorsement. `WebView2-NOTICE.txt` includes the ANTLR notices. The Microsoft Edge WebView2 Runtime is a separate system prerequisite and is not redistributed.
- [LLVM-MinGW UCRT 20261215](https://github.com/mstorsjo/llvm-mingw/releases/tag/20261215) is an external build tool, not bundled. `LLVM-LICENSE.txt` contains Apache-2.0 with LLVM exceptions (including embedded object code) and the upstream notices. This does not relicense the other projects in the toolchain.
- The Windows build links runtime code statically. `MinGW-runtime.txt` contains applicable [MinGW-w64 notices](https://github.com/mingw-w64/mingw-w64/blob/6bbf64ca2c67b4571e8bd46024f6cdfe2f9c4875/COPYING.MinGW-w64-runtime/COPYING.MinGW-w64-runtime.txt) excluding the unused getopt section. `winpthreads.txt` contains the [thread library notices](https://github.com/mingw-w64/mingw-w64/blob/6bbf64ca2c67b4571e8bd46024f6cdfe2f9c4875/mingw-w64-libraries/winpthreads/COPYING). Recheck dependencies and notices when changing toolchains or linking other components.

Operating system frameworks, fonts and the macOS menu bar system symbol are referenced at runtime, not shipped as project assets.
