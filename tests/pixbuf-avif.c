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

#include <avif/avif.h>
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
  GdkPixbufAnimation *anim_still;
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

  anim_still = gdk_pixbuf_animation_new_from_file ("pixbuf-avif.avif", &error);
  g_assert_no_error (error);
  g_assert_true (gdk_pixbuf_animation_is_static_image (anim_still));
  g_object_unref (anim_still);

  g_unlink ("pixbuf-avif.avif");
  g_unlink ("pixbuf-avif-bad.avif");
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

/* Red for 100 ms, then green for 250 ms. repetition is libavif's count:
 * 0 plays once, AVIF_REPETITION_COUNT_INFINITE loops.
 */
static GdkPixbufAnimation *
load_avif_anim (int repetition, const char *path)
{
  avifImage *image;
  avifEncoder *encoder;
  avifRGBImage rgb;
  avifRWData output = AVIF_DATA_EMPTY;
  uint8_t pixels[2 * 2 * 4];
  avifResult result;
  int frame;
  GError *error = NULL;
  GdkPixbufAnimation *anim = NULL;

  image = avifImageCreate (2, 2, 8, AVIF_PIXEL_FORMAT_YUV444);
  encoder = avifEncoderCreate ();
  g_assert_nonnull (image);
  g_assert_nonnull (encoder);

  image->matrixCoefficients = AVIF_MATRIX_COEFFICIENTS_IDENTITY;
  image->yuvRange = AVIF_RANGE_FULL;
  encoder->quality = AVIF_QUALITY_LOSSLESS;
  encoder->qualityAlpha = AVIF_QUALITY_LOSSLESS;
  encoder->speed = 6;
  encoder->timescale = 1000;
  encoder->repetitionCount = repetition;

  for (frame = 0; frame < 2; frame++)
    {
      fill_rgba (pixels, 4, frame == 0 ? 255 : 0, frame == 0 ? 0 : 255, 0);
      avifRGBImageSetDefaults (&rgb, image);
      rgb.format = AVIF_RGB_FORMAT_RGBA;
      rgb.depth = 8;
      rgb.pixels = pixels;
      rgb.rowBytes = 8;
      result = avifImageRGBToYUV (image, &rgb);
      g_assert_cmpint (result, ==, AVIF_RESULT_OK);
      result = avifEncoderAddImage (encoder, image, frame == 0 ? 100 : 250, AVIF_ADD_IMAGE_FLAG_NONE);
      g_assert_cmpint (result, ==, AVIF_RESULT_OK);
    }

  result = avifEncoderFinish (encoder, &output);
  g_assert_cmpint (result, ==, AVIF_RESULT_OK);
  g_assert_true (g_file_set_contents (path, (const char *) output.data, output.size, &error));
  g_assert_no_error (error);

  avifRWDataFree (&output);
  avifEncoderDestroy (encoder);
  avifImageDestroy (image);

  anim = gdk_pixbuf_animation_new_from_file (path, &error);
  g_assert_no_error (error);
  g_assert_false (gdk_pixbuf_animation_is_static_image (anim));
  g_assert_cmpint (gdk_pixbuf_animation_get_width (anim), ==, 2);
  g_assert_cmpint (gdk_pixbuf_animation_get_height (anim), ==, 2);
  return anim;
}

static void
assert_avif_pixel (GdkPixbufAnimationIter *iter, int delay, int r, int g, int b)
{
  GdkPixbuf *frame = gdk_pixbuf_animation_iter_get_pixbuf (iter);
  const guchar *p = gdk_pixbuf_get_pixels (frame);

  g_assert_cmpint (gdk_pixbuf_animation_iter_get_delay_time (iter), ==, delay);
  g_assert_cmpint (gdk_pixbuf_get_width (frame), ==, 2);
  g_assert_cmpint (gdk_pixbuf_get_height (frame), ==, 2);
  g_assert_cmpint (p[0], ==, r);
  g_assert_cmpint (p[1], ==, g);
  g_assert_cmpint (p[2], ==, b);
  g_assert_cmpint (p[3], ==, 255);
}

static void
test_avif_animation (void)
{
  GError *error = NULL;
  char *contents = NULL;
  gsize length = 0;
  GdkPixbufLoader *loader;
  GdkPixbufAnimation *anim;
  GdkPixbufAnimationIter *iter;
  GTimeVal start = { 1, 0 };
  GTimeVal at_150 = { 1, 150 * 1000 };
  GTimeVal at_350 = { 1, 350 * 1000 };
  GTimeVal at_500 = { 1, 500 * 1000 };
  GTimeVal at_700 = { 1, 700 * 1000 };

  if (!format_supported ("avif"))
    {
      g_test_skip ("format not supported");
      return;
    }

  anim = load_avif_anim (AVIF_REPETITION_COUNT_INFINITE, "pixbuf-avif-loop.avif");
  iter = gdk_pixbuf_animation_get_iter (anim, &start);
  assert_avif_pixel (iter, 100, 255, 0, 0);
  g_assert_true (gdk_pixbuf_animation_iter_advance (iter, &at_150));
  assert_avif_pixel (iter, 250, 0, 255, 0);
  g_assert_true (gdk_pixbuf_animation_iter_advance (iter, &at_350));
  assert_avif_pixel (iter, 100, 255, 0, 0);
  g_object_unref (iter);
  g_object_unref (anim);

  g_assert_true (g_file_get_contents ("pixbuf-avif-loop.avif", &contents, &length, &error));
  g_assert_no_error (error);
  loader = gdk_pixbuf_loader_new_with_type ("avif", &error);
  g_assert_no_error (error);
  g_assert_true (gdk_pixbuf_loader_write (loader, (const guchar *) contents, length, &error));
  g_assert_no_error (error);
  g_assert_true (gdk_pixbuf_loader_close (loader, &error));
  g_assert_no_error (error);
  anim = gdk_pixbuf_loader_get_animation (loader);
  g_assert_false (gdk_pixbuf_animation_is_static_image (anim));
  iter = gdk_pixbuf_animation_get_iter (anim, &start);
  assert_avif_pixel (iter, 100, 255, 0, 0);
  g_object_unref (iter);
  g_object_unref (loader);
  g_free (contents);
  g_unlink ("pixbuf-avif-loop.avif");

  /* repetitionCount 0 means play the sequence once. */
  anim = load_avif_anim (0, "pixbuf-avif-once.avif");
  iter = gdk_pixbuf_animation_get_iter (anim, &start);
  assert_avif_pixel (iter, 100, 255, 0, 0);
  g_assert_true (gdk_pixbuf_animation_iter_advance (iter, &at_150));
  assert_avif_pixel (iter, 250, 0, 255, 0);
  g_assert_true (gdk_pixbuf_animation_iter_advance (iter, &at_350));
  assert_avif_pixel (iter, -1, 0, 255, 0);
  g_assert_false (gdk_pixbuf_animation_iter_advance (iter, &at_700));
  assert_avif_pixel (iter, -1, 0, 255, 0);
  g_object_unref (iter);
  g_object_unref (anim);
  g_unlink ("pixbuf-avif-once.avif");

  /* repetitionCount 1 means play twice. 350 ms starts the second play. */
  anim = load_avif_anim (1, "pixbuf-avif-twice.avif");
  iter = gdk_pixbuf_animation_get_iter (anim, &start);
  g_assert_true (gdk_pixbuf_animation_iter_advance (iter, &at_150));
  assert_avif_pixel (iter, 250, 0, 255, 0);
  g_assert_true (gdk_pixbuf_animation_iter_advance (iter, &at_350));
  assert_avif_pixel (iter, 100, 255, 0, 0);
  g_assert_true (gdk_pixbuf_animation_iter_advance (iter, &at_500));
  assert_avif_pixel (iter, 250, 0, 255, 0);
  g_assert_true (gdk_pixbuf_animation_iter_advance (iter, &at_700));
  assert_avif_pixel (iter, -1, 0, 255, 0);
  g_object_unref (iter);
  g_object_unref (anim);
  g_unlink ("pixbuf-avif-twice.avif");
}

int
main (int argc, char **argv)
{
  g_test_init (&argc, &argv, NULL);
  g_test_add_func ("/pixbuf/avif/roundtrip", test_avif_roundtrip);
  g_test_add_func ("/pixbuf/avif/animation", test_avif_animation);
  return g_test_run ();
}
