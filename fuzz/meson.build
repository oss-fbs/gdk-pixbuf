# Copyright (C) 2026 Randy Butler
# Licensed under the GNU Lesser General Public License version 2.1 or later.
# See COPYING.

# One executable per built loader. Format name is the GdkPixbufFormat
# name passed to gdk_pixbuf_loader_new_with_type(), which is not always
# the module file name (XPM is "legacy-xpm"). Android and GDI+ are
# absent on this Linux build; their formats are added when those
# loaders are actually compiled.

fuzz_formats = {}

unix_loaders = [
  ['png', 'png'],
  ['jpeg', 'jpeg'],
  ['gif', 'gif'],
  ['tiff', 'tiff'],
  ['bmp', 'bmp'],
  ['ico', 'ico'],
  ['xpm', 'legacy-xpm'],
  ['xbm', 'xbm'],
  ['pnm', 'pnm'],
  ['tga', 'tga'],
  ['webp', 'webp'],
  ['avif', 'avif'],
  ['svg', 'svg'],
  ['ani', 'ani'],
  ['icns', 'icns'],
  ['qtif', 'qtif'],
]

foreach row : unix_loaders
  if enabled_loaders.contains(row[0])
    fuzz_formats += {row[0]: row[1]}
  endif
endforeach

if enabled_loaders.contains('android')
  android_formats = [
    ['png', 'png'],
    ['jpeg', 'jpeg'],
    ['gif', 'gif'],
    ['webp', 'webp'],
    ['bmp', 'bmp'],
    ['ico', 'ico'],
    ['wbmp', 'wbmp'],
    ['heic', 'heic'],
  ]
  foreach row : android_formats
    if not fuzz_formats.has_key(row[0])
      fuzz_formats += {row[0]: row[1]}
    endif
  endforeach
endif

if enabled_loaders.contains('gdiplus')
  gdip_formats = [
    ['bmp', 'bmp'],
    ['emf', 'emf'],
    ['gif', 'gif'],
    ['ico', 'ico'],
    ['jpeg', 'jpeg'],
    ['tiff', 'tiff'],
    ['wmf', 'wmf'],
  ]
  foreach row : gdip_formats
    if not fuzz_formats.has_key(row[0])
      fuzz_formats += {row[0]: row[1]}
    endif
  endforeach
endif

foreach exe_name, format_name : fuzz_formats
  fuzz_sources = ['pixbuf-loader-fuzzer.c']
  fuzz_c_args = common_cflags + ['-DFUZZ_FORMAT="@0@"'.format(format_name)]
  fuzz_link_args = []

  if get_option('fuzzing') == 'standalone'
    fuzz_sources += 'standalone.c'
  else
    fuzz_c_args += ['-DGDK_PIXBUF_FUZZ_LIBFUZZER']
    fuzz_link_args = ['-fsanitize=fuzzer', '-rdynamic']
  endif

  executable('fuzz-@0@'.format(exe_name), fuzz_sources,
    dependencies: [gdkpixbuf_dep],
    include_directories: [root_inc, gdk_pixbuf_inc],
    c_args: fuzz_c_args,
    link_args: fuzz_link_args,
    install: false,
  )
endforeach
