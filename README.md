# zreader

A native desktop ePub reader and library for macOS and Linux. It renders the
output of [pdf2epub](http://192.168.8.77:3000/stevebj/pdf2epub), and works with
any reflowable ePub.

- **Stack:** C++ / Qt 6, with QtWebEngine for rendering books and SQLite for the library.
- **Local only:** no cloud and no telemetry. The library database lives on your machine.
- **Status:** design stage. There is no app code yet.

See [docs/DESIGN.md](docs/DESIGN.md) for the design proposal and v1 scope.
