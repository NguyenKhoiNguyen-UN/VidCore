# VidCore 0.1.0
Independent C++20 native multimedia engine SDK for Windows x64. It does not
link to VidUI. The SDK exports one version-negotiated C function table and
provides a C++ RAII convenience header.

## Build and use
Upload the contents of this source archive (including hidden .github) to a
**separate VidCore repository**, root contains CMakeLists.txt. GitHub Actions
builds dynamic FFmpeg with a pinned vcpkg registry, configures MSVC Release,
runs tests and produces the portable Windows ZIP. Repository hash format
is detected before checkout. No Linux Actions job.

After a successful build, extract the Windows-x64 artifact's inner ZIP to a
fresh directory. Run from PowerShell:

    .\VidCore-CLI.exe hardware
    .\VidCore-CLI.exe demo-export demo.mp4 --cpu
    .\VidCore-CLI.exe probe demo.mp4
    .\VidCore-CLI.exe thumbnail demo.mp4 1 preview.ppm
    .\VidCore-CLI.exe transcode input.mp4 out.mp4
    .\VidCore-CLI.exe play-audio demo.mp4
    .\VidCore-Benchmark.exe

No existing output gets overwritten. PPM is a simple lossless RGB test image.
Remove --cpu to permit GPU and hardware encoder attempts, not to guarantee
hardware acceleration. Real audio playback requires an audio endpoint.
Use an actual file in place of input.mp4.

### Developer build with installed dependencies
    cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DVIDCORE_FFMPEG=ON -DFFMPEG_ROOT=C:/path/to/deps/x64-windows-release
    cmake --build build --config Release --parallel 2
    ctest --test-dir build -C Release --output-on-failure

The core-only test configuration (not a deployable Windows codec package) is
-DVIDCORE_FFMPEG=OFF. It supports a generated test source; import/export
explicitly return unsupported. Linux is only a local portable core test target.

## SDK
See docs/API.md. The host owns application interaction and persistence;
VidCore owns multimedia state. No VidUI dependency or direct UI hooks.
Graphics interop is not implemented yet: preview currently returns owned BGRA
frames, not a shared GPU surface.

## Status
Portable core tests passed in the authoring environment. The FFmpeg and native
Windows source is provided, but not built on that environment; Windows Actions
is the next validation step. See docs/STATUS.md for limitations and actual
test scope. Do not assume HD 620 throughput or Quick Sync support for all files.

## Third-party
FFmpeg dynamic libraries configured without requested GPL/nonfree features;
OpenH264 software fallback, platform Media Foundation encoder candidate.
The CI collects copyright notices, patched dependency source and port recipes
separately. When distributing runtime, provide corresponding source and license
notices as required; owner should review distribution obligations.
