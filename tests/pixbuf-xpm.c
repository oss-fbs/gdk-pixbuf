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

static const char *xpm_data[] = {
  "2 2 1 1",
  "  c #010203",
  "  ",
  "  "
};

static const char xpm_file_text[] =
  "/* XPM */\n"
  "static char *test_xpm[] = {\n"
  "\"2 2 1 1\",\n"
  "\"  c #010203\",\n"
  "\"  \",\n"
  "\"  \"\n"
  "};\n";

static void
assert_color (GdkPixbuf *pixbuf)
{
  const guchar *p = gdk_pixbuf_get_pixels (pixbuf);

  g_assert_cmpint (gdk_pixbuf_get_width (pixbuf), ==, 2);
  g_assert_cmpint (gdk_pixbuf_get_height (pixbuf), ==, 2);
  g_assert_cmpint (p[0], ==, 1);
  g_assert_cmpint (p[1], ==, 2);
  g_assert_cmpint (p[2], ==, 3);
}

static void
test_xpm_extension (void)
{
  GError *error = NULL;
  GdkPixbuf *pixbuf;
  char *name = NULL;

  if (!format_supported ("sample.xpm"))
    {
      g_test_skip ("format not supported");
      return;
    }

  g_assert_true (find_format ("sample.xpm", &name));
  g_assert_cmpstr (name, ==, "legacy-xpm");
  g_free (name);

  g_assert_true (g_file_set_contents ("sample.xpm", xpm_file_text, -1, &error));
  g_assert_no_error (error);

  pixbuf = gdk_pixbuf_new_from_file ("sample.xpm", &error);
  g_assert_no_error (error);
  assert_color (pixbuf);

  g_object_unref (pixbuf);
  g_unlink ("sample.xpm");
}

static void
test_xpm_data (void)
{
  GdkPixbuf *pixbuf;

  if (!format_supported ("xpm"))
    {
      g_test_skip ("format not supported");
      return;
    }

  pixbuf = gdk_pixbuf_new_from_xpm_data (xpm_data);
  g_assert_nonnull (pixbuf);
  assert_color (pixbuf);
  g_object_unref (pixbuf);
}

int
main (int argc, char **argv)
{
  g_test_init (&argc, &argv, NULL);
  g_test_add_func ("/pixbuf/xpm/extension", test_xpm_extension);
  g_test_add_func ("/pixbuf/xpm/data", test_xpm_data);
  return g_test_run ();
}
