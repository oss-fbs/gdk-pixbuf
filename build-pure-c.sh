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
# Configure and compile this C library.
#
#   ./build          out-of-tree build
#   ./prefix         staging prefix (meson install lands here, never /usr)
#   ./deps/prefix    private libavif and oss-fbs librsvg
#   ./deps/src       source checkouts (not committed)
#
# Re-runnable. Does not push, and does not install into the system prefix.
set -eu
cd "$(dirname "$0")"

root=$PWD
deps=$root/deps/prefix
stage=$root/prefix
avif_src=$root/deps/src/libavif
rsvg_src=$root/deps/src/librsvg
avif_build=$root/deps/build/libavif
rsvg_build=$root/deps/build/librsvg
sys_pc=${PKG_CONFIG_PATH-}

case $stage in
  /|/usr|/usr/local) echo "refusing to use a system prefix: $stage" >&2; exit 1 ;;
esac

pc() {
  # $1 is the path list to put in front of the caller's PKG_CONFIG_PATH.
  _pc_path=$1
  shift
  PKG_CONFIG_PATH="$_pc_path${sys_pc:+:$sys_pc}" pkg-config "$@"
}

export PKG_CONFIG_PATH="$deps/lib/pkgconfig${sys_pc:+:$sys_pc}"

if [ ! -f "$deps/lib/pkgconfig/libavif.pc" ] || [ "$(pc "$deps/lib/pkgconfig" --variable=prefix libavif)" != "$deps" ]; then
  mkdir -p "$avif_build" "$deps"
  cmake -S "$avif_src" -B "$avif_build" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$deps" \
    -DCMAKE_INSTALL_LIBDIR=lib \
    -DBUILD_SHARED_LIBS=ON \
    -DAVIF_CODEC_DAV1D=SYSTEM \
    -DAVIF_CODEC_AOM=SYSTEM \
    -DAVIF_CODEC_AOM_DECODE=ON \
    -DAVIF_CODEC_AOM_ENCODE=ON \
    -DAVIF_CODEC_RAV1E=OFF \
    -DAVIF_CODEC_SVT=OFF \
    -DAVIF_CODEC_LIBGAV1=OFF \
    -DAVIF_CODEC_AVM=OFF \
    -DAVIF_LIBYUV=OFF \
    -DAVIF_BUILD_APPS=OFF \
    -DAVIF_BUILD_TESTS=OFF \
    -DAVIF_BUILD_EXAMPLES=OFF
  cmake --build "$avif_build"
  cmake --install "$avif_build"
fi

if [ "$(pc "$deps/lib/pkgconfig" --variable=prefix libavif)" != "$deps" ]; then
  echo "libavif did not come from $deps" >&2
  exit 1
fi
if readelf -d "$deps/lib/libavif.so" | grep -E 'librav1e|libSvtAv1Enc|libgav1|libstdc\+\+'; then
  echo "private libavif is linked to a forbidden codec or C++ runtime" >&2
  exit 1
fi

# Staged gdk-pixbuf .pc (Debian multiarch, then a plain libdir).
stage_pc="$stage/lib/x86_64-linux-gnu/pkgconfig:$stage/lib/pkgconfig"
# Meson copies PKG_CONFIG_PATH into pkg_config_path only on the first
# setup of a build directory and ignores later changes. Pass the option
# on every setup. Colon is PKG_CONFIG_PATH; comma is meson's array syntax.
# deps comes first so private libavif and oss-fbs librsvg beat the distro
# copies (the distro libavif needs rav1e; the distro librsvg is Rust 2.60).
pc_meson="$deps/lib/pkgconfig,$stage/lib/x86_64-linux-gnu/pkgconfig,$stage/lib/pkgconfig"

need_rsvg=0
if ! pc "$deps/lib/pkgconfig" --exists 'librsvg-2.0 >= 2.63'; then
  need_rsvg=1
elif [ "$(pc "$deps/lib/pkgconfig" --variable=prefix librsvg-2.0)" != "$deps" ]; then
  echo "librsvg-2.0 >= 2.63 did not come from $deps" >&2
  exit 1
fi

meson_args="
  --prefix=$stage
  -Dandroid=disabled
  -Dpng=enabled
  -Djpeg=enabled
  -Dtiff=enabled
  -Dgif=enabled
  -Dothers=enabled
  -Dlegacy_xpm=enabled
  -Dwebp=enabled
  -Davif=enabled
  -Dbuiltin_loaders=default
  -Dnative_windows_loaders=false
  -Dthumbnailer=enabled
  -Dtests=true
  -Dinstalled_tests=false
  -Dintrospection=disabled
  -Ddocumentation=false
  -Dgtk_doc=false
  -Dman=false
  -Dpkg_config_path=$pc_meson
"

setup_gdk() {
  svg_flag=$1
  shift
  export PKG_CONFIG_PATH="$deps/lib/pkgconfig:$stage_pc${sys_pc:+:$sys_pc}"
  if [ -f build/meson-info/meson-info.json ]; then
    # shellcheck disable=SC2086
    meson setup --reconfigure build $meson_args -Dsvg="$svg_flag" "$@"
  else
    # shellcheck disable=SC2086
    meson setup build $meson_args -Dsvg="$svg_flag" "$@"
  fi
}

if [ "$need_rsvg" -eq 1 ]; then
  setup_gdk disabled
  meson compile -C build
  meson install -C build
  if ! pc "$stage_pc" --exists gdk-pixbuf-2.0; then
    echo "staged gdk-pixbuf-2.0.pc was not installed into $stage" >&2
    exit 1
  fi
  mkdir -p "$rsvg_build"
  (
    cd "$rsvg_build"
    # rpath so librsvg's libgdk_pixbuf-2.0.so.0 is this fork's staging
    # library, not the system one, when nothing else has loaded that soname.
    PKG_CONFIG_PATH="$stage_pc:$deps/lib/pkgconfig${sys_pc:+:$sys_pc}" \
    LDFLAGS="-Wl,-rpath,$stage/lib/x86_64-linux-gnu" \
      "$rsvg_src/configure" \
        --prefix="$deps" \
        --libdir="$deps/lib" \
        --disable-static \
        --disable-pixbuf-loader \
        --disable-tools \
        --disable-introspection \
        --disable-avif \
        --enable-webp \
        --enable-png \
        --enable-jpeg \
        --enable-gif
    # Bare `make` hits dist-hook: that rule is the first target in the
    # generated Makefile, ahead of `all`.
    make -j"$(nproc)" all
    # Library, headers, and the pkg-config file only. rsvg-convert is
    # GPL-2.0-only and is not installed.
    make install-libLTLIBRARIES install-pkgconfigDATA install-librsvgincHEADERS
  )
fi

if [ "$(pc "$deps/lib/pkgconfig" --variable=prefix librsvg-2.0)" != "$deps" ]; then
  echo "librsvg was not installed into $deps" >&2
  exit 1
fi
# oss-fbs librsvg is C. A Rust build leaves these strings in the library.
if strings "$deps/lib/librsvg-2.so.2" | grep -E 'rustc|rust_eh_personality' >/dev/null; then
  echo "librsvg looks like a Rust build" >&2
  exit 1
fi

setup_gdk enabled "$@"
meson compile -C build

# The loader must resolve the private copies, not the distro ones that
# happen to share a soname (libavif.so.16, and a Rust librsvg).
assert_resolves() {
  so=$1
  needed=$2
  expect_prefix=$3
  resolved=$(ldd "$so" | awk -v lib="$needed" '$1 == lib { print $3; exit }')
  # ldd prints the RUNPATH entry as stored, which may contain "..".
  resolved=$(readlink -f "$resolved")
  case $resolved in
    "$(readlink -f "$expect_prefix")"/*) ;;
    *)
      echo "$so resolved $needed to '${resolved:-not found}', want $expect_prefix" >&2
      exit 1
      ;;
  esac
}
assert_resolves build/gdk-pixbuf/libpixbufloader-avif.so libavif.so.16 "$deps"
assert_resolves build/gdk-pixbuf/libpixbufloader-svg.so librsvg-2.so.2 "$deps"
for so in build/gdk-pixbuf/libgdk_pixbuf-2.0.so.0 build/gdk-pixbuf/libpixbufloader-*.so "$deps/lib/libavif.so" "$deps/lib/librsvg-2.so.2"; do
  if readelf -d "$so" | grep -E 'glycin|librav1e|libSvtAv1Enc|libgav1'; then
    echo "forbidden NEEDED in $so" >&2
    exit 1
  fi
done

echo "build finished"
echo "  gdk-pixbuf: $root/build"
echo "  staging:    $stage"
echo "  libavif:    $(pc "$deps/lib/pkgconfig" --modversion libavif) at $deps"
echo "  librsvg:    $(pc "$deps/lib/pkgconfig" --modversion librsvg-2.0) at $deps"
