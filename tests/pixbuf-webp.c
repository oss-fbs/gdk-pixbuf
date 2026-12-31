#include "gdk-pixbuf/gdk-pixbuf.h"
#include "test-common.h"

#include <glib/gstdio.h>
#include <string.h>
#include <webp/encode.h>
#include <webp/mux.h>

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
test_webp_roundtrip (void)
{
  GError *error = NULL;
  GdkPixbuf *src, *out;
  GdkPixbufFormat *format;

  if (!format_supported ("webp"))
    {
      g_test_skip ("format not supported");
      return;
    }

  format = format_by_name ("webp");
  g_assert_nonnull (format);
  g_assert_true (gdk_pixbuf_format_is_writable (format));
  g_assert_false (gdk_pixbuf_format_is_save_option_supported (format, "quality"));

  src = gdk_pixbuf_new (GDK_COLORSPACE_RGB, TRUE, 8, 4, 4);
  gdk_pixbuf_fill (src, 0x010203ff);
  gdk_pixbuf_save (src, "pixbuf-webp.webp", "webp", &error, NULL);
  g_assert_no_error (error);

  out = gdk_pixbuf_new_from_file ("pixbuf-webp.webp", &error);
  g_assert_no_error (error);
  g_assert_true (pixdata_equal (src, out, &error));
  g_assert_no_error (error);

  g_object_unref (out);
  g_object_unref (src);
  g_unlink ("pixbuf-webp.webp");
}

static void
fill_rgba (uint8_t *buf, int n, uint8_t r, uint8_t g, uint8_t b)
{
  int i;

  for (i = 0; i < n; i++)
    {
      buf[i * 4 + 0] = r;
      buf[i * 4 + 1] = g;
      buf[i * 4 + 2] = b;
      buf[i * 4 + 3] = 255;
    }
}

static void
test_webp_animation (void)
{
  WebPAnimEncoderOptions opts;
  WebPAnimEncoder *enc;
  WebPConfig config;
  WebPPicture pic;
  WebPData webp;
  uint8_t pixels[2 * 2 * 4];
  GError *error = NULL;
  GdkPixbufAnimation *anim;
  GdkPixbufAnimationIter *iter;
  GdkPixbuf *frame;
  const guchar *p;
  GTimeVal start = { 1, 0 };
  GTimeVal later = { 1, 150 * 1000 };

  if (!format_supported ("webp"))
    {
      g_test_skip ("format not supported");
      return;
    }

  g_assert_true (WebPAnimEncoderOptionsInit (&opts));
  enc = WebPAnimEncoderNew (2, 2, &opts);
  g_assert_nonnull (enc);
  g_assert_true (WebPConfigInit (&config));
  config.lossless = 1;
  g_assert_true (WebPValidateConfig (&config));

  fill_rgba (pixels, 4, 255, 0, 0);
  g_assert_true (WebPPictureInit (&pic));
  pic.use_argb = 1;
  pic.width = 2;
  pic.height = 2;
  g_assert_true (WebPPictureImportRGBA (&pic, pixels, 8));
  g_assert_true (WebPAnimEncoderAdd (enc, &pic, 0, &config));
  WebPPictureFree (&pic);

  fill_rgba (pixels, 4, 0, 255, 0);
  g_assert_true (WebPPictureInit (&pic));
  pic.use_argb = 1;
  pic.width = 2;
  pic.height = 2;
  g_assert_true (WebPPictureImportRGBA (&pic, pixels, 8));
  g_assert_true (WebPAnimEncoderAdd (enc, &pic, 100, &config));
  WebPPictureFree (&pic);

  g_assert_true (WebPAnimEncoderAdd (enc, NULL, 350, NULL));
  WebPDataInit (&webp);
  g_assert_true (WebPAnimEncoderAssemble (enc, &webp));
  WebPAnimEncoderDelete (enc);

  g_assert_true (g_file_set_contents ("pixbuf-webp-anim.webp",
                                     (const char *) webp.bytes, webp.size, &error));
  g_assert_no_error (error);
  WebPDataClear (&webp);

  anim = gdk_pixbuf_animation_new_from_file ("pixbuf-webp-anim.webp", &error);
  g_assert_no_error (error);
  g_assert_false (gdk_pixbuf_animation_is_static_image (anim));

  iter = gdk_pixbuf_animation_get_iter (anim, &start);
  g_assert_cmpint (gdk_pixbuf_animation_iter_get_delay_time (iter), ==, 100);
  frame = gdk_pixbuf_animation_iter_get_pixbuf (iter);
  p = gdk_pixbuf_get_pixels (frame);
  g_assert_cmpint (p[0], ==, 255);
  g_assert_cmpint (p[1], ==, 0);
  g_assert_cmpint (p[2], ==, 0);

  g_assert_true (gdk_pixbuf_animation_iter_advance (iter, &later));
  g_assert_cmpint (gdk_pixbuf_animation_iter_get_delay_time (iter), ==, 250);
  frame = gdk_pixbuf_animation_iter_get_pixbuf (iter);
  p = gdk_pixbuf_get_pixels (frame);
  g_assert_cmpint (p[0], ==, 0);
  g_assert_cmpint (p[1], ==, 255);
  g_assert_cmpint (p[2], ==, 0);

  g_object_unref (iter);
  g_object_unref (anim);
  g_unlink ("pixbuf-webp-anim.webp");
}

int
main (int argc, char **argv)
{
  g_test_init (&argc, &argv, NULL);
  g_test_add_func ("/pixbuf/webp/roundtrip", test_webp_roundtrip);
  g_test_add_func ("/pixbuf/webp/animation", test_webp_animation);
  return g_test_run ();
}
