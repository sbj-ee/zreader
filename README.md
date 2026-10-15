# zreader

A native desktop ePub reader and library for macOS and Linux. It renders the
output of [pdf2epub](http://192.168.8.77:3000/stevebj/pdf2epub), and works with
any reflowable ePub.

- **Stack:** C++ / Qt 6, with QtWebEngine for rendering books and SQLite for the library.
- **Local only:** no cloud and no telemetry. The library database lives on your machine.
- **Status:** v1 in progress. The core library (ePub parser, library DB, import, watch-folder scanner) is built and tested; the GUI and reader view need Qt WebEngine.

See [docs/DESIGN.md](docs/DESIGN.md) for the design proposal and v1 scope.

## Building

Needs CMake 3.21+, Qt 6.4+ (Core, Gui, Sql with the SQLite driver, Test) and libzip.
The GUI app is only built when Qt6 WebEngineWidgets is installed; without it the core
library and the tests still build.

```sh
cmake -S . -B build -G Ninja
cmake --build build
ctest --test-dir build --output-on-failure
```
