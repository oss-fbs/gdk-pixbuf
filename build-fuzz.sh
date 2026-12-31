#!/bin/sh
# Copyright (C) 2026 Randy Butler
#
# This program is free software; you can redistribute it and/or modify
# it under the terms of the GNU Lesser General Public License as published
# by the Free Software Foundation; either version 2.1 of the License, or
# (at your option) any later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
# Lesser General Public License for more details.
#
# You should have received a copy of the GNU Lesser General Public
# License along with this program; if not, see <http://www.gnu.org/licenses/>.
#
# Per-loader libFuzzer build of this C library.
#
#   ./build-fuzz     this build (never ./build or ./build-asan)
#   ./prefix-fuzz    prefix meson records; this script does not install
#   ./deps/prefix    private libavif and a C librsvg from the default build
#
# Does not modify ./build, ./prefix, ./build-asan, or ./prefix-asan.
# Does not push, and does not install. Re-runnable.
#
# The default build and the sanitizer build leave -Dfuzzing=none and
# do not need clang or libFuzzer. This script does. It needs the private
# libraries, so run the default build once first.
#
# Each target is LLVMFuzzerTestOneInput for one loader. It feeds
# GdkPixbufLoader (begin_load, load_increment, stop_load). The loader
# calls gdk_pixbuf_check_decode_size() before allocating. The harness
# drops inputs above 4 MiB. ASan rejects a single allocation above
# 100 MiB, which is tighter than the 1 GiB budget.
#
#   export GDK_PIXBUF_MODULE_FILE="$PWD/build-fuzz/gdk-pixbuf/loaders.cache"
#   export LD_LIBRARY_PATH="$PWD/build-fuzz/gdk-pixbuf:$PWD/deps/prefix/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
#   unset LD_PRELOAD
#   export ASAN_OPTIONS='halt_on_error=1:abort_on_error=1:print_summary=1:allocator_may_return_null=1:max_allocation_size_mb=100:soft_rss_limit_mb=512'
#   export UBSAN_OPTIONS='halt_on_error=1:abort_on_error=1:print_summary=1:print_stacktrace=1'
#   mkdir -p corpus/png
#   ./build-fuzz/fuzz/fuzz-png corpus/png -max_len=4194304
#
# Targets are named fuzz-<loader> under build-fuzz/fuzz/. XPM's format
# name inside the harness is legacy-xpm; the binary is still fuzz-xpm.
# Android and GDI+ targets are built only when those loaders are.
#
# A file-at-a-time driver, without the libFuzzer engine, is
# -Dfuzzing=standalone (gcc is enough). That build is not this script.
#   ./build-fuzz/fuzz/fuzz-png tests/test-image.png
set -eu
cd "$(dirname "$0")"

root=$PWD
deps=$root/deps/prefix
stage=$root/prefix
fuzz_stage=$root/prefix-fuzz
builddir=$root/build-fuzz
sys_pc=${PKG_CONFIG_PATH-}

unset LD_PRELOAD

case $fuzz_stage in
  /|/usr|/usr/local) echo "refusing to use a system prefix: $fuzz_stage" >&2; exit 1 ;;
esac

if ! command -v clang >/dev/null 2>&1; then
  echo "clang is required for -Dfuzzing=libfuzzer" >&2
  exit 1
fi

export CC=clang
runtime=$("$CC" -print-file-name=libclang_rt.fuzzer_no_main-x86_64.a)
if [ ! -f "$runtime" ]; then
  echo "libFuzzer runtime not found (clang -print-file-name=libclang_rt.fuzzer_no_main-x86_64.a -> $runtime)" >&2
  exit 1
fi

pc() {
  _pc_path=$1
  shift
  PKG_CONFIG_PATH="$_pc_path${sys_pc:+:$sys_pc}" pkg-config "$@"
}

if [ "$(pc "$deps/lib/pkgconfig" --variable=prefix libavif 2>/dev/null || true)" != "$deps" ] \
   || [ "$(pc "$deps/lib/pkgconfig" --variable=prefix librsvg-2.0 2>/dev/null || true)" != "$deps" ]; then
  echo "private libavif and oss-fbs librsvg are not in $deps" >&2
  echo "run the default build script once first" >&2
  exit 1
fi
if ! pc "$deps/lib/pkgconfig" --exists 'librsvg-2.0 >= 2.63'; then
  echo "librsvg in $deps is older than 2.63" >&2
  exit 1
fi
if readelf -d "$deps/lib/libavif.so" | grep -E 'librav1e|libSvtAv1Enc|libgav1|libstdc\+\+'; then
  echo "private libavif is linked to a forbidden codec or C++ runtime" >&2
  exit 1
fi
if strings "$deps/lib/librsvg-2.so.2" | grep -E 'rustc|rust_eh_personality' >/dev/null; then
  echo "librsvg looks like a Rust build" >&2
  exit 1
fi

stage_pc="$stage/lib/x86_64-linux-gnu/pkgconfig:$stage/lib/pkgconfig"
pc_meson="$deps/lib/pkgconfig,$stage/lib/x86_64-linux-gnu/pkgconfig,$stage/lib/pkgconfig"

# Tests stay off. An instrumented test binary would need the fuzzer
# runtime too, and the suite is run from ./build and ./build-asan.
meson_args="
  --prefix=$fuzz_stage
  -Dandroid=disabled
  -Dpng=enabled
  -Djpeg=enabled
  -Dtiff=enabled
  -Dgif=enabled
  -Dothers=enabled
  -Dlegacy_xpm=enabled
  -Dwebp=enabled
  -Davif=enabled
  -Dsvg=enabled
  -Dbuiltin_loaders=default
  -Dnative_windows_loaders=false
  -Dthumbnailer=disabled
  -Dtests=false
  -Dinstalled_tests=false
  -Dintrospection=disabled
  -Ddocumentation=false
  -Dgtk_doc=false
  -Dman=false
  -Db_sanitize=address,undefined
  -Db_lundef=false
  -Dfuzzing=libfuzzer
  -Dfuzz_runtime=$runtime
  -Dpkg_config_path=$pc_meson
"

export PKG_CONFIG_PATH="$deps/lib/pkgconfig:$stage_pc${sys_pc:+:$sys_pc}"
if [ -f "$builddir/meson-info/meson-info.json" ]; then
  # shellcheck disable=SC2086
  meson setup --reconfigure "$builddir" $meson_args "$@"
else
  # shellcheck disable=SC2086
  meson setup "$builddir" $meson_args "$@"
fi
meson compile -C "$builddir"

assert_resolves() {
  so=$1
  needed=$2
  expect_prefix=$3
  resolved=$(ldd "$so" | awk -v lib="$needed" '$1 == lib { print $3; exit }')
  resolved=$(readlink -f "$resolved")
  case $resolved in
    "$(readlink -f "$expect_prefix")"/*) ;;
    *)
      echo "$so resolved $needed to '${resolved:-not found}', want $expect_prefix" >&2
      exit 1
      ;;
  esac
}
assert_resolves "$builddir/gdk-pixbuf/libpixbufloader-avif.so" libavif.so.16 "$deps"
assert_resolves "$builddir/gdk-pixbuf/libpixbufloader-svg.so" librsvg-2.so.2 "$deps"

lib="$builddir/gdk-pixbuf/libgdk_pixbuf-2.0.so.0"
for so in "$lib" "$builddir"/gdk-pixbuf/libpixbufloader-*.so "$deps/lib/libavif.so" "$deps/lib/librsvg-2.so.2"; do
  if readelf -d "$so" | grep -E 'glycin|librav1e|libSvtAv1Enc|libgav1'; then
    echo "forbidden NEEDED in $so" >&2
    exit 1
  fi
done

cache="$builddir/gdk-pixbuf/loaders.cache"
if [ ! -s "$cache" ]; then
  echo "loaders.cache was not produced at $cache" >&2
  exit 1
fi

export GDK_PIXBUF_MODULE_FILE=$cache
export LD_LIBRARY_PATH="$builddir/gdk-pixbuf:$deps/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export ASAN_OPTIONS='halt_on_error=1:abort_on_error=1:print_summary=1:allocator_may_return_null=1:max_allocation_size_mb=100:soft_rss_limit_mb=512'
export UBSAN_OPTIONS='halt_on_error=1:abort_on_error=1:print_summary=1:print_stacktrace=1'

smoke=$(mktemp -d)
trap 'rm -rf "$smoke"' EXIT
printf 'xxxx' > "$smoke/junk"
: > "$smoke/empty"
python3 - "$smoke/oversize.png" << 'PY'
import struct, sys, zlib
def chunk(tag, data):
    crc = zlib.crc32(tag + data) & 0xFFFFFFFF
    return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", crc)
# 65535^2 * 3 is past the 1 GiB decode budget. The CRC is valid so
# libpng reaches gdk_pixbuf_check_decode_size instead of rejecting
# the header as truncated.
ihdr = struct.pack(">IIBBBBB", 65535, 65535, 8, 2, 0, 0, 0)
png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IEND", b"")
with open(sys.argv[1], "wb") as fh:
    fh.write(png)
PY

run_one() {
  bin=$1
  file=$2
  timeout 60 "$bin" "$file" -runs=1 -timeout=20 -artifact_prefix="$smoke/art-"
}

found=0
for bin in "$builddir"/fuzz/fuzz-*; do
  # Meson private dirs are named fuzz-<loader>.p and are executable.
  [ -f "$bin" ] && [ -x "$bin" ] || continue
  found=$((found + 1))
  name=$(basename "$bin")
  run_one "$bin" "$smoke/empty"
  run_one "$bin" "$smoke/junk"
  echo "smoke $name"
done
if [ "$found" -lt 16 ]; then
  echo "expected at least the 16 Unix loaders, found $found fuzz binaries" >&2
  exit 1
fi

run_one "$builddir/fuzz/fuzz-png" "$root/tests/test-image.png"
run_one "$builddir/fuzz/fuzz-png" "$smoke/oversize.png"
run_one "$builddir/fuzz/fuzz-jpeg" "$root/tests/dpi.jpeg"
run_one "$builddir/fuzz/fuzz-gif" "$root/tests/test-animation.gif"
run_one "$builddir/fuzz/fuzz-tiff" "$root/tests/dpi.tiff"
run_one "$builddir/fuzz/fuzz-bmp" "$root/tests/cve-2015-4491.bmp"
run_one "$builddir/fuzz/fuzz-ani" "$root/tests/test-animation.ani"
printf '<svg xmlns="http://www.w3.org/2000/svg" width="2" height="2"/>' > "$smoke/tiny.svg"
run_one "$builddir/fuzz/fuzz-svg" "$smoke/tiny.svg"

echo "fuzz build finished ($found targets)"
echo "  gdk-pixbuf: $builddir"
echo "  prefix:     $fuzz_stage (not installed)"
echo "  runtime:    $runtime"
echo "  run:        GDK_PIXBUF_MODULE_FILE=$cache $builddir/fuzz/fuzz-png corpus -max_len=4194304"
