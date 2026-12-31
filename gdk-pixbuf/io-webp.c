/* -*- Mode: C; tab-width: 8; indent-tabs-mode: nil; c-basic-offset: 2 -*- */
/* GdkPixbuf library - WebP loader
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
 */

#include "config.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <webp/decode.h>
#include <webp/demux.h>
#include <webp/encode.h>

#include "gdk-pixbuf/gdk-pixbuf.h"
#include "gdk-pixbuf/gdk-pixbuf-io.h"

/* Compressed-input and frame-count limits. The decoded canvas goes
 * through gdk_pixbuf_check_decode_size. libwebp still rejects a side
 * above its own 16383-pixel limit. These bounds are not a sandbox.
 */
#define WEBP_MAX_INPUT ((gsize) 256 * 1024 * 1024)
#define WEBP_MAX_FRAMES 4096

typedef struct _GdkPixbufWebpAnim GdkPixbufWebpAnim;
typedef struct _GdkPixbufWebpAnimClass GdkPixbufWebpAnimClass;
typedef struct _GdkPixbufWebpAnimIter GdkPixbufWebpAnimIter;
typedef struct _GdkPixbufWebpAnimIterClass GdkPixbufWebpAnimIterClass;

typedef struct {
        GdkPixbuf *pixbuf;
        int delay_ms;
} WebPFrame;

struct _GdkPixbufWebpAnim {
        GdkPixbufAnimation parent_instance;
        int width;
        int height;
        int total_time;
        /* 0 means the file asked for an infinite loop. Any other value is
         * the number of times to play the sequence. The ANIM chunk uses the
         * same numbers: 0 is infinite, and a positive count plays that many
         * times and then stays on the last frame.
         */
        unsigned int plays;
        int n_frames;
        WebPFrame *frames;
};

struct _GdkPixbufWebpAnimClass {
        GdkPixbufAnimationClass parent_class;
};

G_GNUC_BEGIN_IGNORE_DEPRECATIONS
struct _GdkPixbufWebpAnimIter {
        GdkPixbufAnimationIter parent_instance;
        GdkPixbufWebpAnim *anim;
        GTimeVal start_time;
        int position_ms;
        int current_frame;
        gboolean finished;
};
G_GNUC_END_IGNORE_DEPRECATIONS

struct _GdkPixbufWebpAnimIterClass {
        GdkPixbufAnimationIterClass parent_class;
};

static GdkPixbuf *
pixbuf_from_rgba (const uint8_t *rgba, int width, int height, GError **error)
{
        GdkPixbuf *pixbuf;
        int stride;
        int y;
        guchar *dest;

        if (!gdk_pixbuf_check_decode_size (width, height, 4, error))
                return NULL;

        pixbuf = gdk_pixbuf_new (GDK_COLORSPACE_RGB, TRUE, 8, width, height);
        if (pixbuf == NULL) {
                g_set_error_literal (error, GDK_PIXBUF_ERROR,
                                     GDK_PIXBUF_ERROR_INSUFFICIENT_MEMORY,
                                     "Not enough memory for WebP image");
                return NULL;
        }

        stride = gdk_pixbuf_get_rowstride (pixbuf);
        dest = gdk_pixbuf_get_pixels (pixbuf);
        for (y = 0; y < height; y++)
                memcpy (dest + (gsize) y * stride, rgba + (gsize) y * width * 4, (gsize) width * 4);

        return pixbuf;
}

G_GNUC_BEGIN_IGNORE_DEPRECATIONS
G_DEFINE_TYPE (GdkPixbufWebpAnim, gdk_pixbuf_webp_anim, GDK_TYPE_PIXBUF_ANIMATION)
G_DEFINE_TYPE (GdkPixbufWebpAnimIter, gdk_pixbuf_webp_anim_iter, GDK_TYPE_PIXBUF_ANIMATION_ITER)
G_GNUC_END_IGNORE_DEPRECATIONS

static void
gdk_pixbuf_webp_anim_finalize (GObject *object)
{
        GdkPixbufWebpAnim *anim = (GdkPixbufWebpAnim *) object;
        int i;

        for (i = 0; i < anim->n_frames; i++) {
                if (anim->frames[i].pixbuf)
                        g_object_unref (anim->frames[i].pixbuf);
        }
        g_free (anim->frames);

        G_OBJECT_CLASS (gdk_pixbuf_webp_anim_parent_class)->finalize (object);
}

static gboolean
gdk_pixbuf_webp_anim_is_static_image (GdkPixbufAnimation *animation)
{
        return ((GdkPixbufWebpAnim *) animation)->n_frames <= 1;
}

static GdkPixbuf *
gdk_pixbuf_webp_anim_get_static_image (GdkPixbufAnimation *animation)
{
        GdkPixbufWebpAnim *anim = (GdkPixbufWebpAnim *) animation;

        if (anim->n_frames < 1)
                return NULL;
        return anim->frames[0].pixbuf;
}

static void
gdk_pixbuf_webp_anim_get_size (GdkPixbufAnimation *animation,
                               int *width,
                               int *height)
{
        GdkPixbufWebpAnim *anim = (GdkPixbufWebpAnim *) animation;

        if (width)
                *width = anim->width;
        if (height)
                *height = anim->height;
}

/* frame is the canvas to show. finished is set once a finite loop count
 * has been played through. An infinite file (plays == 0) never finishes.
 */
static void
webp_locate (GdkPixbufWebpAnim *anim, int position_ms, int *frame, gboolean *finished)
{
        int t = 0;
        int i;
        int pos;

        *finished = FALSE;
        *frame = 0;
        if (anim->n_frames <= 1 || anim->total_time <= 0)
                return;

        if (anim->plays > 0) {
                gint64 limit;

                if ((guint64) anim->plays > (guint64) G_MAXINT64 / (guint64) anim->total_time)
                        limit = G_MAXINT64;
                else
                        limit = (gint64) anim->plays * (gint64) anim->total_time;
                if ((gint64) position_ms >= limit) {
                        *frame = anim->n_frames - 1;
                        *finished = TRUE;
                        return;
                }
        }

        pos = position_ms % anim->total_time;
        if (pos < 0)
                pos = 0;

        for (i = 0; i < anim->n_frames; i++) {
                int delay = anim->frames[i].delay_ms;

                if (delay < 0)
                        delay = 0;
                if (pos < t + delay || i == anim->n_frames - 1) {
                        *frame = i;
                        return;
                }
                t += delay;
        }
}

G_GNUC_BEGIN_IGNORE_DEPRECATIONS
static GdkPixbufAnimationIter *
gdk_pixbuf_webp_anim_get_iter (GdkPixbufAnimation *animation,
                               const GTimeVal *start_time)
{
        GdkPixbufWebpAnimIter *iter;

        iter = g_object_new (gdk_pixbuf_webp_anim_iter_get_type (), NULL);
        iter->anim = (GdkPixbufWebpAnim *) animation;
        g_object_ref (iter->anim);
        iter->start_time = *start_time;
        iter->position_ms = 0;
        iter->current_frame = 0;
        iter->finished = FALSE;
        return (GdkPixbufAnimationIter *) iter;
}
G_GNUC_END_IGNORE_DEPRECATIONS

static void
gdk_pixbuf_webp_anim_class_init (GdkPixbufWebpAnimClass *klass)
{
        GObjectClass *object_class = G_OBJECT_CLASS (klass);
        GdkPixbufAnimationClass *anim_class = GDK_PIXBUF_ANIMATION_CLASS (klass);

        object_class->finalize = gdk_pixbuf_webp_anim_finalize;
        anim_class->is_static_image = gdk_pixbuf_webp_anim_is_static_image;
        anim_class->get_static_image = gdk_pixbuf_webp_anim_get_static_image;
        anim_class->get_size = gdk_pixbuf_webp_anim_get_size;
        anim_class->get_iter = gdk_pixbuf_webp_anim_get_iter;
}

static void
gdk_pixbuf_webp_anim_init (GdkPixbufWebpAnim *anim)
{
}

static void
gdk_pixbuf_webp_anim_iter_finalize (GObject *object)
{
        GdkPixbufWebpAnimIter *iter = (GdkPixbufWebpAnimIter *) object;

        g_clear_object (&iter->anim);
        G_OBJECT_CLASS (gdk_pixbuf_webp_anim_iter_parent_class)->finalize (object);
}

static int
gdk_pixbuf_webp_anim_iter_get_delay_time (GdkPixbufAnimationIter *iter)
{
        GdkPixbufWebpAnimIter *webp_iter = (GdkPixbufWebpAnimIter *) iter;
        GdkPixbufWebpAnim *anim = webp_iter->anim;

        if (anim->n_frames <= 1 || webp_iter->finished)
                return -1;
        return anim->frames[webp_iter->current_frame].delay_ms;
}

static GdkPixbuf *
gdk_pixbuf_webp_anim_iter_get_pixbuf (GdkPixbufAnimationIter *iter)
{
        GdkPixbufWebpAnimIter *webp_iter = (GdkPixbufWebpAnimIter *) iter;

        return webp_iter->anim->frames[webp_iter->current_frame].pixbuf;
}

static gboolean
gdk_pixbuf_webp_anim_iter_on_currently_loading_frame (GdkPixbufAnimationIter *iter)
{
        return FALSE;
}

G_GNUC_BEGIN_IGNORE_DEPRECATIONS
static int
time_offset_ms (const GTimeVal *start, const GTimeVal *now)
{
        gint64 a, b;

        a = (gint64) start->tv_sec * 1000 + start->tv_usec / 1000;
        b = (gint64) now->tv_sec * 1000 + now->tv_usec / 1000;
        if (b <= a)
                return 0;
        if (b - a > G_MAXINT)
                return G_MAXINT;
        return (int) (b - a);
}

static gboolean
gdk_pixbuf_webp_anim_iter_advance (GdkPixbufAnimationIter *iter,
                                   const GTimeVal *current_time)
{
        GdkPixbufWebpAnimIter *webp_iter = (GdkPixbufWebpAnimIter *) iter;
        int position;
        int frame;
        gboolean finished;
        gboolean was_finished;

        position = time_offset_ms (&webp_iter->start_time, current_time);
        webp_locate (webp_iter->anim, position, &frame, &finished);
        webp_iter->position_ms = position;
        was_finished = webp_iter->finished;
        webp_iter->finished = finished;
        if (frame == webp_iter->current_frame && finished == was_finished)
                return FALSE;
        webp_iter->current_frame = frame;
        return TRUE;
}
G_GNUC_END_IGNORE_DEPRECATIONS

static void
gdk_pixbuf_webp_anim_iter_class_init (GdkPixbufWebpAnimIterClass *klass)
{
        GObjectClass *object_class = G_OBJECT_CLASS (klass);
        GdkPixbufAnimationIterClass *iter_class = GDK_PIXBUF_ANIMATION_ITER_CLASS (klass);

        object_class->finalize = gdk_pixbuf_webp_anim_iter_finalize;
        iter_class->get_delay_time = gdk_pixbuf_webp_anim_iter_get_delay_time;
        iter_class->get_pixbuf = gdk_pixbuf_webp_anim_iter_get_pixbuf;
        iter_class->on_currently_loading_frame = gdk_pixbuf_webp_anim_iter_on_currently_loading_frame;
        iter_class->advance = gdk_pixbuf_webp_anim_iter_advance;
}

static void
gdk_pixbuf_webp_anim_iter_init (GdkPixbufWebpAnimIter *iter)
{
}

static GdkPixbufAnimation *
webp_anim_new (WebPFrame *frames, int n_frames, int width, int height, unsigned int plays)
{
        GdkPixbufWebpAnim *anim;
        int i;
        int total = 0;

        anim = g_object_new (gdk_pixbuf_webp_anim_get_type (), NULL);
        anim->frames = frames;
        anim->n_frames = n_frames;
        anim->width = width;
        anim->height = height;
        anim->plays = plays;
        for (i = 0; i < n_frames; i++) {
                if (frames[i].delay_ms > 0 && total <= G_MAXINT - frames[i].delay_ms)
                        total += frames[i].delay_ms;
        }
        anim->total_time = total;
        return (GdkPixbufAnimation *) anim;
}

static gboolean
webp_decode (const guint8 *data,
             gsize len,
             gboolean want_animation,
             GdkPixbuf **out_pixbuf,
             GdkPixbufAnimation **out_anim,
             GError **error)
{
        WebPData webp_data;
        WebPAnimDecoder *dec = NULL;
        WebPAnimInfo info;
        const WebPDemuxer *demux;
        WebPIterator iter;
        int *delays = NULL;
        WebPFrame *frames = NULL;
        int n = 0;
        int collected = 0;
        gboolean have_iter = FALSE;
        gboolean ok = FALSE;
        uint32_t i;

        *out_pixbuf = NULL;
        if (out_anim)
                *out_anim = NULL;

        if (len == 0 || len > WEBP_MAX_INPUT) {
                g_set_error_literal (error, GDK_PIXBUF_ERROR,
                                     len == 0 ? GDK_PIXBUF_ERROR_CORRUPT_IMAGE
                                              : GDK_PIXBUF_ERROR_INSUFFICIENT_MEMORY,
                                     len == 0 ? "WebP image is empty" : "WebP input is too large");
                return FALSE;
        }

        webp_data.bytes = data;
        webp_data.size = len;
        dec = WebPAnimDecoderNew (&webp_data, NULL);
        if (dec == NULL || !WebPAnimDecoderGetInfo (dec, &info)) {
                g_set_error_literal (error, GDK_PIXBUF_ERROR, GDK_PIXBUF_ERROR_CORRUPT_IMAGE,
                                     "Could not read WebP image");
                goto out;
        }

        if (!gdk_pixbuf_check_decode_size ((int) info.canvas_width, (int) info.canvas_height, 4, error))
                goto out;
        if (info.frame_count == 0 || info.frame_count > WEBP_MAX_FRAMES) {
                g_set_error_literal (error, GDK_PIXBUF_ERROR, GDK_PIXBUF_ERROR_CORRUPT_IMAGE,
                                     "WebP frame count is invalid");
                goto out;
        }
        if ((gsize) info.frame_count > GDK_PIXBUF_MAX_DECODED_BYTES /
            ((gsize) info.canvas_width * (gsize) info.canvas_height * 4)) {
                g_set_error_literal (error, GDK_PIXBUF_ERROR, GDK_PIXBUF_ERROR_INSUFFICIENT_MEMORY,
                                     "WebP animation is too large");
                goto out;
        }

        demux = WebPAnimDecoderGetDemuxer (dec);
        delays = g_new (int, info.frame_count);
        if (demux != NULL && WebPDemuxGetFrame (demux, 1, &iter)) {
                have_iter = TRUE;
                do {
                        if (collected < (int) info.frame_count)
                                delays[collected] = iter.duration;
                        collected++;
                } while (WebPDemuxNextFrame (&iter));
        }
        if (collected != (int) info.frame_count) {
                g_set_error_literal (error, GDK_PIXBUF_ERROR, GDK_PIXBUF_ERROR_CORRUPT_IMAGE,
                                     "WebP frame durations do not match the frame count");
                goto out;
        }

        /* A still image only needs the first composited canvas. */
        n = (!want_animation || info.frame_count == 1) ? 1 : (int) info.frame_count;
        frames = g_new0 (WebPFrame, n);

        for (i = 0; i < (uint32_t) n; i++) {
                uint8_t *buf = NULL;
                int timestamp = 0;

                if (!WebPAnimDecoderGetNext (dec, &buf, &timestamp) || buf == NULL) {
                        g_set_error_literal (error, GDK_PIXBUF_ERROR, GDK_PIXBUF_ERROR_CORRUPT_IMAGE,
                                             "Could not decode WebP frame");
                        goto out;
                }
                frames[i].pixbuf = pixbuf_from_rgba (buf, (int) info.canvas_width,
                                                     (int) info.canvas_height, error);
                frames[i].delay_ms = delays[i];
                if (frames[i].pixbuf == NULL)
                        goto out;
        }

        *out_pixbuf = g_object_ref (frames[0].pixbuf);
        if (want_animation && n > 1 && out_anim) {
                /* info.loop_count is the ANIM chunk: 0 loops forever. */
                *out_anim = webp_anim_new (frames, n,
                                           (int) info.canvas_width,
                                           (int) info.canvas_height,
                                           info.loop_count);
                frames = NULL; /* owned by the animation */
        }
        ok = TRUE;

out:
        if (have_iter)
                WebPDemuxReleaseIterator (&iter);
        if (dec)
                WebPAnimDecoderDelete (dec);
        g_free (delays);
        if (frames) {
                int f;
                for (f = 0; f < n; f++) {
                        if (frames[f].pixbuf)
                                g_object_unref (frames[f].pixbuf);
                }
                g_free (frames);
        }
        return ok;
}

typedef struct {
        GByteArray *data;
        GdkPixbufModuleSizeFunc size_func;
        GdkPixbufModulePreparedFunc prepared_func;
        GdkPixbufModuleUpdatedFunc updated_func;
        gpointer user_data;
        gboolean failed;
} WebPContext;

static gpointer
gdk_pixbuf__webp_image_begin_load (GdkPixbufModuleSizeFunc size_func,
                                   GdkPixbufModulePreparedFunc prepared_func,
                                   GdkPixbufModuleUpdatedFunc updated_func,
                                   gpointer user_data,
                                   GError **error)
{
        WebPContext *context = g_new0 (WebPContext, 1);

        context->data = g_byte_array_new ();
        context->size_func = size_func;
        context->prepared_func = prepared_func;
        context->updated_func = updated_func;
        context->user_data = user_data;
        (void) error;
        return context;
}

static gboolean
gdk_pixbuf__webp_image_load_increment (gpointer data,
                                       const guchar *buf,
                                       guint size,
                                       GError **error)
{
        WebPContext *context = data;

        if (context->failed)
                return FALSE;
        if ((gsize) size > WEBP_MAX_INPUT ||
            context->data->len > WEBP_MAX_INPUT - size) {
                context->failed = TRUE;
                g_set_error_literal (error, GDK_PIXBUF_ERROR,
                                     GDK_PIXBUF_ERROR_INSUFFICIENT_MEMORY,
                                     "WebP input is too large");
                return FALSE;
        }
        g_byte_array_append (context->data, buf, size);
        return TRUE;
}

static gboolean
gdk_pixbuf__webp_image_stop_load (gpointer data, GError **error)
{
        WebPContext *context = data;
        GdkPixbuf *pixbuf = NULL;
        GdkPixbufAnimation *anim = NULL;
        gboolean ok = FALSE;

        if (context->failed) {
                g_byte_array_unref (context->data);
                g_free (context);
                return FALSE;
        }

        if (!webp_decode (context->data->data, context->data->len, TRUE,
                          &pixbuf, &anim, error))
                goto out;

        if (context->size_func) {
                gint width = gdk_pixbuf_get_width (pixbuf);
                gint height = gdk_pixbuf_get_height (pixbuf);

                /* The loader scales afterwards when the requested size differs.
                 * libwebp is not asked to scale; the canvas is what we return.
                 */
                context->size_func (&width, &height, context->user_data);
        }
        if (context->prepared_func)
                context->prepared_func (pixbuf, anim, context->user_data);
        if (context->updated_func)
                context->updated_func (pixbuf, 0, 0,
                                       gdk_pixbuf_get_width (pixbuf),
                                       gdk_pixbuf_get_height (pixbuf),
                                       context->user_data);
        ok = TRUE;

out:
        g_clear_object (&pixbuf);
        g_clear_object (&anim);
        g_byte_array_unref (context->data);
        g_free (context);
        return ok;
}

static GdkPixbuf *
gdk_pixbuf__webp_image_load (FILE *f, GError **error)
{
        GByteArray *buf;
        guchar tmp[64 * 1024];
        GdkPixbuf *pixbuf = NULL;

        buf = g_byte_array_new ();
        while (!feof (f) && !ferror (f)) {
                size_t n = fread (tmp, 1, sizeof tmp, f);

                if (n == 0)
                        break;
                if ((gsize) n > WEBP_MAX_INPUT || buf->len > WEBP_MAX_INPUT - n) {
                        g_set_error_literal (error, GDK_PIXBUF_ERROR,
                                             GDK_PIXBUF_ERROR_INSUFFICIENT_MEMORY,
                                             "WebP input is too large");
                        g_byte_array_unref (buf);
                        return NULL;
                }
                g_byte_array_append (buf, tmp, n);
        }
        if (ferror (f)) {
                gint save_errno = errno;
                g_set_error (error, G_FILE_ERROR, g_file_error_from_errno (save_errno),
                             "%s", g_strerror (save_errno));
                g_byte_array_unref (buf);
                return NULL;
        }

        if (!webp_decode (buf->data, buf->len, FALSE, &pixbuf, NULL, error))
                pixbuf = NULL;
        g_byte_array_unref (buf);
        return pixbuf;
}

static GdkPixbufAnimation *
gdk_pixbuf__webp_image_load_animation (FILE *f, GError **error)
{
        GByteArray *buf;
        guchar tmp[64 * 1024];
        GdkPixbuf *pixbuf = NULL;
        GdkPixbufAnimation *anim = NULL;

        buf = g_byte_array_new ();
        while (!feof (f) && !ferror (f)) {
                size_t n = fread (tmp, 1, sizeof tmp, f);

                if (n == 0)
                        break;
                if ((gsize) n > WEBP_MAX_INPUT || buf->len > WEBP_MAX_INPUT - n) {
                        g_set_error_literal (error, GDK_PIXBUF_ERROR,
                                             GDK_PIXBUF_ERROR_INSUFFICIENT_MEMORY,
                                             "WebP input is too large");
                        g_byte_array_unref (buf);
                        return NULL;
                }
                g_byte_array_append (buf, tmp, n);
        }
        if (ferror (f)) {
                gint save_errno = errno;
                g_set_error (error, G_FILE_ERROR, g_file_error_from_errno (save_errno),
                             "%s", g_strerror (save_errno));
                g_byte_array_unref (buf);
                return NULL;
        }

        if (!webp_decode (buf->data, buf->len, TRUE, &pixbuf, &anim, error)) {
                g_byte_array_unref (buf);
                return NULL;
        }
        g_byte_array_unref (buf);

        if (anim) {
                g_object_unref (pixbuf);
                return anim;
        }

        G_GNUC_BEGIN_IGNORE_DEPRECATIONS
        anim = gdk_pixbuf_non_anim_new (pixbuf);
        G_GNUC_END_IGNORE_DEPRECATIONS
        g_object_unref (pixbuf);
        return anim;
}

static gboolean
encode_lossless (GdkPixbuf *pixbuf, uint8_t **output, size_t *output_size, GError **error)
{
        int width, height, stride, channels;
        const uint8_t *pixels;
        size_t size;

        if (gdk_pixbuf_get_colorspace (pixbuf) != GDK_COLORSPACE_RGB ||
            gdk_pixbuf_get_bits_per_sample (pixbuf) != 8) {
                g_set_error_literal (error, GDK_PIXBUF_ERROR, GDK_PIXBUF_ERROR_UNSUPPORTED_OPERATION,
                                     "WebP saver only accepts 8-bit RGB");
                return FALSE;
        }

        width = gdk_pixbuf_get_width (pixbuf);
        height = gdk_pixbuf_get_height (pixbuf);
        channels = gdk_pixbuf_get_n_channels (pixbuf);
        if (!gdk_pixbuf_check_decode_size (width, height, channels, error))
                return FALSE;

        stride = gdk_pixbuf_get_rowstride (pixbuf);
        pixels = gdk_pixbuf_get_pixels (pixbuf);
        if (gdk_pixbuf_get_has_alpha (pixbuf))
                size = WebPEncodeLosslessRGBA (pixels, width, height, stride, output);
        else
                size = WebPEncodeLosslessRGB (pixels, width, height, stride, output);

        if (size == 0 || *output == NULL) {
                g_set_error_literal (error, GDK_PIXBUF_ERROR, GDK_PIXBUF_ERROR_FAILED,
                                     "Could not encode WebP");
                return FALSE;
        }
        *output_size = size;
        return TRUE;
}

static gboolean
gdk_pixbuf__webp_image_save (FILE *f,
                             GdkPixbuf *pixbuf,
                             gchar **keys,
                             gchar **values,
                             GError **error)
{
        uint8_t *output = NULL;
        size_t output_size = 0;
        gboolean ok;

        (void) keys;
        (void) values;
        if (!encode_lossless (pixbuf, &output, &output_size, error))
                return FALSE;

        ok = fwrite (output, 1, output_size, f) == output_size;
        WebPFree (output);
        if (!ok) {
                gint save_errno = errno;
                g_set_error (error, G_FILE_ERROR, g_file_error_from_errno (save_errno),
                             "%s", g_strerror (save_errno));
                return FALSE;
        }
        return TRUE;
}

static gboolean
gdk_pixbuf__webp_image_save_to_callback (GdkPixbufSaveFunc save_func,
                                         gpointer user_data,
                                         GdkPixbuf *pixbuf,
                                         gchar **keys,
                                         gchar **values,
                                         GError **error)
{
        uint8_t *output = NULL;
        size_t output_size = 0;
        gboolean ok;

        (void) keys;
        (void) values;
        if (!encode_lossless (pixbuf, &output, &output_size, error))
                return FALSE;

        ok = save_func ((const gchar *) output, output_size, error, user_data);
        WebPFree (output);
        return ok;
}

/* Glycin's WebP module advertises no save options. Lossless is the default
 * so a save/load round trip can be exact. */
static gboolean
gdk_pixbuf__webp_is_save_option_supported (const gchar *option_key)
{
        (void) option_key;
        return FALSE;
}

#ifndef INCLUDE_webp
#define MODULE_ENTRY(function) G_MODULE_EXPORT void function
#else
#define MODULE_ENTRY(function) void _gdk_pixbuf__webp_ ## function
#endif

MODULE_ENTRY (fill_vtable) (GdkPixbufModule *module)
{
        module->load = gdk_pixbuf__webp_image_load;
        module->begin_load = gdk_pixbuf__webp_image_begin_load;
        module->stop_load = gdk_pixbuf__webp_image_stop_load;
        module->load_increment = gdk_pixbuf__webp_image_load_increment;
        module->load_animation = gdk_pixbuf__webp_image_load_animation;
        module->save = gdk_pixbuf__webp_image_save;
        module->save_to_callback = gdk_pixbuf__webp_image_save_to_callback;
        module->is_save_option_supported = gdk_pixbuf__webp_is_save_option_supported;
}

MODULE_ENTRY (fill_info) (GdkPixbufFormat *info)
{
        static const GdkPixbufModulePattern signature[] = {
                { "RIFF    WEBP", "    xxxx    ", 100 },
                { NULL, NULL, 0 }
        };
        static const gchar *mime_types[] = {
                "image/webp",
                NULL
        };
        static const gchar *extensions[] = {
                "webp",
                NULL
        };

        info->name = "webp";
        info->signature = (GdkPixbufModulePattern *) signature;
        info->description = "WebP";
        info->mime_types = (gchar **) mime_types;
        info->extensions = (gchar **) extensions;
        info->flags = GDK_PIXBUF_FORMAT_WRITABLE | GDK_PIXBUF_FORMAT_THREADSAFE;
        info->license = "LGPL";
}
