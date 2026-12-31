**Developer only.** This file is for developers working in this checkout. Do not mention it in user-facing documentation. Do not include it in distribution tarballs. Do not upload it to a public repository.

The current build is the Makefile: `make`, `make test`, `make asan`, `make asan-test`, and `make fuzz`. `make install` stages into `./prefix` and refuses `/`, `/usr`, and `/usr/local`. The Meson files and `build.sh`, `build-asan.sh`, and `build-fuzz.sh` are gone. Notes below that name those scripts describe the earlier build.

# Plan: pure-C gdk-pixbuf, without glycin

The original roadmap on branch `pure-c` is done. Loaders are C only. Glycin is not a build or runtime dependency, and the library does not NEEDED a Rust runtime, rav1e, SVT-AV1, or libgav1. The soname stays `libgdk_pixbuf-2.0.so.0`. In place: the shared decode-size budget (`gdk_pixbuf_check_decode_size()`, sides 1..65535, 1 GiB), the optional ASan/UBSan build, the pixel comparison, AVIF animation, finite WebP loop counts, and one libFuzzer target per built loader. HEIC / HEIF, JPEG XL, QOI, OpenEXR, DDS, camera RAW, JPEG 2000, Radiance, and GIF save stay out of scope.

`./build.sh` then `meson test -C build --print-errorlogs` is 28/28. `./build-asan.sh` then `meson test -C build-asan --print-errorlogs` is 28/28. Those two scripts leave `-Dfuzzing=none`. `./build-fuzz.sh` builds the fuzz targets in `build-fuzz/` and does not install. The sanitizer build adds `libasan` and `libubsan` on purpose. `build/` does not. `abidiff` is not installed. `nm -D` and `readelf --dyn-syms` of `libgdk_pixbuf-2.0.so.0` match the library from before the budget helper.

Known differences from a glycin-enabled gdk-pixbuf 2.44.8 are recorded in `tests/parity-notes.md`. The C loaders were not changed to hide them:

- A file with no orientation tag gets `orientation=1` from glycin. The C loaders omit the option.
- TIFF tag 6 is mirrored in the C buffer and reported as orientation 7, so `gdk_pixbuf_apply_embedded_orientation()` still works. Glycin returns the stored scanlines and option 6.
- TIFF unassociated alpha is premultiplied by `TIFFReadRGBAImageOriented`. Glycin leaves those samples unassociated. `valid.1.tiff` is RGBA on the C side and RGB on the glycin side.
- The C PNG and JPEG loaders set `icc-profile`. The glycin wrapper does not. The profile bytes stay.
- An incremental PNG load misses `tEXt` chunks that follow `IDAT` (`tests/dpi.png`).
- JPEG samples differ by at most 3 on the small fixtures. Sixteen samples in `bug753605-atsize.jpg` differ by 11–94. A requested size follows libjpeg's 1, 1/2, 1/4, or 1/8 scale and then `GdkPixbufLoader`. Glycin decodes at the requested size.
- A GIF delay of 0 is reported as 100 ms. Glycin treats that image as static.
- `valid.1.xpm` differs by at most 1 level per channel.
- `valid.1.xbm` loads in C (20×20, hot spots 10, 10). The glycin wrapper rejects it. Its loader config has no content magic, and the wrapper sniffs a temporary file.
- SVG text differs between oss-fbs librsvg 2.63.5 and Debian librsvg 2.60.0. A solid red SVG matched.
- `bug775232.pnm` fails on both sides, with different error strings.

AVIF animation and a finite WebP loop count were not in that corpus. Both are implemented on this branch. They were not re-checked against glycin.

## Decisions

- C only. No Rust, and no glycin at build or runtime.
- No sandboxing inside the library. Bound allocations, soft-fail with `GError`, and keep the parsers tight. Callers may sandbox the process if they want. The in-library stand-in for glycin's bubblewrap limit is `gdk_pixbuf_check_decode_size()` in `gdk-pixbuf-io.h`. A side must be in 1..65535, the channel count in 1..8, and `width * height * n_channels` must fit in 1 GiB. A bad side is `GDK_PIXBUF_ERROR_CORRUPT_IMAGE`. Overflow or a product over the byte cap is `GDK_PIXBUF_ERROR_INSUFFICIENT_MEMORY`. The helper is a static inline behind `GDK_PIXBUF_ENABLE_BACKEND`, so it is not a new exported symbol.
- Never install into the live system prefix. `./build.sh` stages this library in `./prefix` and private dependencies in `./deps/prefix`.
- Preserve the public C API and ABI: soname `libgdk_pixbuf-2.0.so.0`, binary version 2.10.0, loader directory `gdk-pixbuf-2.0/2.10.0`.

## Done in this round

- **CVE-2026-16768.** Ported, not cherry-picked. Upstream `2663fccc4` (Adrian Vovk, unmerged, branch `avovk/cve-2026-16768`) clamps a bad 4-bit or 8-bit palette index to 0. That still reads one entry past `HeaderBuf` when the palette is empty. This tree paints opaque black and does not index an empty palette. In-range indices, and out-of-range indices when at least one color is stored, match that clamp. Regression test: `tests/pixbuf-ico-palette.c`. Noted in `NEWS`.
- **XPM.** The extension list is `xpm` again, so `.xpm` files are found by name. The module name stays `legacy-xpm` because `gdk_pixbuf_new_from_xpm_data` looks that name up.
- **JPEG save.** `x-dpi` and `y-dpi` are advertised, as in the glycin JPEG module. The writer still stores a density only when both values are in 1–65535. That part was already implemented.
- **SVG and SVGZ.** `gdk-pixbuf/io-svg.c` links oss-fbs librsvg 2.63.5 (commit `f14ec1f`), built as C against this fork and installed under `./deps/prefix`. The module sets `GDK_PIXBUF_FORMAT_SCALABLE` and the same mime types as the glycin SVG module. The library is LGPL-2.0-or-later. The GPL-2.0-only tools are not installed. `RSVG_HANDLE_FLAG_UNLIMITED` is not set. librsvg's `RUNPATH` is `./prefix/lib/x86_64-linux-gnu`, so its `libgdk_pixbuf-2.0.so.0` is this fork's staging build. Pango pulls HarfBuzz for text. On this machine `libharfbuzz.so.0` does not NEEDED `libstdc++`. Distro libtiff still pulls Lerc, which does.
- **WebP.** Load, lossless save with no options, and animation with per-frame delays, via system libwebp and libwebpdemux. `libwebpmux` is used by the test only. The ANIM loop count is honored: 0 keeps looping, and a positive count plays that many times and then holds the last frame with delay -1. `tests/pixbuf-webp.c` covers infinite, once, and twice.
- **AVIF.** Load, including a multi-frame sequence as a `GdkPixbufAnimation`, and save with `quality` 0–100, via private libavif 1.2.1. Codecs are system dav1d and libaom. rav1e, SVT-AV1, and libgav1 are off. The distro `libavif.so.16` is the same soname and must not be linked: its NEEDED list includes those encoders. Quality 100 uses an identity matrix and full range. A one-frame file stays a still image, and the round-trip test still checks exact 8-bit RGBA. A sequence decodes every frame. libavif's `repetitionCount` of -1 loops forever, -2 (unspecified) plays once, and `n >= 0` plays `n + 1` times. Frames are capped at 4096, and their combined RGBA buffers stay inside the 1 GiB decode budget. `tests/pixbuf-avif.c` covers a still, an infinite sequence, one play, two plays, and `GdkPixbufLoader`.
- **ASan and UBSan.** Optional, in `build-asan/`, via `./build-asan.sh`. It does not install, and it does not reconfigure `build/`. The suite is 28/28. Findings and the test environment are under P5.
- **Glycin sources removed.** Deleted `gdk-pixbuf/io-glycin-*.c`, `io-glycin-utils.h`, the `glycin` meson option, the `glycin-2` lookup, and the `INCLUDE_glycin` / `module (glycin_*)` wiring in `gdk-pixbuf-io.c`. Android and GDI+ sources stay. No test existed only to skip itself; the glycin skip flags on the real tests were removed and those tests stay. `abidiff` is not installed. After the deletion, `nm -D --defined-only` and `readelf --dyn-syms` of `libgdk_pixbuf-2.0.so.0` match the library from before the decode-size helper. SONAME stays `libgdk_pixbuf-2.0.so.0`. NEEDED is unchanged and does not include glycin.
- **Pixel comparison.** A glycin-enabled gdk-pixbuf 2.44.8 was built outside this tree and was not linked here. PNG, JPEG, GIF (delay and disposal), TIFF, BMP, ICO, XPM, XBM, PNM, TGA, WebP, AVIF, and SVG were loaded at native size and at a requested size, with Exif orientation, ICC presence, and DPI. Method, matches, and mismatches are in `tests/parity-notes.md`. Left unchanged: the TIFF orientation-6 remap, TIFF premultiplied alpha, JPEG IDCT and scale-path gaps, GIF zero-delay reported as 100 ms, XBM rejected by the glycin wrapper, XPM off by one level, and SVG text rasterization. ICC stays on the C loaders. AVIF animation and a finite WebP loop count were not in this corpus.
- **Fuzz targets.** One `LLVMFuzzerTestOneInput` per built loader, in `fuzz/`. The harness calls `gdk_pixbuf_loader_new_with_type()` and writes the input in several `load_increment` slices, then `stop_load` via `gdk_pixbuf_loader_close()`. That is the path that runs `gdk_pixbuf_check_decode_size()`. XPM's format name is `legacy-xpm`; the binary is `fuzz-xpm`. Android and GDI+ are not built on this Linux configuration, so they have no target; the meson file adds `wbmp`/`heic` or `emf`/`wmf` when those loaders are enabled. `./build.sh` and `./build-asan.sh` do not build them. `./build-fuzz.sh` does, with clang, ASan, UBSan, and libFuzzer, into `build-fuzz/` (prefix `prefix-fuzz`, not installed). Inputs above 4 MiB are dropped (`-max_len=4194304`). The ASan run caps one allocation at 100 MiB. ANI and QTIF still do not allocate pixels themselves. oss-fbs librsvg's own fuzz targets stay in that project.
- **Decode-size budget.** `gdk_pixbuf_check_decode_size()` runs in the PNG, JPEG, TIFF, GIF, BMP, ICO, TGA, PNM, XPM, XBM, ICNS, WebP, AVIF, and SVG loaders before the decoded buffer is allocated. ANI and QTIF do not allocate pixels themselves. Android and GDI+ are not built on this Linux configuration and are not wired. WebP and AVIF dropped their private dimension and decoded-byte caps. WebP still caps compressed input at 256 MiB and frames at 4096, and still rejects an animation whose frames together exceed 1 GiB. AVIF still caps compressed input at 256 MiB, frames at 4096, and the combined RGBA buffers of one sequence at 1 GiB. libwebp's own 16383 side limit remains. A full decode of `tests/large.png` (25200×33300, about 2.3 GiB of RGB) or `tests/large.jpg` (22500×33300) is over 1 GiB and soft-fails. Those paths run only under `g_test_slow()`. SVG rejects an intrinsic size over the budget even when a size callback would scale the render down, then checks the pixbuf librsvg actually returned. `meson test -C build` after this change is 28/28. `abidiff` is not installed. `nm -D --defined-only` and `readelf --dyn-syms` of `libgdk_pixbuf-2.0.so.0` match the library from before the helper. SONAME and NEEDED are unchanged.

Meson features `webp`, `avif`, and `svg` default to `auto`. `./build.sh` passes `enabled`. `-Dwebp=disabled`, `-Davif=disabled`, or `-Dsvg=disabled` leaves one out. Meson copies `PKG_CONFIG_PATH` into `pkg_config_path` only on the first setup of a build directory, so the script passes `-Dpkg_config_path` with `./deps/prefix` first. A reconfigure without that option selects Debian librsvg 2.60 (Rust) and the distro libavif.

oss-fbs librsvg's generated Makefile lists `dist-hook` ahead of `all`. The script runs `make all`, then installs only the library, headers, and the pkg-config file.

## Still out of scope

HEIC / HEIF, JPEG XL, QOI, OpenEXR, DDS, camera RAW, JPEG 2000, and Radiance. Do not add them until a later task says so. Do not add GIF save.

## Next

None. Fuzz targets, one per built loader, are done. Android and GDI+ have no target because those loaders are not built here.

## Survey

The matrix and the behavior notes below are the survey these decisions were made from. Where they disagree with the status section, the status section is current. The `io-glycin-*.c` files this survey read have been deleted. The notes are what they did.

Sources for the matrix and the behavior notes:

- This tree at 2.44.8 (`io-*.c`, `io-glycin-*.c`, `gdk-pixbuf/meson.build`, `gdk-pixbuf-io.c`, `gdk-pixbuf-loader.c`, `NEWS`). Master at `f46494e2c` still has the same loader set; the only loader diff after the tag is a one-line glycin TIFF save fix and the JPEG ICC-size fix already cherry-picked.
- Glycin's own format list: [README](https://gitlab.gnome.org/GNOME/glycin/-/raw/main/README.md) and the [format table](https://gnome.pages.gitlab.gnome.org/glycin/) fetched while writing this plan.
- SVG loader: [oss-fbs/librsvg](https://github.com/oss-fbs/librsvg) `README.md` and `gdk-pixbuf-loader/io-svg.c` on `main`.

"Gdk-pixbuf via glycin" means a format that has an `io-glycin-*.c` module in 2.44.8. "Glycin only" means glycin's loaders can decode it, but gdk-pixbuf does not ship a module, so applications that use gdk-pixbuf do not see it.

## Priority

Items 1–4, 8, and 9 are done. Items 5–7 stay out of scope. See "Done in this round".

1. **Keep the ABI and take C security fixes.** Done for the two cherry-picks already on the branch and for CVE-2026-16768.
2. **Repair small gaps in loaders we already build** (XPM file association, JPEG save DPI). Done.
3. **SVG**, using the pure-C librsvg from oss-fbs. Done, as an in-tree module linked to a private librsvg, not as a copy of that project's loader package.
4. **WebP, then AVIF.** Done for load, save, animation, and loop counts. WebP honors a finite ANIM loop count. AVIF returns an animation for a multi-frame sequence and a still image for one frame.
5. **HEIF and JPEG XL load**, accepting a C++ library if no C decoder is good enough. Do not take a Rust decoder. Out of scope until a later task.
6. **QOI**, a small C loader. **OpenEXR** and **DDS** only after the formats above. Out of scope until a later task.
7. **Leave camera RAW, JPEG 2000, and Radiance** out. Gdk-pixbuf's glycin path does not usefully expose them.
8. **Delete the unbuilt glycin sources** after an ABI check. Done. See P4.
9. **Sanitizers, fuzzing, and a parity corpus.** ASan/UBSan is done: `./build-asan.sh`, then `meson test -C build-asan --print-errorlogs`, 28/28. The pixel comparison is recorded in `tests/parity-notes.md`. Fuzz targets are done: `./build-fuzz.sh`, one `LLVMFuzzerTestOneInput` per built loader. See P5.

## 1. Format matrix

Load / save / animation, as gdk-pixbuf exposes them. Animation means a `GdkPixbufAnimation` from the loader (the API is deprecated upstream and must still work). "Generic" means the glycin wrapper builds an animation when the first frame's delay is non-zero (`io-glycin-utils.c`).

| Format | In-tree C | Gdk-pixbuf via glycin | Notes |
| --- | --- | --- | --- |
| PNG | Load, save, no animation | Load, save, animation if the frame delay is non-zero | Save options match: `compression`, `icc-profile`, `x-dpi`, `y-dpi`, `tEXt::*`. C does not decode APNG as animation. |
| JPEG | Load, save, n/a | Load, save, n/a | C save accepts `quality`, `icc-profile`, `x-dpi`, and `y-dpi`. Density is written only when both DPI values are in range. |
| TIFF | Load, save, no animation | Load, save, generic only | C save also accepts `bits-per-sample` and `compression`, which the glycin module does not advertise. C load sets `multipage`, `bits-per-sample`, `compression`. |
| GIF | Load, no save, animation | Load, no save, generic animation | Glycin's own creator can encode GIF. The gdk-pixbuf module is not `GDK_PIXBUF_FORMAT_WRITABLE`. Do not add GIF save for parity. |
| BMP | Load, save | Load, save | Neither module advertises save options. |
| ICO and CUR | Load, save | Load, save | Both advertise `.ico` and `.cur`. C save accepts `depth`, `x_hot`, `y_hot`. The glycin module accepts no save options. |
| ANI | Load, animation through the incremental callback | Not a gdk-pixbuf glycin module | Keep the C loader. |
| XBM | Load | Load | C sets `x_hot` / `y_hot`. |
| XPM | Load, extension `.xpm` | Load, extension `.xpm`, format name `xpm` | C format name stays `legacy-xpm` so `gdk_pixbuf_new_from_xpm_data` keeps working. |
| PNM (pbm, pgm, ppm) | Load | Load | Neither gdk-pixbuf module is writable. |
| TGA | Load | Load | Glycin can encode TGA. The gdk-pixbuf module is not writable. |
| ICNS | Load | No | Keep the C loader. `fill_info` says `"GPL"`; the file header is LGPL-2.1-or-later, same as the library. |
| QTIF | Load | No | Keep the C loader. |
| SVG and SVGZ | Load, `GDK_PIXBUF_FORMAT_SCALABLE`, no save | Load, `GDK_PIXBUF_FORMAT_SCALABLE`, no save | In-tree module linked to oss-fbs librsvg 2.63.5. Same flag, mime types, and extensions (`svg`, `svgz`, `svg.gz`). |
| WebP | Load, lossless save, animation, finite loop count | Load, save, generic animation | Save accepts no options. Loop count 0 repeats forever. A positive count plays that many times, then the iterator stays on the last frame and reports delay -1. |
| AVIF | Load, save (`quality`), animation | Load, save (`quality`), generic animation | One frame stays a still image. A sequence is a `GdkPixbufAnimation`. `repetitionCount` -1 loops forever, -2 plays once, and `n >= 0` plays `n + 1` times. Private libavif, dav1d, and libaom. No rav1e. |
| HEIC / HEIF | No | Load only | Module name `heic`. Not writable in gdk-pixbuf. |
| JPEG XL | No | Load only | Not writable in gdk-pixbuf. Glycin's JXL *editor* is GPL-3.0-or-later and is a separate binary. |
| QOI | No | Load only | |
| OpenEXR | No | Load only | Mime `image/x-exr`, extension `exr`. Empty signature in the gdk-pixbuf module. |
| DDS | No | Load only | Gdk-pixbuf module mime is `image/x-dds`, empty signature. Glycin's site lists `image/vnd.ms-dds`. |
| RAW | No | Module exists, narrow registration | Module mime is only `image/raw`, extension `.raw`, empty signature. The camera-raw types below are not registered. |

C loaders that are not in the glycin gdk-pixbuf list and should stay: ANI, ICNS, QTIF.

Glycin the project supports these, and gdk-pixbuf 2.44.8 does not expose them. They are out of scope for parity with glycin-enabled gdk-pixbuf:

| Format | Glycin decoder | Why it is out of scope |
| --- | --- | --- |
| JPEG 2000 (`image/jp2`) | `hayro-jpeg2000` (Rust) | No `io-glycin-jp2.c`. Gdk-pixbuf removed its libjasper loader in 2.42.0. OpenJPEG is C and BSD-2-Clause if this is ever wanted for its own sake. |
| Radiance HDR (`image/vnd.radiance`) | glycin-image-rs | No gdk-pixbuf module. |
| Camera RAW (DNG, CR2, ERF, MRW, ORF, RW, RW2, PEF, SRF) | glycin-raw, `libopenraw` (Rust), LGPL-3.0-or-later | Experimental and not built by glycin by default. The gdk-pixbuf `raw` module does not advertise these mime types. |
| WBMP | No | Removed from the Unix loaders years ago. Only the Android backend still has it. |
| EMF, WMF | No | Windows GDI+ loaders only. |

## 2. Behavior gaps

These are differences between the C loaders and the glycin modules inside gdk-pixbuf, not every feature of the glycin library.

### Metadata, EXIF orientation, ICC

On load, the glycin wrapper (`load_pixbuf_with_glycin`):

- Calls `gly_loader_set_apply_transformations(loader, FALSE)`, then stores `gly_image_get_transformation_orientation()` as the `orientation` option. Pixels are not rotated in the loader. Apps still use `gdk_pixbuf_apply_embedded_orientation()`.
- Copies `gly_image_get_metadata_keys()` to pixbuf options named `tEXt::<key>`.
- Sets `x-dpi` and `y-dpi` from the frame's pixel density when glycin provides it.
- Does **not** set an `icc-profile` option. Upstream skips the ICC tests when the glycin loader is enabled. This fork runs them.

The C loaders:

- JPEG and TIFF set `orientation` from the Exif / TIFF tag and also leave pixels unrotated. TIFF's comment in `io-tiff.c` describes a known quirk: libtiff treats orientations 5–8 like 1–4, and the loader remaps the tag so `gdk_pixbuf_apply_embedded_orientation()` still works. A generated tag-6 file confirmed it: the C buffer is horizontally mirrored and the option is 7; glycin returns the stored scanlines and option 6. See `tests/parity-notes.md`.
- JPEG, PNG, and TIFF store `icc-profile` as base64. PNG also stores `tEXt` chunks as `tEXt::<key>`. JPEG stores a COM marker as `comment`.
- JPEG, PNG, and TIFF store `x-dpi` and `y-dpi` when the file has a density.
- ANI stores `Title` and `Author`. ICO, XBM, and XPM store `x_hot` and `y_hot` when present.

Keep the C behavior where it is richer (ICC option, TIFF extra tags, ICO hot-spot save options). Do not drop ICC to imitate the glycin wrapper.

JPEG save now accepts `x-dpi` and `y-dpi`, as `io-glycin-jpeg.c` does. PNG and TIFF already accepted them. The JPEG writer stores a density only when both options are in 1–65535.

CICP and XMP exist in glycin's decoders. The gdk-pixbuf wrapper does not apply CICP and only forwards whatever metadata keys the glycin API returns. On `tests/dpi.png` that included `tEXt::date:create` and `tEXt::date:modify`. Those chunks sit after `IDAT`, and the incremental C reader did not copy them. No CICP file was in the corpus. Do not invent a new pixbuf option for CICP unless a parity test shows a visible mismatch.

Neither path runs Little CMS or converts pixels to sRGB. `gly_loader_set_color_convert_icc_srgb` exists in libglycin and is not called here. Do not add color conversion by default. That would change pixels relative to both the C loaders and the current glycin gdk-pixbuf path.

### Size, memory, scaling

- The JPEG loader sets libjpeg `max_memory_to_use` to 1 GiB after the header is read. Every built loader also calls `gdk_pixbuf_check_decode_size()` on the buffer it is about to allocate. The cap is the allocated size, after a loader that honors scale has chosen the output size. PNG still allocates the file dimensions. GIF's composited buffer is the screen size.
- Glycin's sandbox, on Linux, is a separate process: bubblewrap or `flatpak-spawn`, a seccomp allow-list, and `setrlimit` / `prlimit`. The gdk-pixbuf wrapper does not set that limit itself. An in-process C loader cannot match that isolation. The replacement that landed is the shared helper above, plus one fuzz target per built loader (`./build-fuzz.sh`).
- `GdkPixbufLoader` scaling: the loader calls the module `size_func` with the size the app requested. JPEG then picks a libjpeg scale of 1, 1/2, 1/4, or 1/8. PNG calls `size_func` but allocates the **original** dimensions (`io-png.c`); `GdkPixbufLoader` scales afterwards with `GdkPixbufScaledAnim` if the delivered size differs. Glycin passes the requested size to `gly_frame_request_set_scale` and decodes at that size.
- For new loaders, scale in the decoder when the library can. Leave the PNG full-decode path alone until something measures it. Do not change the loader API.

### Incremental loading

C modules implement `begin_load`, `load_increment`, and `stop_load`, and the ones that decode progressively call `updated_func` as data arrives. GIF, PNG, JPEG (progressive when libjpeg supports `jpeg_simple_progression`), BMP, ICO, ANI, and the others do this.

The glycin module writes every chunk to a temporary `GFileIOStream` and decodes the whole file in `stop_load`. The `GdkPixbufLoader` API still works. Area updates happen once, at the end.

Keep real incremental decoding in the C loaders. New modules should use `begin_load` / `load_increment` / `stop_load` too. The oss-fbs SVG loader already does, via `rsvg_handle_write` and `rsvg_handle_close`.

### API and ABI

No intentional difference.

- Soname `libgdk_pixbuf-2.0.so.0`, file `libgdk_pixbuf-2.0.so.0.4400.8` at 2.44.8, API version 2.0, binary version 2.10.0, module directory `gdk-pixbuf-2.0/2.10.0/loaders`.
- Public headers and `GdkPixbufModule` callbacks stay source-compatible. New formats are new modules discovered through `loaders.cache`. That is the supported extension point.
- `gdk_pixbuf_new_from_xpm_data` looks up a module named `legacy-xpm`. Any XPM name change has to keep that lookup working.
- Animation types are deprecated since the 2.43 series and are still exported. Do not remove them.
- `abidiff` is not installed. Before and after the glycin sources were deleted, `nm -D --defined-only` and `readelf --dyn-syms` of `libgdk_pixbuf-2.0.so.0` matched the library saved from before the decode-size helper. SONAME stays `libgdk_pixbuf-2.0.so.0`. NEEDED is unchanged. The helper is a static inline and is not an exported symbol.

## 3. What to do, in order

### P0. Security and upstream C fixes

Already on `pure-c`, cherry-picked from master:

- JPEG: zero `icc_profile_size` and `icc_profile_size_allocated` when the profile buffer is freed on the error path (`efe658674`).
- `gdk_pixbuf_constructed`: compute the byte size with `gsize`, not `gint` (`7c399d4d5`).

Applied on `pure-c` as a port, not a cherry-pick. See "Done in this round".

- **CVE-2026-16768**, ICO palette index not checked against the palette size. Branch `avovk/cve-2026-16768`, commit `2663fccc4`, "ico: Protect against out-of-bounds palette index", closes upstream issue 302. The commit does not include a test. The port adds `tests/pixbuf-ico-palette.c` and refuses to index an empty palette, which the upstream clamp still does.

Do not merge glycin-only commits. Do read them when they describe orientation, DPI, animation delay, or save options.

### P1. Gaps in loaders that already build

Done.

- **XPM files.** `extensions` is `{ "xpm", NULL }` again. `info->name` stays `legacy-xpm`. Upstream emptied the extension list so glycin would own `.xpm` files and the old code would serve only `gdk_pixbuf_new_from_xpm_data` (NEWS 2.44.6). `tests/pixbuf-xpm.c` loads a `.xpm` file and inline XPM data.
- **JPEG save DPI.** `gdk_pixbuf__jpeg_is_save_option_supported` accepts `x-dpi` and `y-dpi`. The writer already stored them. Covered by `tests/pixbuf-save.c`.
- TIFF's extra save options and the ICO `depth` / hot-spot options stay. They are a superset of the glycin modules.

### P2. SVG via oss-fbs librsvg

Done. The module is `gdk-pixbuf/io-svg.c`. The library build is oss-fbs librsvg 2.63.5 in `./deps`, configured with `--disable-pixbuf-loader --disable-avif` so it does not install its own loader and does not link the distro libavif. `make all` is required. Bare `make` runs `dist-hook` and fails. Only `install-libLTLIBRARIES`, `install-pkgconfigDATA`, and `install-librsvgincHEADERS` are installed.

Use [https://github.com/oss-fbs/librsvg](https://github.com/oss-fbs/librsvg) (2.63.5). Do not write a new SVG parser, and do not link GNOME librsvg (that stack is Rust).

Verified from that tree:

- The library is C. `README.md` says the public C API matches librsvg-2.0, soname `librsvg-2.so.2`, and that programs written against librsvg 2.40 through 2.63 keep the same headers and link line.
- `gdk-pixbuf-loader/io-svg.c` installs `libpixbufloader-svg`. `fill_info` sets `GDK_PIXBUF_FORMAT_SCALABLE | GDK_PIXBUF_FORMAT_THREADSAFE`, the same mime types as `io-glycin-svg.c` (including `image/svg+xml-compressed`), and extensions `svg`, `svgz`, `svg.gz`.
- It loads incrementally with `rsvg_handle_write` / `rsvg_handle_close` and honors the gdk-pixbuf size callback through `rsvg_handle_set_size_callback`.
- Non-animated SVG and SVGZ only. CSS, filters, masks, clip paths, and nested SVG `<image>` (PNG, JPEG, GIF, WebP, BMP, optional AVIF).
- License, from that README: the library is GNU Library GPL v2 or later (`LICENCE-LIB`). The tools (`rsvg-convert`) are GPL-2.0-only. Link the library. Do not fold the GPL-2.0-only tools into gdk-pixbuf.
- `cpp/librsvg.hpp` is an optional header. It is not built or installed by `make`. Do not use it.
- Required libraries: GLib, GIO, libxml2, cairo, Pango, gdk-pixbuf. The stylesheet engine is in-tree C, not a system CSS library.
- Raster decoders inside SVG are individually disable-able: libpng, libjpeg, giflib, libwebp, an in-tree BMP decoder, optional libavif. Build libavif without rav1e. Rav1e is Rust.
- Limits are documented (`RSVG_HANDLE_FLAG_UNLIMITED` raises only the decoded-pixel and `data:` URI caps). Keep the default limits for untrusted SVG.

Integration that landed: librsvg is built against the staged gdk-pixbuf (`./prefix`), and this tree's loader links that librsvg. `tests/pixbuf-svg.c` covers SVG, SVGZ, and a sized load. An `<image>` that points at PNG or JPEG is not in the test yet. Nested images inside SVG go through whichever `libgdk_pixbuf-2.0.so.0` is already mapped. librsvg's RUNPATH points at the staged library, which was installed before SVG was enabled, so a process that has not already loaded the build-tree soname will decode those images without the SVG module. Pango pulls HarfBuzz for text. HarfBuzz's sources are C++. On the machine used for this build, `libharfbuzz.so.0` does not NEEDED `libstdc++`. That is a property of the distro package, not a reason to skip SVG. Distro libtiff's Lerc dependency still pulls `libstdc++` into the TIFF loader's process.

### P3. Formats gdk-pixbuf exposes only through glycin

WebP and AVIF from this table are done. The rows under them are still out of scope.

Prefer an existing external C gdk-pixbuf module when it matches the flags above. Otherwise write a thin in-tree module. Dependencies must be C, or an explicitly accepted C++ library with a C API. No Rust crate, including the ones glycin uses (`png`, `gif`, `zune-jpeg`, `jxl`, `image`, `image-webp`, `qoi`, `exr`, `hayro-jpeg2000`, `libopenraw`).

| Order | Format | Suggested library | Language and license | Flags |
| --- | --- | --- | --- | --- |
| 1 | WebP load, save, animation | libwebp. Done in-tree (`io-webp.c`), not `webp-pixbuf-loader` | libwebp is C, BSD-3-Clause. | Save has no options and is lossless. Animation uses a `GdkPixbufAnimation` subclass, per-frame delays, and the file's loop count. Decoded size uses `gdk_pixbuf_check_decode_size()`. Input stays ≤ 256 MiB and frames stay ≤ 4096. libwebp still rejects a side above 16383. |
| 2 | AVIF load, save (`quality`), and animation | Private libavif 1.2.1. Done in-tree (`io-avif.c`). The contrib loader was not used | C, BSD-2-Clause. Decode with dav1d. Encode with libaom. | rav1e, SVT-AV1, and libgav1 are off. `AVIF_LIBYUV=OFF` still compiles some in-tree libyuv C files into `libavif.so`. They are not a separate C++ library, and `libavif.so` does not NEEDED `libstdc++` or `libyuv`. A sequence is an animation. One frame stays a still. Decoded size uses `gdk_pixbuf_check_decode_size()`. Input stays ≤ 256 MiB. Frames stay ≤ 4096, and the frames together stay ≤ 1 GiB. |
| 3 | HEIC / HEIF load only | libheif C API, HEVC via libde265 | **C++** libraries with a C API. LGPL-3.0 for both, as published by those projects. Confirm the license text when adopting. | No pure-C HEVC decoder is identified here. This is the first format that requires accepting C++. Disable rav1e, x265 (GPL), and any Rust plugin. Skip HEIC rather than pull those in. Save is not required: the gdk-pixbuf module is not writable. |
| 4 | JPEG XL load only | libjxl C API | **C++**, BSD-3-Clause. Highway (SIMD) is C++, Apache-2.0 OR BSD-3-Clause. | Do not use the Rust `jxl` crate, and do not build glycin's GPL-3.0-or-later JXL editor. Save is not required. |
| 5 | QOI load | The reference `qoi.h` decoder, vendored | C. The upstream header is MIT. Confirm the comment in the file when vendoring. | Small enough to live in-tree. No save. The gdk-pixbuf glycin module has an empty signature, so sniffing is mime and extension. |
| 6 | OpenEXR load | OpenEXR | **C++**, BSD-3-Clause. | GdkPixbuf is 8-bit. Glycin's creator lists float formats. How the glycin *loader* quantizes EXR into 8-bit RGBA was not measured. A C++ dependency for a rarely used format waits until WebP and AVIF are done. |
| 7 | DDS load | None chosen | Glycin uses the Rust `image` crate. | No maintained C gdk-pixbuf loader was identified. Low priority. A later in-tree loader can cover uncompressed DDS only. Also resolve `image/x-dds` versus `image/vnd.ms-dds` against shared-mime-info before advertising a mime type. |
| — | RAW | Do not | LibRaw is **C++**, LGPL-2.1 OR CDDL-1.0. Glycin uses Rust `libopenraw`, LGPL-3.0-or-later, experimental, off by default. | The gdk-pixbuf module does not register the real camera mime types. Matching it would not make DNG or CR2 load. Leave it. |

libjpeg-turbo (already used, C, IJG / BSD-3-Clause / zlib) and libpng (already used, C, libpng license) stay. GIF stays on the in-tree decoder, not giflib. giflib (MIT, C) is only relevant as an optional SVG `<image>` decoder inside oss-fbs librsvg.

System libtiff on the machine used for the first build links libwebp, libzstd, liblzma, libjbig, libdeflate, and Lerc. Lerc needs `libstdc++`. That C++ runtime is not introduced by this fork's objects. The TIFF module's own `NEEDED` entries are `libtiff.so.6`, glib, and the gdk-pixbuf library. Replacing libtiff is not part of this plan.

### P4. Remove glycin code

Done. `abidiff` is not installed here. The equivalent check, before the deletion, was an empty diff of `nm -D --defined-only` names and of `readelf --dyn-syms` type, binding, and version fields against the shared library from before the decode-size helper. SONAME and NEEDED were unchanged. The same comparison after the deletion is recorded in "Done in this round".

Removed:

- `gdk-pixbuf/io-glycin-*.c` (including `io-glycin-utils.c`) and `io-glycin-utils.h`
- the `glycin` meson option, the `glycin-2` dependency lookup, and `glycin` in `builtin_loaders` choices
- `INCLUDE_glycin` branches and the `module (glycin_*)` declarations in `gdk-pixbuf-io.c`
- the `skip: glycin` flags on tests that still do real work. No test existed only to skip itself.

The C loaders, the Android sources, and the Windows GDI+ sources stay. `./build.sh` and `./build-asan.sh` no longer pass `-Dglycin=disabled`. Upstream `.gitlab-ci.yml` still clones glycin into its Fedora image. This tree has no option that links it, and the no-glycin job flags no longer pass `-Dglycin`.

The behavior notes above are the record of what those modules did. The pixel comparison is in `tests/parity-notes.md`. It did not need these sources back in the tree.

### P5. Hardening, sanitizers, fuzzing, parity tests

- **Budget.** Done. `gdk_pixbuf_check_decode_size()` rejects a non-positive side, a side above 65535, a channel count outside 1..8, or a `width * height * n_channels` product that overflows or exceeds 1 GiB. The 1 GiB figure is the same ceiling JPEG already sets on libjpeg's allocator. Invalid dimensions are `GDK_PIXBUF_ERROR_CORRUPT_IMAGE`. An over-budget product is `GDK_PIXBUF_ERROR_INSUFFICIENT_MEMORY`. The check uses the byte count of the buffer about to be allocated, not the file's sample count, and not rowstride padding. It is not a sandbox. Callers may still sandbox the process. `gdk_pixbuf_new()` itself is unchanged: `tests/cve-2015-4491.c` allocates through that function with a width the helper would reject, and that function has no `GError`. A full-size load of `tests/large.png` or `tests/large.jpg` is over the byte cap. The default suite does not load them.
- **Sanitizers.** Done. A second out-of-tree directory, not the default `build/`. The script reuses the unsanitized private libavif and librsvg already in `./deps/prefix` (run `./build.sh` once first). It records prefix `./prefix-asan` and does not install. It unsets `LD_PRELOAD` because `libgtk3-nocsd` is otherwise mapped before `libasan` and ASan refuses to start.

  ```sh
  ./build-asan.sh
  meson test -C build-asan --print-errorlogs
  ```

  That is `-Db_sanitize=address,undefined` plus the same loader flags and `-Dpkg_config_path` as `./build.sh`. Result this round: 28/28. `readelf -d` on `build-asan/gdk-pixbuf/libgdk_pixbuf-2.0.so.0` and the loader modules shows `libasan.so.8` and `libubsan.so.1`, and does not show glycin, rav1e, SVT-AV1, or libgav1. `libpixbufloader-avif.so` resolves `libavif.so.16` under `./deps/prefix`. `libpixbufloader-svg.so` resolves `librsvg-2.so.2` there. `build/gdk-pixbuf/libgdk_pixbuf-2.0.so.0` has no sanitizer runtime.

  The test environment, only when `b_sanitize` is not `none`, sets `LD_PRELOAD` empty and:

  - `ASAN_OPTIONS=halt_on_error=1:abort_on_error=1:print_summary=1:allocator_may_return_null=1:max_allocation_size_mb=100:soft_rss_limit_mb=512`
  - `UBSAN_OPTIONS=halt_on_error=1:abort_on_error=1:print_summary=1:print_stacktrace=1`

  `allocator_may_return_null=1` lets the fail corpus's multi-terabyte images take the loaders' NULL path. ASan's default aborts instead, including on `gdk_pixbuf_new` for a corrupt PNG. `max_allocation_size_mb=100` stands in for the 100 MiB `RLIMIT_DATA` in `pixbuf-randomly-modified`. That rlimit counts ASan's multi-terabyte shadow as data, so the test skips `setrlimit` when `__SANITIZE_ADDRESS__` is set. Without the allocation cap, one mutated image commits a multi-gigabyte `calloc` and the OOM killer sends SIGKILL, which is not a sanitizer report. `soft_rss_limit_mb=512` stops a run of smaller images from growing without bound. `WARNING: AddressSanitizer failed to allocate` on those rejected sizes is the soft-fail path, not a product bug.

  Findings fixed before the suite went green, all from `pixbuf-randomly-modified`:

  - ICO, ICNS, and ANI assembled a dword with `(byte << 24)` after the byte promoted to `int`. UBSan reports that when the byte is ≥ 128. The live readers now shift `guint32`. ICO width, height, and palette size use `ico_read_le32`. A palette size that would overflow the following `* 4` is rejected.
  - An empty input made `g_malloc(0)` return NULL and `memmove` reject it. The mutator returns without copying an empty file.
  - QTIF's area-prepared handler incremented the update counter and left the prepare counter at 0, so `free_loader` called `prepared_func` a second time. `gdk_pixbuf_loader_prepare` replaced `priv->animation` and leaked the first `GdkPixbufNonAnim` (32 bytes). The handler now counts the prepare, and a second prepare drops the previous animation.

- **Fuzz.** Done. `fuzz/pixbuf-loader-fuzzer.c` is one `LLVMFuzzerTestOneInput` per built loader (`fuzz-png`, `fuzz-jpeg`, `fuzz-gif`, `fuzz-tiff`, `fuzz-bmp`, `fuzz-ico`, `fuzz-xpm`, `fuzz-xbm`, `fuzz-pnm`, `fuzz-tga`, `fuzz-webp`, `fuzz-avif`, `fuzz-svg`, `fuzz-ani`, `fuzz-icns`, `fuzz-qtif` on this configuration). Each calls `gdk_pixbuf_loader_new_with_type()` so the module's `begin_load`, `load_increment`, and `stop_load` run, which is where `gdk_pixbuf_check_decode_size()` rejects an over-budget image. XPM is selected as `legacy-xpm`. ANI and QTIF do not allocate pixels themselves; a nested image still goes through a loader that does. Android and GDI+ are not built here, so `wbmp`, `heic`, `emf`, and `wmf` have no binary unless those loaders are turned on. The harness ignores an input larger than 4 MiB. `./build-fuzz.sh` configures `build-fuzz/` with clang, `-Db_sanitize=address,undefined`, `-Db_lundef=false`, and `-Dfuzzing=libfuzzer`. It does not install. Modules are compiled with `-fsanitize=fuzzer-no-link`. UBSan's function-type check is off in this build: GObject's marshal calls a `GdkPixbufLoader *` handler through `void *`, and a valid ANI aborts otherwise. `query-loaders` links `libclang_rt.fuzzer_no_main` so it can dlopen the modules while writing `loaders.cache`. The fuzz binaries link `-fsanitize=fuzzer`. Set `GDK_PIXBUF_MODULE_FILE` to `build-fuzz/gdk-pixbuf/loaders.cache`, put `build-fuzz/gdk-pixbuf` and `deps/prefix/lib` on `LD_LIBRARY_PATH`, unset `LD_PRELOAD`, and set `ASAN_OPTIONS=halt_on_error=1:abort_on_error=1:print_summary=1:allocator_may_return_null=1:max_allocation_size_mb=100:soft_rss_limit_mb=512`. Then `build-fuzz/fuzz/fuzz-png corpus -max_len=4194304`. `-Dfuzzing=standalone` builds the same entry point with a file-reading `main` and does not need libFuzzer. `./build.sh` and `./build-asan.sh` stay at `-Dfuzzing=none`. `pixbuf-fail` and `pixbuf-randomly-modified` stay. oss-fbs librsvg's `fuzz-css`, `fuzz-afl`, and `fuzz-bmp` stay in that project.
- **Parity corpus.** Done. A glycin-enabled gdk-pixbuf 2.44.8 (glycin 2.2.beta at `cf6d318`, profile `dev`) was run in its own process beside this fork. It was not linked into this tree and was not installed. The corpus covered PNG, JPEG, GIF delay and disposal, TIFF, BMP, ICO, XPM, XBM, PNM, TGA, a still WebP, a still AVIF (lossless and quality 50), and SVG, each at native size and at a requested size, plus orientation, ICC presence, and DPI. Full notes are in `tests/parity-notes.md`. C loaders were not changed.

  Pixels matched, aside from glycin's `orientation=1` on files with no tag, for PNG, the animated GIF fixtures, BMP, ICO, TGA, a valid PPM, lossless WebP, both AVIF stills, and a solid red SVG. `cat.jpg` stayed within 1 RGB level.

  Differences that remain:

  - ICC is present only on the C PNG and JPEG loaders. The profile bytes matched across those two files. Do not drop the option.
  - JPEG native samples differ by at most 3 on the small fixtures. `bug753605-atsize.jpg` is exact on most pixels; 16 samples in the bottom-right corner differ by 11–94. A requested 5×4 on the small JPEGs differs by up to 45 because libjpeg scales by 1, 1/2, 1/4, or 1/8 and the loader scales again, while glycin decodes at the requested size.
  - `transparent.gif` (file delay 0) and `loop-once.gif` (no graphic-control extension) match as static images. The C iterator reports 100 ms. Glycin reports a static image.
  - `dpi.tiff` has unassociated alpha. Alpha matches. C color is premultiplied. `valid.1.tiff` matches in RGB; C adds opaque alpha, and a 5×4 scale differs by at most 1. Tag 6 is the libtiff remap above.
  - `valid.1.xpm` differs by at most 1 per channel.
  - `valid.1.xbm` loads in C (20×20, hot spots 10, 10). The glycin wrapper rejects it. The XBM glycin config has no content magic, and the wrapper sniffs a temporary file.
  - `bug775232.pnm` fails on both sides, with different error strings.
  - SVG text differs (oss-fbs librsvg 2.63.5 against Debian librsvg 2.60.0). The solid SVG matched.
  - `tests/dpi.png` text chunks after `IDAT` appear as `tEXt::` options only on the glycin side when loaded through `GdkPixbufLoader`.
- **Thumbnailer.** This fork builds the C thumbnailer. Upstream disables it on Linux when glycin is enabled and points people at glycin-thumbnailer. Keep the C one.

### P6. Tracking upstream

Remote `upstream` fetches `https://gitlab.gnome.org/GNOME/gdk-pixbuf.git` and its push URL is `DISABLED`.

On a fetch:

- Cherry-pick fixes under `gdk-pixbuf/io-*.c` (not `io-glycin-*`), `gdk-pixbuf-io.c`, `gdk-pixbuf-loader.c`, `gdk-pixbuf.c`, and `pixops/` when they are bug or security fixes.
- Read glycin commits for behavior this plan still owes (save options, animation delay, the XPM split). Do not compile them.
- Draft MR [!197](https://gitlab.gnome.org/GNOME/gdk-pixbuf/-/merge_requests/197) (`drop-legacy-loaders` / `drop-loaders`) deletes every loader except GDI+ and glycin and points at [ebassi/gdk-pixbuf-extra](https://gitlab.gnome.org/ebassi/gdk-pixbuf-extra). It had not landed on master at `f46494e2c`. If it lands, this fork keeps the loaders and also watches gdk-pixbuf-extra for C fixes. Do not follow the deletion.
- Ignore translation-only commits unless cutting a release.

## Unverified

Not executed, or not fully read. Do not treat these as measured.

- Pixel equality of AVIF animation and of a finite WebP loop against glycin. The still-image comparison is in `tests/parity-notes.md`. This fork's own tests cover AVIF frame timing and repetition, and WebP loop counts of 0, 1, and 2. They also check this fork against itself (JPEG DPI round-trip, WebP lossless round-trip, AVIF quality-100 round-trip, SVG red pixel, ICO clamped palette color, XPM file and inline data).
- The strings inside `gly_image_get_metadata_keys()` (XMP packet versus a parsed key, and whether ICC ever appears there).
- Decoded pixels when the file has CICP data and transformations are left off, which is what the gdk-pixbuf glycin wrapper does.
- How glycin turns OpenEXR and high-bit-depth TIFF into 8-bit GdkPixbuf samples.
- The correct DDS mime type in shared-mime-info.
- Current libheif and libde265 license files. Confirm them if those formats are adopted. HarfBuzz is on the SVG link line through Pango. This machine's `libharfbuzz.so.0` NEEDs glib, freetype, graphite2, libm, and libc. It does not NEEDED `libstdc++`.
- The `qoi.h` license comment, at the moment it is vendored.
- Whether any glycin release newer than the README fetched for this plan added ICNS, ANI, or QTIF. Gdk-pixbuf 2.44.8 and master `f46494e2c` do not have modules for them.
- An SVG `<image>` that points at PNG or JPEG. The loader can render a plain SVG and an SVGZ. Nested images were not exercised.

Verified this round, so they are no longer open questions:

- The CVE-2026-16768 patch was read line by line. The port differs where the upstream clamp indexes an empty palette.
- libavif's contrib loader and `webp-pixbuf-loader` were not adopted. The in-tree modules are what the tests run.
- Private libavif's NEEDED list is libm, libdav1d, libaom, and libc. oss-fbs librsvg has no `rustc` or `rust_eh_personality` strings.
