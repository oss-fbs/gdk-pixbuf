#include "gdk-pixbuf/gdk-pixbuf.h"
#include "test-common.h"

#include <glib/gstdio.h>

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
test_avif_roundtrip (void)
{
  GError *error = NULL;
  GdkPixbuf *src, *out;
  GdkPixbufFormat *format;

  if (!format_supported ("avif"))
    {
      g_test_skip ("format not supported");
      return;
    }

  format = format_by_name ("avif");
  g_assert_nonnull (format);
  g_assert_true (gdk_pixbuf_format_is_writable (format));
  g_assert_true (gdk_pixbuf_format_is_save_option_supported (format, "quality"));
  g_assert_false (gdk_pixbuf_format_is_save_option_supported (format, "x-dpi"));

  src = gdk_pixbuf_new (GDK_COLORSPACE_RGB, TRUE, 8, 8, 8);
  gdk_pixbuf_fill (src, 0x102030ff);

  g_assert_false (gdk_pixbuf_save (src, "pixbuf-avif-bad.avif", "avif", &error,
                                   "quality", "101", NULL));
  g_assert_error (error, GDK_PIXBUF_ERROR, GDK_PIXBUF_ERROR_BAD_OPTION);
  g_clear_error (&error);

  gdk_pixbuf_save (src, "pixbuf-avif.avif", "avif", &error,
                   "quality", "100", NULL);
  g_assert_no_error (error);

  out = gdk_pixbuf_new_from_file ("pixbuf-avif.avif", &error);
  g_assert_no_error (error);
  g_assert_true (pixdata_equal (src, out, &error));
  g_assert_no_error (error);

  g_object_unref (out);
  g_object_unref (src);
  g_unlink ("pixbuf-avif.avif");
  g_unlink ("pixbuf-avif-bad.avif");
}

int
main (int argc, char **argv)
{
  g_test_init (&argc, &argv, NULL);
  g_test_add_func ("/pixbuf/avif/roundtrip", test_avif_roundtrip);
  return g_test_run ();
}
