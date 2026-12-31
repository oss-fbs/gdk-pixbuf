# GdkPixbuf pure-C fork

This tree is a fork of GNOME gdk-pixbuf that stays pure C.

## Goals

- Keep the existing public C API and ABI (`libgdk_pixbuf-2.0.so.0`, loader directory `gdk-pixbuf-2.0/2.10.0`).
- Keep and maintain the in-tree C loaders.
- No Rust, no glycin, and no glycin-related dependency at build or runtime.
- Match practical behavior of current glycin-enabled gdk-pixbuf where that can be done in C. `PLAN.md` is the roadmap. Do not add loaders or delete glycin sources until a task in that plan is explicitly in scope.

The base is stable tag **2.44.8** (`0bd66153abb6bd548febb82337db79cbefe694b0`), plus two C fixes cherry-picked from upstream master:

- `efe658674` jpeg: clear the ICC buffer size when freeing it
- `7c399d4d5` pixbuf: don't overflow a signed size in `gdk_pixbuf_constructed`

Upstream has not removed the C loaders on 2.44.8 or on master as of `f46494e2c`. Glycin is optional there and is the Linux default. This fork turns that default off.

## Git

- Branch: `pure-c`
- Remote `upstream`: `https://gitlab.gnome.org/GNOME/gdk-pixbuf.git`, push URL `DISABLED`
- Do not push, and do not create a GitHub repository, unless the user asks.
- Do not install this library onto the system. The build prefix is `./prefix`.

## Build and test

Out-of-tree build, compile only:

```sh
./build-pure-c.sh
meson test -C build --print-errorlogs
```

`./build-pure-c.sh` is safe to re-run. It reconfigures `build/` if that directory already exists. Meson defaults in this fork already select the same loaders; the script repeats the flags so the configuration does not depend on remembering them.

Defaults and the script enable png, jpeg, tiff, gif, the other in-tree loaders (ani, bmp, icns, ico, pnm, qtif, tga, xbm, xpm), and the legacy XPM loader used by `gdk_pixbuf_new_from_xpm_data`. They disable glycin and the Android loader. PNG and JPEG are built into the library. The other loaders are shared modules. The C thumbnailer is built.

To confirm the link line after a build:

```sh
readelf -d build/gdk-pixbuf/libgdk_pixbuf-2.0.so.0 build/gdk-pixbuf/libpixbufloader-*.so | grep NEEDED
```

There should be no `libglycin` and no Rust runtime. System libtiff may pull C libraries (libwebp, libzstd, and Lerc, which needs libstdc++). That is the distro TIFF library, not glycin.

## While working

- Preserve exported symbols, header layouts, and the module ABI. Deprecated animation APIs stay.
- A new format is a new loader module, not a change to `GdkPixbuf`.
- Do not pass `-Dglycin=enabled` and do not add a glycin subproject or wrap.
- Security fixes in the C loaders and in core pixbuf code should be taken from upstream. Glycin-only commits are behavior notes, not code to merge.
- Read `PLAN.md` before adding a format, changing loader policy, or deleting the unbuilt `io-glycin-*.c` sources.
