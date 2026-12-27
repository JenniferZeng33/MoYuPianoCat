# Building 摸鱼弹琴猫

Run commands from the project root. Use Python 3.9+ (standard library only). The build scripts do not fetch dependencies, install the app or change system permissions.

## Shared scene

Both builds run `python3 build_scene.py` automatically. It combines `scene/Desktop.template.html`, the image order and `assets/` into `build/Desktop.html`. The `.canvas` files are inline drawing fragments, not standalone programs. Sound clips are mono 16-bit PCM WAV at 24 kHz. Edit the sources, not the generated page.

For 1.7.0 the generated page's SHA-256 is `a493d51537dc853bb555a1f10c27472dd16a2f707631588f7e19c20fa8956624`. To run the optional page regression checks with Node.js 22+ and Chrome/Chromium:

```sh
python3 build_scene.py
node windows/check.mjs "/path/to/chrome"
```

These checks use a temporary browser profile and simulate the native bridge. They do not test Windows or WebView2.

## macOS 13+

Install Xcode or its Command Line Tools with a macOS SDK and Swift, then run:

```sh
bash macos/build.sh
```

The output is `macos/build/摸鱼弹琴猫-macOS.zip` for the host architecture, signed ad hoc, not notarized. The optional native `--self-test` mode uses isolated preferences, simulates login controls and does not request input monitoring.

## Windows x64

Use [LLVM-MinGW 20261215 UCRT](https://github.com/mstorsjo/llvm-mingw/releases/tag/20261215) for your **build host**. Pass the unpacked folder containing `bin/`:

```powershell
py -3 windows/build.py "C:\tools\llvm-mingw"
```

Cross-build on macOS: `python3 windows/build.py "/path/to/llvm-mingw"`. The build checks the bundled WebView2 SDK files, compiles the native checks, runs them on Windows only, and verifies the GUI executable and embedded resources. Output: `windows/build/MoYuCat-Windows-x64.zip` (unsigned). Extract the whole archive on Windows 10/11 x64 with the Microsoft Edge WebView2 Evergreen Runtime installed.

For manual checks, `windows/check-editors.html` supplies synthetic fields; use dummy input only. The optional `--temporary-test-profile=` argument accepts a fresh 32-character lowercase hexadecimal ID, not a path. It isolates Windows preferences and browser storage, not keyboard events or the desktop. Cross-app piano is on by default on Windows and may display pressed keys; turn it off before entering sensitive text or sharing your screen.

## Distribution

[MIT](LICENSE) covers project code, **not** the [art and sound](ART-LICENSE.md). Keep the applicable [third-party notices](THIRD-PARTY.md). A build with the supplied assets is not a commercial-use package.
