/* -*- Mode: C; tab-width: 8; indent-tabs-mode: nil; c-basic-offset: 2 -*- */
/* GdkPixbuf library - AVIF loader
 *
 * Copyright (C) 2026 Randy Butler
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, see <http://www.gnu.org/licenses/>.
 *
 * Link this module to a libavif built with dav1d and/or libaom.
 * Do not enable rav1e. Animation is first-frame only.
 */

#include "config.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <avif/avif.h>

#include "gdk-pixbuf/gdk-pixbuf.h"
#include "gdk-pixbuf/gdk-pixbuf-io.h"

#define AVIF_LOADER_MAX_DIMENSION 32767
#define AVIF_LOADER_MAX_BYTES ((gsize) 1024 * 1024 * 1024)
#define AVIF_LOADER_MAX_INPUT ((gsize) 256 * 1024 * 1024)

static gboolean
dimensions_ok (int width, int height, int channels, GError **error)
{
        gsize row;

        if (width <= 0 || height <= 0 ||
            width > AVIF_LOADER_MAX_DIMENSION || height > AVIF_LOADER_MAX_DIMENSION) {
                g_set_error_literal (error, GDK_PIXBUF_ERROR,
                                     GDK_PIXBUF_ERROR_CORRUPT_IMAGE,
                                     "AVIF image dimensions are invalid");
                return FALSE;
        }

        row = (gsize) width * (gsize) channels;
        if (row > AVIF_LOADER_MAX_BYTES / (gsize) height) {
                g_set_error_literal (error, GDK_PIXBUF_ERROR,
                                     GDK_PIXBUF_ERROR_INSUFFICIENT_MEMORY,
                                     "AVIF image is too large");
                return FALSE;
        }
        return TRUE;
}

static gboolean
read_capped (FILE *f, GByteArray *buf, GError **error)
{
        guchar tmp[64 * 1024];

        while (!feof (f) && !ferror (f)) {
                size_t n = fread (tmp, 1, sizeof tmp, f);

                if (n == 0)
                        break;
                if ((gsize) n > AVIF_LOADER_MAX_INPUT ||
                    buf->len > AVIF_LOADER_MAX_INPUT - n) {
                        g_set_error_literal (error, GDK_PIXBUF_ERROR,
                                             GDK_PIXBUF_ERROR_INSUFFICIENT_MEMORY,
                                             "AVIF input is too large");
                        return FALSE;
                }
                g_byte_array_append (buf, tmp, n);
        }
        if (ferror (f)) {
                gint save_errno = errno;
                g_set_error (error, G_FILE_ERROR, g_file_error_from_errno (save_errno),
                             "%s", g_strerror (save_errno));
                return FALSE;
        }
        return TRUE;
}

static GdkPixbuf *
avif_decode_memory (const guint8 *data, gsize len, GError **error)
{
        avifDecoder *decoder = NULL;
        avifImage *image = NULL;
        avifRGBImage rgb;
        GdkPixbuf *pixbuf = NULL;
        avifResult result;

        if (len == 0 || len > AVIF_LOADER_MAX_INPUT) {
                g_set_error_literal (error, GDK_PIXBUF_ERROR,
                                     len == 0 ? GDK_PIXBUF_ERROR_CORRUPT_IMAGE
                                              : GDK_PIXBUF_ERROR_INSUFFICIENT_MEMORY,
                                     len == 0 ? "AVIF image is empty" : "AVIF input is too large");
                return NULL;
        }

        decoder = avifDecoderCreate ();
        image = avifImageCreateEmpty ();
        if (decoder == NULL || image == NULL) {
                g_set_error_literal (error, GDK_PIXBUF_ERROR,
                                     GDK_PIXBUF_ERROR_INSUFFICIENT_MEMORY,
                                     "Not enough memory for AVIF image");
                goto out;
        }

        result = avifDecoderReadMemory (decoder, image, data, len);
        if (result != AVIF_RESULT_OK) {
                g_set_error (error, GDK_PIXBUF_ERROR, GDK_PIXBUF_ERROR_CORRUPT_IMAGE,
                             "Could not read AVIF image: %s", avifResultToString (result));
                goto out;
        }

        if (!dimensions_ok ((int) image->width, (int) image->height, 4, error))
                goto out;

        pixbuf = gdk_pixbuf_new (GDK_COLORSPACE_RGB, TRUE, 8,
                                 (int) image->width, (int) image->height);
        if (pixbuf == NULL) {
                g_set_error_literal (error, GDK_PIXBUF_ERROR,
                                     GDK_PIXBUF_ERROR_INSUFFICIENT_MEMORY,
                                     "Not enough memory for AVIF image");
                goto out;
        }

        avifRGBImageSetDefaults (&rgb, image);
        rgb.format = AVIF_RGB_FORMAT_RGBA;
        rgb.depth = 8;
        rgb.pixels = gdk_pixbuf_get_pixels (pixbuf);
        rgb.rowBytes = (uint32_t) gdk_pixbuf_get_rowstride (pixbuf);
        result = avifImageYUVToRGB (image, &rgb);
        if (result != AVIF_RESULT_OK) {
                g_set_error (error, GDK_PIXBUF_ERROR, GDK_PIXBUF_ERROR_CORRUPT_IMAGE,
                             "Could not convert AVIF image: %s", avifResultToString (result));
                g_clear_object (&pixbuf);
        }

out:
        if (image)
                avifImageDestroy (image);
        if (decoder)
                avifDecoderDestroy (decoder);
        return pixbuf;
}

typedef struct {
        GByteArray *data;
        GdkPixbufModuleSizeFunc size_func;
        GdkPixbufModulePreparedFunc prepared_func;
        GdkPixbufModuleUpdatedFunc updated_func;
        gpointer user_data;
        gboolean failed;
} AvifContext;

static gpointer
gdk_pixbuf__avif_image_begin_load (GdkPixbufModuleSizeFunc size_func,
                                   GdkPixbufModulePreparedFunc prepared_func,
                                   GdkPixbufModuleUpdatedFunc updated_func,
                                   gpointer user_data,
                                   GError **error)
{
        AvifContext *context = g_new0 (AvifContext, 1);

        context->data = g_byte_array_new ();
        context->size_func = size_func;
        context->prepared_func = prepared_func;
        context->updated_func = updated_func;
        context->user_data = user_data;
        (void) error;
        return context;
}

static gboolean
gdk_pixbuf__avif_image_load_increment (gpointer data,
                                       const guchar *buf,
                                       guint size,
                                       GError **error)
{
        AvifContext *context = data;

        if (context->failed)
                return FALSE;
        if ((gsize) size > AVIF_LOADER_MAX_INPUT ||
            context->data->len > AVIF_LOADER_MAX_INPUT - size) {
                context->failed = TRUE;
                g_set_error_literal (error, GDK_PIXBUF_ERROR,
                                     GDK_PIXBUF_ERROR_INSUFFICIENT_MEMORY,
                                     "AVIF input is too large");
                return FALSE;
        }
        g_byte_array_append (context->data, buf, size);
        return TRUE;
}

static gboolean
gdk_pixbuf__avif_image_stop_load (gpointer data, GError **error)
{
        AvifContext *context = data;
        GdkPixbuf *pixbuf = NULL;
        gboolean ok = FALSE;

        if (!context->failed)
                pixbuf = avif_decode_memory (context->data->data, context->data->len, error);
        if (pixbuf != NULL) {
                if (context->size_func) {
                        gint width = gdk_pixbuf_get_width (pixbuf);
                        gint height = gdk_pixbuf_get_height (pixbuf);

                        context->size_func (&width, &height, context->user_data);
                }
                if (context->prepared_func)
                        context->prepared_func (pixbuf, NULL, context->user_data);
                if (context->updated_func)
                        context->updated_func (pixbuf, 0, 0,
                                               gdk_pixbuf_get_width (pixbuf),
                                               gdk_pixbuf_get_height (pixbuf),
                                               context->user_data);
                ok = TRUE;
        }

        g_clear_object (&pixbuf);
        g_byte_array_unref (context->data);
        g_free (context);
        return ok;
}

static GdkPixbuf *
gdk_pixbuf__avif_image_load (FILE *f, GError **error)
{
        GByteArray *buf = g_byte_array_new ();
        GdkPixbuf *pixbuf = NULL;

        if (!read_capped (f, buf, error)) {
                g_byte_array_unref (buf);
                return NULL;
        }
        pixbuf = avif_decode_memory (buf->data, buf->len, error);
        g_byte_array_unref (buf);
        return pixbuf;
}

static gboolean
parse_quality (gchar **keys, gchar **values, int *quality, GError **error)
{
        int i;

        *quality = AVIF_QUALITY_DEFAULT;
        if (keys == NULL)
                return TRUE;

        for (i = 0; keys[i] != NULL; i++) {
                if (strcmp (keys[i], "quality") == 0) {
                        char *end = NULL;
                        long value;

                        if (values == NULL || values[i] == NULL) {
                                g_set_error_literal (error, GDK_PIXBUF_ERROR,
                                                     GDK_PIXBUF_ERROR_BAD_OPTION,
                                                     "AVIF quality is missing");
                                return FALSE;
                        }
                        value = strtol (values[i], &end, 10);
                        if (end == values[i] || (end && *end != '\0') ||
                            value < AVIF_QUALITY_WORST || value > AVIF_QUALITY_BEST) {
                                g_set_error (error, GDK_PIXBUF_ERROR, GDK_PIXBUF_ERROR_BAD_OPTION,
                                             "AVIF quality must be a value between 0 and 100; value '%s' is not allowed.",
                                             values[i]);
                                return FALSE;
                        }
                        *quality = (int) value;
                }
        }
        return TRUE;
}

static gboolean
encode_avif (GdkPixbuf *pixbuf, int quality, avifRWData *output, GError **error)
{
        avifImage *image = NULL;
        avifEncoder *encoder = NULL;
        avifRGBImage rgb;
        avifResult result;
        int width, height;
        gboolean has_alpha;
        gboolean ok = FALSE;

        if (gdk_pixbuf_get_colorspace (pixbuf) != GDK_COLORSPACE_RGB ||
            gdk_pixbuf_get_bits_per_sample (pixbuf) != 8) {
                g_set_error_literal (error, GDK_PIXBUF_ERROR, GDK_PIXBUF_ERROR_UNSUPPORTED_OPERATION,
                                     "AVIF saver only accepts 8-bit RGB");
                return FALSE;
        }

        width = gdk_pixbuf_get_width (pixbuf);
        height = gdk_pixbuf_get_height (pixbuf);
        has_alpha = gdk_pixbuf_get_has_alpha (pixbuf);
        if (!dimensions_ok (width, height, has_alpha ? 4 : 3, error))
                return FALSE;

        image = avifImageCreate ((uint32_t) width, (uint32_t) height, 8, AVIF_PIXEL_FORMAT_YUV444);
        encoder = avifEncoderCreate ();
        if (image == NULL || encoder == NULL) {
                g_set_error_literal (error, GDK_PIXBUF_ERROR, GDK_PIXBUF_ERROR_INSUFFICIENT_MEMORY,
                                     "Not enough memory to save AVIF");
                goto out;
        }

        /* Quality 100 is the lossless endpoint. Identity coefficients keep
         * 8-bit RGB exact in 4:4:4, which is what the round-trip test checks.
         */
        if (quality == AVIF_QUALITY_LOSSLESS) {
                image->matrixCoefficients = AVIF_MATRIX_COEFFICIENTS_IDENTITY;
                image->yuvRange = AVIF_RANGE_FULL;
        }
        if (quality != AVIF_QUALITY_DEFAULT) {
                encoder->quality = quality;
                encoder->qualityAlpha = quality;
        }
        encoder->speed = 6;

        avifRGBImageSetDefaults (&rgb, image);
        rgb.format = has_alpha ? AVIF_RGB_FORMAT_RGBA : AVIF_RGB_FORMAT_RGB;
        rgb.depth = 8;
        rgb.pixels = gdk_pixbuf_get_pixels (pixbuf);
        rgb.rowBytes = (uint32_t) gdk_pixbuf_get_rowstride (pixbuf);
        result = avifImageRGBToYUV (image, &rgb);
        if (result != AVIF_RESULT_OK) {
                g_set_error (error, GDK_PIXBUF_ERROR, GDK_PIXBUF_ERROR_FAILED,
                             "Could not convert image for AVIF: %s", avifResultToString (result));
                goto out;
        }

        result = avifEncoderAddImage (encoder, image, 1, AVIF_ADD_IMAGE_FLAG_SINGLE);
        if (result != AVIF_RESULT_OK) {
                g_set_error (error, GDK_PIXBUF_ERROR, GDK_PIXBUF_ERROR_FAILED,
                             "Could not encode AVIF: %s", avifResultToString (result));
                goto out;
        }
        result = avifEncoderFinish (encoder, output);
        if (result != AVIF_RESULT_OK) {
                g_set_error (error, GDK_PIXBUF_ERROR, GDK_PIXBUF_ERROR_FAILED,
                             "Could not finish AVIF: %s", avifResultToString (result));
                goto out;
        }
        ok = TRUE;

out:
        if (encoder)
                avifEncoderDestroy (encoder);
        if (image)
                avifImageDestroy (image);
        return ok;
}

static gboolean
gdk_pixbuf__avif_image_save (FILE *f,
                             GdkPixbuf *pixbuf,
                             gchar **keys,
                             gchar **values,
                             GError **error)
{
        avifRWData output = AVIF_DATA_EMPTY;
        int quality = AVIF_QUALITY_DEFAULT;
        gboolean ok;

        if (!parse_quality (keys, values, &quality, error))
                return FALSE;
        if (!encode_avif (pixbuf, quality, &output, error))
                return FALSE;

        ok = fwrite (output.data, 1, output.size, f) == output.size;
        avifRWDataFree (&output);
        if (!ok) {
                gint save_errno = errno;
                g_set_error (error, G_FILE_ERROR, g_file_error_from_errno (save_errno),
                             "%s", g_strerror (save_errno));
                return FALSE;
        }
        return TRUE;
}

static gboolean
gdk_pixbuf__avif_image_save_to_callback (GdkPixbufSaveFunc save_func,
                                         gpointer user_data,
                                         GdkPixbuf *pixbuf,
                                         gchar **keys,
                                         gchar **values,
                                         GError **error)
{
        avifRWData output = AVIF_DATA_EMPTY;
        int quality = AVIF_QUALITY_DEFAULT;
        gboolean ok;

        if (!parse_quality (keys, values, &quality, error))
                return FALSE;
        if (!encode_avif (pixbuf, quality, &output, error))
                return FALSE;

        ok = save_func ((const gchar *) output.data, output.size, error, user_data);
        avifRWDataFree (&output);
        return ok;
}

static gboolean
gdk_pixbuf__avif_is_save_option_supported (const gchar *option_key)
{
        return g_strcmp0 (option_key, "quality") == 0;
}

#ifndef INCLUDE_avif
#define MODULE_ENTRY(function) G_MODULE_EXPORT void function
#else
#define MODULE_ENTRY(function) void _gdk_pixbuf__avif_ ## function
#endif

MODULE_ENTRY (fill_vtable) (GdkPixbufModule *module)
{
        module->load = gdk_pixbuf__avif_image_load;
        module->begin_load = gdk_pixbuf__avif_image_begin_load;
        module->stop_load = gdk_pixbuf__avif_image_stop_load;
        module->load_increment = gdk_pixbuf__avif_image_load_increment;
        module->save = gdk_pixbuf__avif_image_save;
        module->save_to_callback = gdk_pixbuf__avif_image_save_to_callback;
        module->is_save_option_supported = gdk_pixbuf__avif_is_save_option_supported;
}

MODULE_ENTRY (fill_info) (GdkPixbufFormat *info)
{
        static const GdkPixbufModulePattern signature[] = {
                { "    ftypavif", "xxxx        ", 100 },
                { "    ftypavis", "xxxx        ", 100 },
                { NULL, NULL, 0 }
        };
        static const gchar *mime_types[] = {
                "image/avif",
                NULL
        };
        static const gchar *extensions[] = {
                "avif",
                NULL
        };

        info->name = "avif";
        info->signature = (GdkPixbufModulePattern *) signature;
        info->description = "AVIF";
        info->mime_types = (gchar **) mime_types;
        info->extensions = (gchar **) extensions;
        info->flags = GDK_PIXBUF_FORMAT_WRITABLE | GDK_PIXBUF_FORMAT_THREADSAFE;
        info->license = "LGPL";
}
