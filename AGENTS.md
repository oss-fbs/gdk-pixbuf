# GdkPixbuf pure-C fork

This tree is a fork of GNOME gdk-pixbuf that stays pure C.

## Goals

- Keep the existing public C API and ABI (`libgdk_pixbuf-2.0.so.0`, loader directory `gdk-pixbuf-2.0/2.10.0`).
- Keep and maintain the in-tree C loaders.
- No Rust, no glycin, and no glycin-related dependency at build or runtime.
- Match practical behavior of current glycin-enabled gdk-pixbuf where that can be done in C. `PLAN.md` is the roadmap. WebP, AVIF, and SVG are implemented. Do not add HEIC, JPEG XL, QOI, OpenEXR, DDS, RAW, JPEG 2000, or Radiance, and do not delete the glycin sources, until a task in that plan is explicitly in scope.
- No sandboxing inside the library. Bound allocations, soft-fail with `GError`, keep parsers tight. Callers may sandbox.

The base is stable tag **2.44.8** (`0bd66153abb6bd548febb82337db79cbefe694b0`), plus two C fixes cherry-picked from upstream master:

- `efe658674` jpeg: clear the ICC buffer size when freeing it
- `7c399d4d5` pixbuf: don't overflow a signed size in `gdk_pixbuf_constructed`

Upstream has not removed the C loaders on 2.44.8 or on master as of `f46494e2c`. Glycin is optional there and is the Linux default. This fork turns that default off.

## Git

- Branch: `pure-c`
- Remote `upstream`: `https://gitlab.gnome.org/GNOME/gdk-pixbuf.git`, push URL `DISABLED`
- Do not push, and do not create a GitHub repository, unless the user asks.
- Do not install this library onto the system. The build prefix is `./prefix`. Private libavif and oss-fbs librsvg install into `./deps/prefix`. Neither directory is committed.

## Build and test

```sh
./build-pure-c.sh
meson test -C build --print-errorlogs
```

Optional ASan and UBSan build. It does not reconfigure `build/` and it does not install. Run `./build-pure-c.sh` once first so `./deps/prefix` exists. The script unsets `LD_PRELOAD` (a preloaded `libgtk3-nocsd` makes ASan refuse to start) and passes `-Db_sanitize=address,undefined` with the same loader flags as the default script.

```sh
./build-pure-c-asan.sh
meson test -C build-asan --print-errorlogs
```

`./build-pure-c.sh` is safe to re-run. It reconfigures `build/` if that directory already exists. It builds private libavif (dav1d + libaom, rav1e off) when `./deps/prefix` does not already have it, configures gdk-pixbuf, and, if oss-fbs librsvg 2.63.5 is not already in `./deps/prefix`, installs a staging gdk-pixbuf into `./prefix` and builds librsvg against that staging tree. The final configure enables the SVG loader. Meson records `PKG_CONFIG_PATH` only on the first setup of a build directory, so the script passes `-Dpkg_config_path` with `./deps/prefix` first. Without that, a reconfigure links Debian's Rust librsvg 2.60 and the distro libavif.

The script refuses a prefix of `/`, `/usr`, or `/usr/local`. Do not `ninja install` into the system.

Defaults and the script enable png, jpeg, tiff, gif, the other in-tree loaders (ani, bmp, icns, ico, pnm, qtif, tga, xbm, xpm), the legacy XPM loader used by `gdk_pixbuf_new_from_xpm_data`, WebP, AVIF, and SVG. They disable glycin and the Android loader. PNG and JPEG are built into the library. The other loaders are shared modules. The C thumbnailer is built.

Optional meson features, default `auto`, forced on by the script:

- `-Dwebp`: system libwebp and libwebpdemux. The WebP test also links libwebpmux.
- `-Davif`: private libavif from `./deps/prefix`, plus system dav1d and libaom. Do not point this at the distro libavif. That library NEEDs librav1e, SVT-AV1, and libgav1.
- `-Dsvg`: private oss-fbs librsvg from `./deps/prefix`. That library NEEDs the usual GLib, cairo, Pango, libxml2, and its image decoders (libpng, libjpeg, giflib, libwebp). Do not point this at system librsvg 2.60.

To confirm the link line after a build:

```sh
readelf -d build/gdk-pixbuf/libgdk_pixbuf-2.0.so.0 build/gdk-pixbuf/libpixbufloader-*.so | grep NEEDED
```

There should be no `libglycin` and no Rust runtime. `libpixbufloader-avif.so` must resolve `libavif.so.16` under `./deps/prefix`, and `libpixbufloader-svg.so` must resolve `librsvg-2.so.2` there. System libtiff may pull libwebp, libzstd, and Lerc, which needs libstdc++. That is the distro TIFF library, not glycin. This machine's HarfBuzz, pulled in through Pango for SVG text, does not NEEDED libstdc++.

## While working

- Preserve exported symbols, header layouts, and the module ABI. Deprecated animation APIs stay.
- A new format is a new loader module, not a change to `GdkPixbuf`.
- Do not pass `-Dglycin=enabled` and do not add a glycin subproject or wrap.
- Security fixes in the C loaders and in core pixbuf code should be taken from upstream. Glycin-only commits are behavior notes, not code to merge.
- Read `PLAN.md` before adding a format, changing loader policy, or deleting the unbuilt `io-glycin-*.c` sources.
