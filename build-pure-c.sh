#!/bin/sh
# Configure and compile the pure-C gdk-pixbuf fork.
# Out-of-tree build directory: ./build
# Install prefix (not used unless you run meson install yourself): ./prefix
# Does not install, and does not touch system packages.
set -eu
cd "$(dirname "$0")"

# Meson defaults in this fork already select the pure-C loaders.
# The flags below pin that configuration so a checkout builds the same way
# even if a default is later edited.
meson_args="
  --prefix=$PWD/prefix
  -Dglycin=disabled
  -Dandroid=disabled
  -Dpng=enabled
  -Djpeg=enabled
  -Dtiff=enabled
  -Dgif=enabled
  -Dothers=enabled
  -Dlegacy_xpm=enabled
  -Dbuiltin_loaders=default
  -Dnative_windows_loaders=false
  -Dthumbnailer=enabled
  -Dtests=true
  -Dinstalled_tests=false
  -Dintrospection=disabled
  -Ddocumentation=false
  -Dgtk_doc=false
  -Dman=false
"

if [ -f build/meson-info/meson-info.json ]; then
  # shellcheck disable=SC2086
  meson setup --reconfigure build $meson_args "$@"
else
  # shellcheck disable=SC2086
  meson setup build $meson_args "$@"
fi

meson compile -C build
