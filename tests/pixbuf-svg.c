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

#include "gdk-pixbuf/gdk-pixbuf.h"
#include "test-common.h"

#include <glib/gstdio.h>
#include <string.h>

static const char svg_text[] =
  "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"2\" height=\"2\">"
  "<rect width=\"2\" height=\"2\" fill=\"#ff0000\"/>"
  "</svg>";

/* gzip of svg_text, mtime 0. Regenerated with Python gzip.compress(..., mtime=0). */
static const guchar svgz_bytes[] = {
  31, 139, 8, 0, 0, 0, 0, 0, 2, 255, 109, 140, 203, 10, 128, 32, 16, 0, 127, 69,
  182, 187, 43, 118, 11, 245, 103, 42, 93, 193, 30, 232, 210, 246, 249, 233, 189,
  219, 192, 12, 227, 218, 147, 212, 123, 148, 179, 121, 32, 230, 123, 65, 20, 17,
  45, 179, 190, 106, 66, 107, 140, 193, 94, 128, 146, 188, 49, 121, 176, 160, 104,
  207, 137, 120, 96, 112, 117, 95, 249, 87, 169, 152, 75, 241, 48, 197, 216, 15, 6,
  48, 184, 177, 9, 31, 104, 44, 87, 230, 110, 0, 0, 0
};

static GdkPixbufFormat *
format_by_name (const char *name)
{
  GSList *formats, *l;
  GdkPixbufFormat *found = NULL;

  formats = gdk_pixbuf_get_formats ();
  for (l = formats; l != NULL; l = l->next)
    {
      char *format_name = gdk_pixbuf_format_get_name (l->data);

      if (g_strcmp0 (format_name, name) == 0)
        found = l->data;
      g_free (format_name);
    }
  g_slist_free (formats);
  return found;
}

static void
assert_red (GdkPixbuf *pixbuf, int size)
{
  const guchar *p;

  g_assert_cmpint (gdk_pixbuf_get_width (pixbuf), ==, size);
  g_assert_cmpint (gdk_pixbuf_get_height (pixbuf), ==, size);
  p = gdk_pixbuf_get_pixels (pixbuf);
  g_assert_cmpint (p[0], >, 200);
  g_assert_cmpint (p[1], <, 40);
  g_assert_cmpint (p[2], <, 40);
}

static void
test_svg_load (void)
{
  GError *error = NULL;
  GdkPixbuf *pixbuf, *scaled;
  GdkPixbufFormat *format;

  if (!format_supported ("sample.svg"))
    {
      g_test_skip ("format not supported");
      return;
    }

  format = format_by_name ("svg");
  g_assert_nonnull (format);
  g_assert_true (gdk_pixbuf_format_is_scalable (format));

  g_assert_true (g_file_set_contents ("sample.svg", svg_text, -1, &error));
  g_assert_no_error (error);

  pixbuf = gdk_pixbuf_new_from_file ("sample.svg", &error);
  g_assert_no_error (error);
  assert_red (pixbuf, 2);
  g_object_unref (pixbuf);

  scaled = gdk_pixbuf_new_from_file_at_scale ("sample.svg", 4, 4, TRUE, &error);
  g_assert_no_error (error);
  assert_red (scaled, 4);
  g_object_unref (scaled);
  g_unlink ("sample.svg");
}

static void
test_svgz_load (void)
{
  GError *error = NULL;
  GdkPixbuf *pixbuf;

  if (!format_supported ("sample.svgz"))
    {
      g_test_skip ("format not supported");
      return;
    }

  g_assert_true (g_file_set_contents ("sample.svgz", (const char *) svgz_bytes,
                                     sizeof svgz_bytes, &error));
  g_assert_no_error (error);

  pixbuf = gdk_pixbuf_new_from_file ("sample.svgz", &error);
  g_assert_no_error (error);
  assert_red (pixbuf, 2);
  g_object_unref (pixbuf);
  g_unlink ("sample.svgz");
}

int
main (int argc, char **argv)
{
  g_test_init (&argc, &argv, NULL);
  g_test_add_func ("/pixbuf/svg/load", test_svg_load);
  g_test_add_func ("/pixbuf/svg/svgz", test_svgz_load);
  return g_test_run ();
}
