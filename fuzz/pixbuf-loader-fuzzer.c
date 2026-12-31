/* Copyright (C) 2026 Randy Butler
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, see <http://www.gnu.org/licenses/>.
 */

/* One libFuzzer input for a single GdkPixbuf loader.
 *
 * FUZZ_FORMAT is the GdkPixbufFormat name ("png", "legacy-xpm", ...).
 * The input is handed to GdkPixbufLoader, which calls the module's
 * begin_load, load_increment, and stop_load. Decode errors and an
 * over-budget size come back as GError. The size check is
 * gdk_pixbuf_check_decode_size() inside the loader: a side must be in
 * 1..65535 and the decoded buffer must fit in 1 GiB. ANI and QTIF do
 * not allocate pixels themselves; a nested BMP, ICO, or JPEG still
 * hits the check when one is reached.
 *
 * Inputs larger than FUZZ_MAX_INPUT are dropped. Pass -max_len with
 * that value or smaller. Without ASan, RLIMIT_DATA is 256 MiB so a
 * header that passes the 1 GiB budget cannot commit a gigabyte here.
 * ASan counts its shadow against that rlimit, so the cap is skipped
 * when __SANITIZE_ADDRESS__ or GDK_PIXBUF_FUZZ_LIBFUZZER is set.
 * ./build-fuzz.sh sets the ASan allocation cap instead.
 */

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

#include <gdk-pixbuf/gdk-pixbuf.h>

#if !defined(__SANITIZE_ADDRESS__) && !defined(GDK_PIXBUF_FUZZ_LIBFUZZER)
#include <sys/resource.h>
#include <sys/time.h>
#define GDK_PIXBUF_FUZZ_LIMIT_DATA 1
#endif

#ifndef FUZZ_FORMAT
#error FUZZ_FORMAT must be the GdkPixbuf format name
#endif

#define FUZZ_MAX_INPUT ((gsize) 4 * 1024 * 1024)

static void
limit_allocations (void)
{
#ifdef GDK_PIXBUF_FUZZ_LIMIT_DATA
  struct rlimit lim;

  lim.rlim_cur = (rlim_t) 256 * 1024 * 1024;
  lim.rlim_max = (rlim_t) 256 * 1024 * 1024;
  (void) setrlimit (RLIMIT_DATA, &lim);
#endif
}

static void
touch_pixbuf (GdkPixbuf *pixbuf)
{
  guchar *pixels;
  int stride;
  int height;
  gsize n;
  volatile guchar sink;

  if (pixbuf == NULL)
    return;

  pixels = gdk_pixbuf_get_pixels (pixbuf);
  stride = gdk_pixbuf_get_rowstride (pixbuf);
  height = gdk_pixbuf_get_height (pixbuf);
  if (pixels == NULL || stride <= 0 || height <= 0)
    return;
  if ((gsize) height > G_MAXSIZE / (gsize) stride)
    return;

  n = (gsize) stride * (gsize) height;
  sink = pixels[0];
  sink ^= pixels[n - 1];
  (void) sink;
}

static void
touch_animation (GdkPixbufAnimation *animation)
{
  GdkPixbufAnimationIter *iter;
  GdkPixbuf *frame;

  if (animation == NULL)
    return;

  G_GNUC_BEGIN_IGNORE_DEPRECATIONS
  iter = gdk_pixbuf_animation_get_iter (animation, NULL);
  G_GNUC_END_IGNORE_DEPRECATIONS
  if (iter == NULL)
    return;

  G_GNUC_BEGIN_IGNORE_DEPRECATIONS
  frame = gdk_pixbuf_animation_iter_get_pixbuf (iter);
  G_GNUC_END_IGNORE_DEPRECATIONS
  touch_pixbuf (frame);

  G_GNUC_BEGIN_IGNORE_DEPRECATIONS
  (void) gdk_pixbuf_animation_iter_get_delay_time (iter);
  (void) gdk_pixbuf_animation_iter_advance (iter, NULL);
  frame = gdk_pixbuf_animation_iter_get_pixbuf (iter);
  G_GNUC_END_IGNORE_DEPRECATIONS
  touch_pixbuf (frame);
  g_object_unref (iter);
}

/* Several load_increment calls. The slice sizes are fixed so the
 * image bytes stay the fuzzer's, not a side channel. */
static void
write_incremental (GdkPixbufLoader *loader, const guint8 *data, gsize size)
{
  static const gsize steps[] = { 1, 15, 256, 4096 };
  GError *error = NULL;
  gsize off = 0;
  guint step = 0;

  while (off < size)
    {
      gsize n = steps[step % G_N_ELEMENTS (steps)];

      step++;
      if (n > size - off)
        n = size - off;
      if (!gdk_pixbuf_loader_write (loader, data + off, n, &error))
        {
          g_clear_error (&error);
          return;
        }
      off += n;
    }
}

int
LLVMFuzzerTestOneInput (const uint8_t *data, size_t size)
{
  static gsize limited;
  GdkPixbufLoader *loader;
  GdkPixbuf *pixbuf;
  GdkPixbufAnimation *animation;
  GError *error = NULL;

  if (g_once_init_enter (&limited))
    {
      limit_allocations ();
      g_once_init_leave (&limited, 1);
    }

  if ((gsize) size > FUZZ_MAX_INPUT)
    return 0;
  if (size > 0 && data == NULL)
    return 0;

  loader = gdk_pixbuf_loader_new_with_type (FUZZ_FORMAT, &error);
  if (loader == NULL)
    {
      g_printerr ("no \"%s\" loader (%s). Set GDK_PIXBUF_MODULE_FILE to this build's loaders.cache.\n",
                  FUZZ_FORMAT,
                  error != NULL ? error->message : "unknown error");
      g_clear_error (&error);
      abort ();
    }

  if (size > 0)
    write_incremental (loader, data, (gsize) size);

  (void) gdk_pixbuf_loader_close (loader, &error);
  g_clear_error (&error);

  pixbuf = gdk_pixbuf_loader_get_pixbuf (loader);
  touch_pixbuf (pixbuf);

  G_GNUC_BEGIN_IGNORE_DEPRECATIONS
  animation = gdk_pixbuf_loader_get_animation (loader);
  G_GNUC_END_IGNORE_DEPRECATIONS
  touch_animation (animation);

  g_object_unref (loader);
  return 0;
}
