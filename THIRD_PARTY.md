# Third-party acknowledgements

Weather uses the following dependencies under their respective licenses.

- [Metal-cpp](https://developer.apple.com/metal/cpp/) — Copyright 2020–2024 Apple Inc. CMake downloads the macOS 15.2 / iOS 18.2 headers at configure time. See the [Apache License 2.0](docs/licenses/metal-cpp.txt).
- [zlib](https://zlib.net/) — Jean-loup Gailly and Mark Adler. Weather links the macOS system library for gzip terrain files. See the [zlib notice](docs/licenses/zlib.txt) from the build SDK.

Weather also uses Apple’s system frameworks including AppKit, Foundation, Metal, QuartzCore and Uniform Type Identifiers. The repository does not redistribute the macOS SDK.
