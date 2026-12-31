# Plan: pure-C gdk-pixbuf, without glycin

Planning only. No new loader is implemented here.

Sources for the matrix and the behavior notes:

- This tree at 2.44.8 (`io-*.c`, `io-glycin-*.c`, `gdk-pixbuf/meson.build`, `gdk-pixbuf-io.c`, `gdk-pixbuf-loader.c`, `NEWS`). Master at `f46494e2c` still has the same loader set; the only loader diff after the tag is a one-line glycin TIFF save fix and the JPEG ICC-size fix already cherry-picked.
- Glycin's own format list: [README](https://gitlab.gnome.org/GNOME/glycin/-/raw/main/README.md) and the [format table](https://gnome.pages.gitlab.gnome.org/glycin/) fetched while writing this plan.
- SVG loader: [oss-fbs/librsvg](https://github.com/oss-fbs/librsvg) `README.md` and `gdk-pixbuf-loader/io-svg.c` on `main`.

"Gdk-pixbuf via glycin" means a format that has an `io-glycin-*.c` module in 2.44.8. "Glycin only" means glycin's loaders can decode it, but gdk-pixbuf does not ship a module, so applications that use gdk-pixbuf do not see it.

## Priority

1. **Keep the ABI and take C security fixes.** Do this before any new format.
2. **Repair small gaps in loaders we already build** (XPM file association, JPEG save DPI).
3. **SVG**, using the pure-C librsvg from oss-fbs, as an external gdk-pixbuf module.
4. **WebP, then AVIF**, the formats glycin-enabled gdk-pixbuf actually saves as well as loads.
5. **HEIF and JPEG XL load**, accepting a C++ library if no C decoder is good enough. Do not take a Rust decoder.
6. **QOI**, a small C loader. **OpenEXR** and **DDS** only after the formats above.
7. **Leave camera RAW, JPEG 2000, and Radiance** out. Gdk-pixbuf's glycin path does not usefully expose them.
8. **Delete the unbuilt glycin sources** once the replacements we commit to are tested.
9. **Sanitizers, fuzzing, and a parity corpus** run alongside 4–8, not after them.

## 1. Format matrix

Load / save / animation, as gdk-pixbuf exposes them. Animation means a `GdkPixbufAnimation` from the loader (the API is deprecated upstream and must still work). "Generic" means the glycin wrapper builds an animation when the first frame's delay is non-zero (`io-glycin-utils.c`).

| Format | In-tree C | Gdk-pixbuf via glycin | Notes |
| --- | --- | --- | --- |
| PNG | Load, save, no animation | Load, save, animation if the frame delay is non-zero | Save options match: `compression`, `icc-profile`, `x-dpi`, `y-dpi`, `tEXt::*`. C does not decode APNG as animation. |
| JPEG | Load, save, n/a | Load, save, n/a | C save accepts `quality` and `icc-profile` only. Glycin save also accepts `x-dpi` and `y-dpi`. |
| TIFF | Load, save, no animation | Load, save, generic only | C save also accepts `bits-per-sample` and `compression`, which the glycin module does not advertise. C load sets `multipage`, `bits-per-sample`, `compression`. |
| GIF | Load, no save, animation | Load, no save, generic animation | Glycin's own creator can encode GIF. The gdk-pixbuf module is not `GDK_PIXBUF_FORMAT_WRITABLE`. Do not add GIF save for parity. |
| BMP | Load, save | Load, save | Neither module advertises save options. |
| ICO and CUR | Load, save | Load, save | Both advertise `.ico` and `.cur`. C save accepts `depth`, `x_hot`, `y_hot`. The glycin module accepts no save options. |
| ANI | Load, animation through the incremental callback | Not a gdk-pixbuf glycin module | Keep the C loader. |
| XBM | Load | Load | C sets `x_hot` / `y_hot`. |
| XPM | Load by signature only | Load, extension `.xpm`, format name `xpm` | C format name is `legacy-xpm` and the extension list is empty. See priority 2. |
| PNM (pbm, pgm, ppm) | Load | Load | Neither gdk-pixbuf module is writable. |
| TGA | Load | Load | Glycin can encode TGA. The gdk-pixbuf module is not writable. |
| ICNS | Load | No | Keep the C loader. `fill_info` says `"GPL"`; the file header is LGPL-2.1-or-later, same as the library. |
| QTIF | Load | No | Keep the C loader. |
| SVG and SVGZ | No | Load, `GDK_PIXBUF_FORMAT_SCALABLE`, no save | Intended replacement is oss-fbs librsvg. Its loader sets the same flag, mime types, and extensions (`svg`, `svgz`, `svg.gz`). |
| WebP | No | Load, save, generic animation | Save accepts no options. |
| AVIF | No | Load, save (`quality`), generic animation | Glycin's libheif loader reports AVIF animation. |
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
- Does **not** set an `icc-profile` option. The ICC tests are skipped when the glycin loader is enabled (`tests/meson.build`).

The C loaders:

- JPEG and TIFF set `orientation` from the Exif / TIFF tag and also leave pixels unrotated. TIFF's comment in `io-tiff.c` describes a known quirk: libtiff treats orientations 5–8 like 1–4, and the loader remaps the tag so `gdk_pixbuf_apply_embedded_orientation()` still works.
- JPEG, PNG, and TIFF store `icc-profile` as base64. PNG also stores `tEXt` chunks as `tEXt::<key>`. JPEG stores a COM marker as `comment`.
- JPEG, PNG, and TIFF store `x-dpi` and `y-dpi` when the file has a density.
- ANI stores `Title` and `Author`. ICO, XBM, and XPM store `x_hot` and `y_hot` when present.

Keep the C behavior where it is richer (ICC option, TIFF extra tags, ICO hot-spot save options). Do not drop ICC to imitate the glycin wrapper.

The one real save gap in a loader we already ship: JPEG save must accept `x-dpi` and `y-dpi`, as `io-glycin-jpeg.c` does. PNG and TIFF already accept them.

CICP and XMP exist in glycin's decoders. The gdk-pixbuf wrapper does not apply CICP and only forwards whatever metadata keys the glycin API returns. The key names were not executed against glycin in this work. Do not invent a new pixbuf option for CICP unless a parity test shows a visible mismatch.

Neither path runs Little CMS or converts pixels to sRGB. `gly_loader_set_color_convert_icc_srgb` exists in libglycin and is not called here. Do not add color conversion by default. That would change pixels relative to both the C loaders and the current glycin gdk-pixbuf path.

### Size, memory, scaling

- The JPEG loader sets libjpeg `max_memory_to_use` to 1 GiB after the header is read. Other C loaders reject some dimension overflows (TIFF checks against `G_MAXINT`, BMP and ICO check sizes) but there is no shared decoded-byte budget.
- Glycin's sandbox, on Linux, is a separate process: bubblewrap or `flatpak-spawn`, a seccomp allow-list, and `setrlimit` / `prlimit`. The gdk-pixbuf wrapper does not set that limit itself. An in-process C loader cannot match that isolation. The practical replacement is a single maximum width, height, and decoded-byte count checked before allocation, used by every loader, plus fuzzing.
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
- Before deleting glycin sources, run `abidiff` against the library built in this round so the removal does not change exported symbols. Glycin symbols are not part of the shared library when glycin is disabled. That was true of this build. Re-check after the deletion.

## 3. What to do, in order

### P0. Security and upstream C fixes

Already on `pure-c`, cherry-picked from master:

- JPEG: zero `icc_profile_size` and `icc_profile_size_allocated` when the profile buffer is freed on the error path (`efe658674`).
- `gdk_pixbuf_constructed`: compute the byte size with `gsize`, not `gint` (`7c399d4d5`).

Not applied, and not on master or 2.44.8 at the time of this clone:

- **CVE-2026-16768**, ICO palette index not checked against the palette size. Branch `avovk/cve-2026-16768`, commit `2663fccc4`, "ico: Protect against out-of-bounds palette index", closes upstream issue 302. Read the 23-line change, add a regression test if the commit does not include one, then cherry-pick. It is a heap over-read in a loader this fork enables.

Do not merge glycin-only commits. Do read them when they describe orientation, DPI, animation delay, or save options.

### P1. Gaps in loaders that already build

- **XPM files.** `io-xpm.c` still recognizes `/* XPM */` and `image/x-xpixmap`, but `extensions` is `{ NULL }` and `info->name` is `legacy-xpm`. Upstream did that so that glycin's module would own `.xpm` files, and the old code would serve only `gdk_pixbuf_new_from_xpm_data` (NEWS 2.44.6). With glycin disabled, extension lookup does not find this loader. Put `xpm` back in the extension list. Keep the module findable as `legacy-xpm` for `gdk_pixbuf_new_from_xpm_data`, or update that one call site in the same change. Add a test that loads a `.xpm` file and a test that loads inline XPM data.
- **JPEG save DPI.** Accept `x-dpi` and `y-dpi` in `gdk_pixbuf__jpeg_is_save_option_supported` and write them, matching `io-glycin-jpeg.c`. Cover it in `pixbuf-save` or `pixbuf-dpi`.
- Leave TIFF's extra save options and the ICO `depth` / hot-spot options in place. They are a superset of the glycin modules.

### P2. SVG via oss-fbs librsvg

Use [https://github.com/oss-fbs/librsvg](https://github.com/oss-fbs/librsvg) (version called out in its README at the time of writing: 2.63.5). Do not write a new SVG parser, and do not link GNOME librsvg (that stack is Rust).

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

Integration work when this is implemented: build oss-fbs librsvg against this gdk-pixbuf, install its loader into this tree's module directory, and test SVG, SVGZ, a sized load, and an `<image>` that points at PNG and JPEG. Pango pulls HarfBuzz for text. HarfBuzz is C++. That is a transitive C++ dependency of text in SVG, not of the librsvg sources. Flag it in the build notes. Do not treat it as a reason to skip SVG.

### P3. Formats gdk-pixbuf exposes only through glycin

Prefer an existing external C gdk-pixbuf module when it matches the flags above. Otherwise write a thin in-tree module. Dependencies must be C, or an explicitly accepted C++ library with a C API. No Rust crate, including the ones glycin uses (`png`, `gif`, `zune-jpeg`, `jxl`, `image`, `image-webp`, `qoi`, `exr`, `hayro-jpeg2000`, `libopenraw`).

| Order | Format | Suggested library | Language and license | Flags |
| --- | --- | --- | --- | --- |
| 1 | WebP load, save, animation | libwebp, and evaluate `webp-pixbuf-loader` | libwebp is C, BSD-3-Clause. `webp-pixbuf-loader` is C, LGPL-2.0-or-later (Debian `LICENSE.LGPL-2`). | Glycin's gdk-pixbuf module saves with no options and animates when the frame delay is non-zero. Whether `webp-pixbuf-loader` does animation and save was not read. If it does not, write an in-tree module on libwebp (`libwebp` demux for animation) instead of shipping a partial loader. |
| 2 | AVIF load and save (`quality`) | libavif, which already ships `contrib/gdk-pixbuf/loader.c` | C, BSD-2-Clause for libavif and that loader. Decode with dav1d (C, BSD-2-Clause). Encode with libaom (C, BSD-2-Clause). | Do not enable rav1e (Rust) or SVT-AV1 (C++). Animation support of the contrib loader was not read past `fill_info` (`WRITABLE \| THREADSAFE`). Confirm animation and incremental load before calling it done. |
| 3 | HEIC / HEIF load only | libheif C API, HEVC via libde265 | **C++** libraries with a C API. LGPL-3.0 for both, as published by those projects. Confirm the license text when adopting. | No pure-C HEVC decoder is identified here. This is the first format that requires accepting C++. Disable rav1e, x265 (GPL), and any Rust plugin. Skip HEIC rather than pull those in. Save is not required: the gdk-pixbuf module is not writable. |
| 4 | JPEG XL load only | libjxl C API | **C++**, BSD-3-Clause. Highway (SIMD) is C++, Apache-2.0 OR BSD-3-Clause. | Do not use the Rust `jxl` crate, and do not build glycin's GPL-3.0-or-later JXL editor. Save is not required. |
| 5 | QOI load | The reference `qoi.h` decoder, vendored | C. The upstream header is MIT. Confirm the comment in the file when vendoring. | Small enough to live in-tree. No save. The gdk-pixbuf glycin module has an empty signature, so sniffing is mime and extension. |
| 6 | OpenEXR load | OpenEXR | **C++**, BSD-3-Clause. | GdkPixbuf is 8-bit. Glycin's creator lists float formats. How the glycin *loader* quantizes EXR into 8-bit RGBA was not measured. A C++ dependency for a rarely used format waits until WebP and AVIF are done. |
| 7 | DDS load | None chosen | Glycin uses the Rust `image` crate. | No maintained C gdk-pixbuf loader was identified. Low priority. A later in-tree loader can cover uncompressed DDS only. Also resolve `image/x-dds` versus `image/vnd.ms-dds` against shared-mime-info before advertising a mime type. |
| — | RAW | Do not | LibRaw is **C++**, LGPL-2.1 OR CDDL-1.0. Glycin uses Rust `libopenraw`, LGPL-3.0-or-later, experimental, off by default. | The gdk-pixbuf module does not register the real camera mime types. Matching it would not make DNG or CR2 load. Leave it. |

libjpeg-turbo (already used, C, IJG / BSD-3-Clause / zlib) and libpng (already used, C, libpng license) stay. GIF stays on the in-tree decoder, not giflib. giflib (MIT, C) is only relevant as an optional SVG `<image>` decoder inside oss-fbs librsvg.

System libtiff on the machine used for the first build links libwebp, libzstd, liblzma, libjbig, libdeflate, and Lerc. Lerc needs `libstdc++`. That C++ runtime is not introduced by this fork's objects. The TIFF module's own `NEEDED` entries are `libtiff.so.6`, glib, and the gdk-pixbuf library. Replacing libtiff is not part of this plan.

### P4. Remove glycin code

The sources are still in the tree and are not compiled when glycin is disabled. Leave them until the SVG loader and the WebP loader are in and tested, so behavior can still be read from `io-glycin-utils.c`.

Then delete:

- `gdk-pixbuf/io-glycin-*.c` and `io-glycin-utils.h`
- the `glycin` meson option, the `glycin-2` dependency lookup, and `glycin` in `builtin_loaders` choices
- `INCLUDE_glycin` branches and the `module (glycin_*)` declarations in `gdk-pixbuf-io.c`
- tests that only exist to skip themselves when glycin is on

Do not remove the C loaders, the Android sources (they are unbuilt on Linux and are C), or the Windows GDI+ sources.

After deletion, `abidiff` the shared library against the pre-deletion build and re-run `meson test`.

### P5. Hardening, sanitizers, fuzzing, parity tests

- **Budget.** One helper used by every loader: reject width, height, or `width * height * channels` above a documented cap before allocating. Start from the JPEG 1 GiB ceiling and the dimension checks already in TIFF, BMP, and ICO. Make the failure a `GDK_PIXBUF_ERROR_INSUFFICIENT_MEMORY` or `CORRUPT_IMAGE`, consistent with the loader that already fails that way. This is not a sandbox. Say so in comments and in the README note if one is added.
- **Sanitizers.** A second build directory, not the default `build/`:

  ```sh
  meson setup build-san -Db_sanitize=address,undefined --prefix="$PWD/prefix-san" \
    -Dglycin=disabled -Dandroid=disabled -Dpng=enabled -Djpeg=enabled \
    -Dtiff=enabled -Dgif=enabled -Dothers=enabled -Dlegacy_xpm=enabled \
    -Dintrospection=disabled -Ddocumentation=false -Dman=false -Dinstalled_tests=false
  meson compile -C build-san && meson test -C build-san
  ```

  Not run for this plan.

- **Fuzz.** There is no in-tree fuzz target today. Add one `LLVMFuzzerTestOneInput` per loader that feeds `load_increment` and then `stop_load`, with a tight allocation cap. The existing `pixbuf-fail` and `pixbuf-randomly-modified` tests stay. oss-fbs librsvg has its own `fuzz-css`, `fuzz-afl`, and `fuzz-bmp` targets. Those stay in that project. Wire them only if we vendor that tree.
- **Parity corpus.** Not run, because glycin is not installed here and was not built. When a glycin-enabled gdk-pixbuf 2.44.x can be run read-only beside this fork, compare: PNG, JPEG, GIF (including delay and disposal), TIFF, BMP, ICO, XPM, XBM, PNM, TGA, WebP, AVIF, SVG at a requested size, a file with an Exif orientation other than 1, a file with an ICC profile, and DPI. Compare dimensions, the `orientation` / `icc-profile` / `x-dpi` / `y-dpi` options, and pixels. Allow a documented tolerance only where a decoder is known to differ (JPEG IDCT, SVG text rasterization). Record mismatches instead of silently changing the C loader.
- **Thumbnailer.** This fork builds the C thumbnailer. Upstream disables it on Linux when glycin is enabled and points people at glycin-thumbnailer. Keep the C one.

### P6. Tracking upstream

Remote `upstream` fetches `https://gitlab.gnome.org/GNOME/gdk-pixbuf.git` and its push URL is `DISABLED`.

On a fetch:

- Cherry-pick fixes under `gdk-pixbuf/io-*.c` (not `io-glycin-*`), `gdk-pixbuf-io.c`, `gdk-pixbuf-loader.c`, `gdk-pixbuf.c`, and `pixops/` when they are bug or security fixes.
- Read glycin commits for behavior this plan still owes (save options, animation delay, the XPM split). Do not compile them.
- Draft MR [!197](https://gitlab.gnome.org/GNOME/gdk-pixbuf/-/merge_requests/197) (`drop-legacy-loaders` / `drop-loaders`) deletes every loader except GDI+ and glycin and points at [ebassi/gdk-pixbuf-extra](https://gitlab.gnome.org/ebassi/gdk-pixbuf-extra). It had not landed on master at `f46494e2c`. If it lands, this fork keeps the loaders and also watches gdk-pixbuf-extra for C fixes. Do not follow the deletion.
- Ignore translation-only commits unless cutting a release.

## Unverified

Not executed or not fully read. Do not treat these as measured.

- Pixel equality against a glycin-enabled gdk-pixbuf. No such binary was built.
- The strings inside `gly_image_get_metadata_keys()` (XMP packet versus a parsed key, and whether ICC ever appears there).
- Decoded pixels when the file has CICP data and transformations are left off, which is what the gdk-pixbuf glycin wrapper does.
- Animation and incremental behavior of libavif's `contrib/gdk-pixbuf` loader, and of `webp-pixbuf-loader`.
- How glycin turns OpenEXR and high-bit-depth TIFF into 8-bit GdkPixbuf samples.
- The correct DDS mime type in shared-mime-info.
- A line-by-line review of the unmerged CVE-2026-16768 patch. Only the commit message and diff stat were read.
- Current libheif and libde265 license files, and whether this machine's Pango is linked to HarfBuzz. Both are expected (LGPL-3.0, and HarfBuzz as C++) and must be confirmed when those dependencies are added.
- The `qoi.h` license comment, at the moment it is vendored.
- Whether any glycin release newer than the README fetched for this plan added ICNS, ANI, or QTIF. Gdk-pixbuf 2.44.8 and master `f46494e2c` do not have modules for them.
