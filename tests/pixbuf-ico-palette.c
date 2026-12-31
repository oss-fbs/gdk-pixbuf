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

/* CVE-2026-16768: a 4-bit or 8-bit ICO whose pixel index is past the
 * stored palette must not read off the end of the palette. The loader
 * substitutes palette entry 0. This asserts that color, because an
 * out-of-bounds read does not always crash without a sanitizer.
 */
#include "gdk-pixbuf/gdk-pixbuf.h"
#include "test-common.h"

#include <string.h>

static void
put16 (guchar *p, guint16 v)
{
  p[0] = v & 0xff;
  p[1] = v >> 8;
}

static void
put32 (guchar *p, guint32 v)
{
  p[0] = v & 0xff;
  p[1] = (v >> 8) & 0xff;
  p[2] = (v >> 16) & 0xff;
  p[3] = v >> 24;
}

/* 1x1 icon, one palette entry B=0x10 G=0x20 R=0x30, pixel byte as given. */
static guchar *
craft_ico (int bpp, guchar pixel, gsize *len)
{
  guchar *b = g_new0 (guchar, 74);

  put16 (b + 0, 0);
  put16 (b + 2, 1);
  put16 (b + 4, 1);
  b[6] = 1;
  b[7] = 1;
  b[8] = 1;
  put16 (b + 10, 1);
  put16 (b + 12, bpp);
  put32 (b + 14, 52);
  put32 (b + 18, 22);

  put32 (b + 22, 40);
  put32 (b + 26, 1);
  put32 (b + 30, 2);
  put16 (b + 34, 1);
  put16 (b + 36, bpp);
  put32 (b + 38, 0);
  put32 (b + 42, 4);
  put32 (b + 54, 1);

  b[62] = 0x10;
  b[63] = 0x20;
  b[64] = 0x30;
  b[66] = pixel;
  *len = 74;
  return b;
}

static void
assert_palette0 (const guchar *bytes, gsize len)
{
  GdkPixbufLoader *loader;
  GdkPixbuf *pixbuf;
  const guchar *p;
  GError *error = NULL;

  loader = gdk_pixbuf_loader_new ();
  g_assert_true (gdk_pixbuf_loader_write (loader, bytes, len, &error));
  g_assert_no_error (error);
  g_assert_true (gdk_pixbuf_loader_close (loader, &error));
  g_assert_no_error (error);

  pixbuf = gdk_pixbuf_loader_get_pixbuf (loader);
  g_assert_nonnull (pixbuf);
  g_assert_cmpint (gdk_pixbuf_get_width (pixbuf), ==, 1);
  g_assert_cmpint (gdk_pixbuf_get_height (pixbuf), ==, 1);
  p = gdk_pixbuf_get_pixels (pixbuf);
  g_assert_cmpint (p[0], ==, 0x30);
  g_assert_cmpint (p[1], ==, 0x20);
  g_assert_cmpint (p[2], ==, 0x10);
  g_assert_cmpint (p[3], ==, 0xff);
  g_object_unref (loader);
}

static void
test_ico8_in_range (void)
{
  gsize len = 0;
  guchar *ico;

  if (!format_supported ("ico"))
    {
      g_test_skip ("format not supported");
      return;
    }

  ico = craft_ico (8, 0, &len);
  assert_palette0 (ico, len);
  g_free (ico);
}

static void
test_ico8_out_of_range (void)
{
  gsize len = 0;
  guchar *ico;

  if (!format_supported ("ico"))
    {
      g_test_skip ("format not supported");
      return;
    }

  /* Index 7 with biClrUsed=1. Used to read past the palette. */
  ico = craft_ico (8, 7, &len);
  assert_palette0 (ico, len);
  g_free (ico);
}

static void
test_ico4_out_of_range (void)
{
  gsize len = 0;
  guchar *ico;

  if (!format_supported ("ico"))
    {
      g_test_skip ("format not supported");
      return;
    }

  /* High nibble 15 with biClrUsed=1. */
  ico = craft_ico (4, 0xf0, &len);
  assert_palette0 (ico, len);
  g_free (ico);
}

int
main (int argc, char **argv)
{
  g_test_init (&argc, &argv, NULL);
  g_test_add_func ("/pixbuf/ico/palette8-in-range", test_ico8_in_range);
  g_test_add_func ("/pixbuf/ico/palette8-out-of-range", test_ico8_out_of_range);
  g_test_add_func ("/pixbuf/ico/palette4-out-of-range", test_ico4_out_of_range);
  return g_test_run ();
}
