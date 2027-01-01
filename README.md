GdkPixbuf: Image loading library
================================

GdkPixbuf is a library that loads image data in various formats and stores
it as linear buffers in memory. The buffers can then be scaled, composited,
modified, saved, or rendered.

This is an independent continuation of the C implementation. It is not part of the GNOME project and is not affiliated with it.  It provides the same functionality as
the current gdk-pixbuf.

The people who contributed to the upstream code are listed in [AUTHORS](AUTHORS).

GdkPixbuf can load image data encoded in different formats, such as: ANI, AVIF, BMP, GIF, ICNS, ICO, JPEG, PNG, PNM, QTIF, SVG, TGA, TIFF, WebP, XBM, XPM.

Additionally, you can write a GdkPixbuf loader module and install it into
a well-known location, in order to load a file format.

GdkPixbuf is used by the [GTK](https://www.gtk.org) toolkit for loading graphical assets.

## Building GdkPixbuf

### Requirements

The library builds with `make`, a C compiler, and `pkg-config`. No Rust
is required.

Installed development files:

- [GLib](https://gitlab.gnome.org/GNOME/glib/) (`glib-2.0`, `gobject-2.0`, `gmodule-2.0`, `gio-2.0`)
- libpng
- libjpeg
- libtiff
- libwebp

AVIF and SVG are built by default. They use libraries already present
under `deps/prefix`. `pkg-config` must see `libavif` and a C `librsvg-2.0`
(2.63 or newer) from that prefix. The Makefile searches `deps/prefix`
first. It does not rebuild those libraries. `WITH_AVIF=0` skips the AVIF
loader and does not require libavif. `WITH_SVG=0` skips the SVG loader
and does not require librsvg.

GObject introspection is optional. `WITH_INTROSPECTION` is on when
`g-ir-scanner` is installed, and off when it is not. Set
`WITH_INTROSPECTION=0` to skip it. The generated files are
`GdkPixbuf-2.0.gir`, `GdkPixbuf-2.0.typelib`, `GdkPixdata-2.0.gir`, and
`GdkPixdata-2.0.typelib`.

The C++ wrapper is off by default. `make WITH_CXX=1` builds
`libgdk_pixbuf_cxx-2.0.so` and installs `gdk-pixbuf-cxx.h` with the
other headers. The wrapper calls the C functions. It does not
reimplement loaders or pixel handling. A C++ compiler is required only
when the wrapper is on.

### Building and installing

```sh
$ make
$ make test
$ make DESTDIR="$PWD/stage" install
```

`make` writes `libgdk_pixbuf-2.0.so.0`, the loader modules, and the tools
into `build/`. `make test` runs the C tests against that build.

`PREFIX` defaults to `/usr/local` and is compiled into the library.
`make install` copies the files under `$(DESTDIR)$(PREFIX)`. The example
above stages into `$PWD/stage/usr/local`. Without `DESTDIR`, install
refuses `/`, `/usr`, and `/usr/local`. A package build sets both:

```sh
$ make PREFIX=/usr DESTDIR="$PWD/stage" install
```

Other targets:

```sh
$ make asan        # ASan and UBSan objects in build-asan/
$ make asan-test
$ make fuzz        # libFuzzer binaries in build-fuzz/; needs clang
$ make clean
```

`make asan` and `make fuzz` leave `build/` unchanged.

## Documentation

The notes under `docs/` are static HTML and man pages. Open
[docs/index.html](docs/index.html) in a browser. Read the tool pages
with `man -l docs/gdk-pixbuf-query-loaders.1` and
`man -l docs/gdk-pixbuf-csource.1`.

## License

GdkPixbuf is released under the terms of the GNU Lesser General Public
License version 2.1, or, at your option, any later version. See the
[COPYING](./COPYING) file for further details.
