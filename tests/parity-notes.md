# Pixel comparison against a glycin-enabled gdk-pixbuf

Compared this fork's C loaders with a separate glycin-enabled gdk-pixbuf 2.44.8. The C loaders were not changed afterward. AVIF animation and finite WebP loop counts were not part of this pass.

The comparison tree is `a separate checkout`. It is not part of this repository, and it is not installed into `/`, `/usr`, `./prefix`, or `./deps/prefix`.

## Method

Two processes. The libraries share the soname `libgdk_pixbuf-2.0.so.0`, so they were not loaded together.

| Side | Binary | What it links |
| --- | --- | --- |
| This fork | `build/gdk-pixbuf/libgdk_pixbuf-2.0.so.0` from `pure-c` at `48f242449` | In-tree C loaders. SVG uses oss-fbs librsvg 2.63.5. AVIF uses private libavif 1.2.1 with dav1d and libaom. |
| Glycin | Upstream tag 2.44.8 (`0bd66153`), glycin enabled, in-tree PNG/JPEG/GIF/TIFF/other C loaders disabled. Run from that tree's `build/`, not from an install prefix. | glycin 2.2.beta (`cf6d31827fbb37c53a37441626318b136dfa070e`, `2.2.beta-6-gcf6d318`). Meson profile `dev`, LTO off. Loaders: `glycin-image-rs`, `glycin-svg` (Debian librsvg 2.60.0), `glycin-heif` (libheif 1.23.7) for AVIF. |

Each process had its own `GDK_PIXBUF_MODULE_FILE` and `GDK_PIXBUF_MODULEDIR`. `LD_PRELOAD` was unset. The glycin process also had `GLYCIN_DATA_DIR` pointed at that tree's staged `share` directory, where `glycin-loaders/2+/conf.d` lives. Without that variable glycin reports that no loaders are configured.

The harness is `GdkPixbufLoader`. It writes the whole file, optionally calls `gdk_pixbuf_loader_set_size`, and reads `gdk_pixbuf_loader_get_animation`. Each frame's hash is SHA-256 of tightly packed pixels (`width * n_channels` per row). Row-stride padding is not hashed. The iterator stops after 24 frames, on a negative delay, or when a later frame repeats frame 0. A delay of 0 is advanced by 1 ms so the iterator can move; the recorded delay is the value the loader reported. `gdk_pixbuf_animation_iter_get_delay_time` returns -1 for a static image.

Sizes: the file's own size, then a requested 5×4. The 2×2 red SVG was requested at 4×4 instead. `tests/large.png` and `tests/large.jpg` were not used.

XBM and PNM were opened with `gdk_pixbuf_loader_new_with_type("xbm")` or `("pnm")`. The content sniffer rejects this tree's XBM (`#define ...`) and `valid.1.ppm` (`P6` with a comment glued to the magic). XPM stayed on the sniffer. The C format name is `legacy-xpm` and the glycin format name is `xpm`.

Generated files, not checked into `tests/`:

- `orientation-6.tiff`: 4×2 uncompressed RGB, orientation tag 6, 300 and 600 pixels per inch. Row 0 is red, green, blue, yellow. Row 1 is black, white, `(128,0,0)`, `(0,128,255)`.
- `pattern.webp`: 8×8 lossless RGBA. `R = x*30`, `G = y*30`, `B = 255-x*20`, `A = 128` on the first row or column and 255 elsewhere.
- `pattern-q100.avif` and `pattern-q50.avif`: the same pattern. Quality 100 uses an identity matrix, full range, and YUV 4:4:4. Quality 50 does not.
- `red-2x2.svg`: a 2×2 rectangle filled `#ff0000`.
- `text.svg`: 64×24, white background, the string `Ag` in sans-serif at 16 px.

## Matches

Pixels matched at both sizes. Glycin also set `orientation=1` on every image that has no orientation tag. The C loaders omitted that option. That pair is listed once under "Orientation option", not repeated per file.

- PNG: `tests/dpi.png` (48×48, `x-dpi` 300, `y-dpi` 600), `tests/icc-profile.png` (DPI 90/90), `tests/test-images/randomly-modified/valid.1.png`.
- GIF, pixels and per-frame delays: `tests/test-animation.gif` (10 frames, 100 ms), `tests/test-images/gif-test-suite/animation.gif`, `dispose-none.gif`, `dispose-keep.gif`, and `dispose-restore-background.gif` (4 frames, 500 ms each). The file delays are 50 centiseconds. Disposal frames matched, including restore-to-background.
- BMP: `valid.1.bmp`, `tests/test-images/reftests/mandatory-bitmasks.bmp`.
- ICO: `squares.ico`, `bug785447.ico`.
- TGA: `gtk-logo-32bpp-top-left.tga`, `gtk-logo-rle-24bpp-top-left.tga`, `valid.1.tga`.
- PNM: `valid.1.ppm`.
- WebP: the generated lossless 8×8 pattern.
- AVIF: the same pattern at quality 100 and quality 50, including the 5×4 decode. Both files are a single frame.
- SVG: the 2×2 red rectangle, at 2×2 and at 4×4.

`tests/test-images/reftests/cat.jpg` differs by at most 1 level per RGB channel at both sizes. Both sides report DPI 72/72. That gap is inside JPEG decoder tolerance.

## Differences

### Orientation option

Glycin's wrapper stores `gly_image_get_transformation_orientation()` with transformations left off, so a file with no tag still gets `orientation=1`. The C loaders set `orientation` only when the format has a tag they report. Pixels in this section's other files were already equal aside from that option.

The one value disagreement is the generated TIFF with tag 6. See TIFF below.

### ICC profile

`tests/icc-profile.png` and `tests/icc-profile.jpeg` carry the same profile. The C loaders set `icc-profile` (SHA-256 `c6e2ff30a2e4475ade9a321c45a5a9a29af83fe302cb5a6ca9f25090bc19c0ee`, 10156 bytes). The glycin wrapper does not set that option. DPI on those files matched (PNG 90/90, JPEG 89/89). PNG pixels matched. JPEG pixels are under JPEG below. The C option stays.

### PNG text after IDAT

`tests/dpi.png` has `tEXt` chunks `date:create` and `date:modify` after `IDAT`. The glycin loader set `tEXt::date:create` and `tEXt::date:modify`. The C loader, through `GdkPixbufLoader`, did not. The incremental PNG reader copies text from the info callback, which runs before those chunks. This pass did not also call the one-shot reader. Pixels and DPI matched.

### JPEG pixels

Dimensions matched on every JPEG, at native size and at 5×4. No file here carried an Exif orientation other than the absent-versus-1 case above.

| File | Native max RGB delta | 5×4 max RGB delta |
| --- | --- | --- |
| `cat.jpg` | 1 | 1 |
| `tests/dpi.jpeg` | 3 | 41 |
| `tests/icc-profile.jpeg` | 3 | 45 |
| `tests/bug753605-atsize.jpg` | 94 | 4 |

`dpi.jpeg` is 48×48. 1006 of 2304 pixels differ, 1003 of those by at most 2, and 3 by 3. `bug753605-atsize.jpg` is 500×500 RGB with no DPI option on either side (the JFIF header is an aspect ratio, 1×1). Of 250000 pixels, 161931 match, 87599 differ by 1 or 2, 454 differ by 3–10, and 16 differ by 11–94. Those 16 sit in the bottom-right corner. The largest is 94 at (496, 497): C `(158,113,90)`, glycin `(64,28,14)`. Channel means differ by less than 1. This is a decoder difference on a few samples, with the rest inside ordinary IDCT noise.

The 5×4 gaps on `dpi.jpeg` and `icc-profile.jpeg` follow the scale paths. The C JPEG loader picks a libjpeg scale of 1, 1/2, 1/4, or 1/8, and `GdkPixbufLoader` scales again when that is not the requested size. Glycin decodes at the requested size.

### GIF delay on a static frame

`transparent.gif` has one graphic-control extension with delay 0. `loop-once.gif` has none. Both loaders treat the image as static (`gdk_pixbuf_animation_is_static_image` is true) and the visible frame matches, at native size and at 5×4.

The C iterator reports 100 ms. `io-gif.c` replaces a delay of 0 with 100 ms. The glycin wrapper builds an animation only when the first frame delay is non-zero, so the iterator reports -1.

The animated fixtures above are the ones whose delays and disposal pixels matched.

### TIFF

`tests/dpi.tiff` is 48×48 RGBA, deflate, photometric RGB, 8 bits, four samples, `ExtraSamples` 2 (unassociated alpha), orientation tag 1. Both sides report `x-dpi` 300 and `y-dpi` 600. The resolution unit in the file is centimeter; the stored rationals convert to those DPI values, and both loaders agree. The C loader does not set `orientation`, which matches tag 1. Glycin sets `orientation=1`.

Alpha bytes match on all 2304 pixels. RGB matches on 1389 pixels. On the other 915, C's RGB equals glycin's RGB multiplied by `alpha/255`, within 1 level. Fully transparent pixels are `(0,0,0,0)` on the C side and white with alpha 0 on the glycin side, which is that same relation. The C path is `TIFFReadRGBAImageOriented`. At 5×4 the max RGB delta is 44, on top of the same alpha relationship.

`tests/test-images/randomly-modified/valid.1.tiff` is 47×48. RGB matches at native size. The C buffer is RGBA with alpha 255 on every pixel. Glycin is RGB. DPI is 1200/1200 on both. At 5×4 the max RGB delta is 1, and the channel counts stay 4 and 3.

The generated orientation-6 file: glycin returns the stored scanlines, RGB, and `orientation=6`. The C loader returns each row reversed, RGBA with alpha 255, and `orientation=7`. All 8 pixels differ; the max RGB delta is 255. DPI is 300/600 on both. `io-tiff.c` documents this. libtiff treats tags 5–8 like tags 1–4 (no width/height swap). Tag 6 is handled like a horizontal mirror. The loader then reports 7 so `gdk_pixbuf_apply_embedded_orientation()` can compensate. Glycin leaves the samples alone and stores the raw tag. The same split is present at 5×4.

### XPM

`valid.1.xpm` is 48×48 RGBA on both sides. Alpha is 255 on every pixel. 1395 pixels match. The other 909 differ by at most 1 per channel, and glycin is the higher sample. No channel differs by more than 1. The same bound holds at 5×4 (max RGB delta 1).

### XBM

`valid.1.xbm` is a 20×20 XBM with hot spots at (10, 10). The C loader returns 20×20 RGB and sets `x_hot=10` and `y_hot=10`.

The glycin-enabled gdk-pixbuf returns `Unsupported image format`. Its `image/x-xbitmap` loader config has an `Exec` line and no content `Identifiers`. `gly_loader_new` sniffs a temporary file and is not given a mime type, so the XBM decoder is never selected. Pixels were not compared. Forcing the gdk-pixbuf type name `xbm` was not enough, because the failure is inside glycin after that module is already chosen.

### PNM

`bug775232.pnm` is rejected by both. The C loader says `PNM file has an invalid height`. Glycin says `Remote error: org.freedesktop.zbus.Error: i/o error`.

### SVG text

`text.svg` at 64×24: max RGB delta 134. At 5×4: max RGB delta 76 and max alpha delta 15. The C module uses oss-fbs librsvg 2.63.5. Glycin's SVG loader uses Debian librsvg 2.60.0. The solid red SVG matched, so the gap shows up on text rasterization.

## Not in this pass

- AVIF animation. Both AVIF files in this corpus are one frame. A multi-frame sequence is now a `GdkPixbufAnimation` on this branch. Pixels and timing were not compared to glycin.
- A finite WebP loop count. The WebP file in this corpus is one lossless frame. The C loader now honors a finite ANIM loop count. That was not compared to glycin.
- Fuzz targets. Added later, one per built loader. They were not part of this comparison.
- HEIC, JPEG XL, QOI, OpenEXR, DDS, camera RAW, JPEG 2000, and Radiance.
- A file with CICP. The wrapper still does not convert ICC to sRGB. No Little CMS step was added.
