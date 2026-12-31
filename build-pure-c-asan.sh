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
# AddressSanitizer and UndefinedBehaviorSanitizer build of this C library.
#
#   ./build-asan     this build (never ./build)
#   ./prefix-asan    prefix recorded by meson; this script does not install
#   ./deps/prefix    private libavif and a C librsvg from the default build
#
# Does not modify ./build or ./prefix. Does not push, and does not install
# into the system prefix. Re-runnable.
#
# The private libraries are not rebuilt here. They stay unsanitized so the
# default build keeps the copies it already links. Run the default build
# once before this script if ./deps/prefix is missing.
set -eu
cd "$(dirname "$0")"

root=$PWD
deps=$root/deps/prefix
stage=$root/prefix
asan_stage=$root/prefix-asan
builddir=$root/build-asan
sys_pc=${PKG_CONFIG_PATH-}

# libgtk3-nocsd and any other LD_PRELOAD are mapped before libasan, and
# ASan then refuses to start (query-loaders and the tests both hit this).
unset LD_PRELOAD

case $asan_stage in
  /|/usr|/usr/local) echo "refusing to use a system prefix: $asan_stage" >&2; exit 1 ;;
esac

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

# Same search order as the default build script. deps first, then the staged
# gdk-pixbuf .pc that librsvg's Requires line names. Meson only reads
# PKG_CONFIG_PATH into pkg_config_path on the first setup.
stage_pc="$stage/lib/x86_64-linux-gnu/pkgconfig:$stage/lib/pkgconfig"
pc_meson="$deps/lib/pkgconfig,$stage/lib/x86_64-linux-gnu/pkgconfig,$stage/lib/pkgconfig"

meson_args="
  --prefix=$asan_stage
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
  -Dthumbnailer=enabled
  -Dtests=true
  -Dinstalled_tests=false
  -Dintrospection=disabled
  -Ddocumentation=false
  -Dgtk_doc=false
  -Dman=false
  -Db_sanitize=address,undefined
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
if ! readelf -d "$lib" | grep -q 'libasan'; then
  echo "ASan runtime was not linked into $lib" >&2
  exit 1
fi
if ! readelf -d "$lib" | grep -q 'libubsan'; then
  echo "UBSan runtime was not linked into $lib" >&2
  exit 1
fi
for so in "$lib" "$builddir"/gdk-pixbuf/libpixbufloader-*.so "$deps/lib/libavif.so" "$deps/lib/librsvg-2.so.2"; do
  if readelf -d "$so" | grep -E 'glycin|librav1e|libSvtAv1Enc|libgav1'; then
    echo "forbidden NEEDED in $so" >&2
    exit 1
  fi
done

echo "ASan/UBSan build finished"
echo "  gdk-pixbuf: $builddir"
echo "  prefix:     $asan_stage (not installed)"
echo "  libavif:    $(pc "$deps/lib/pkgconfig" --modversion libavif) at $deps (unsanitized)"
echo "  librsvg:    $(pc "$deps/lib/pkgconfig" --modversion librsvg-2.0) at $deps (unsanitized)"
