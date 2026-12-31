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
 * Do not enable rav1e. A single-frame file stays a still image. A
 * sequence becomes a GdkPixbufAnimation.
 */

#include "config.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <avif/avif.h>

#include "gdk-pixbuf/gdk-pixbuf.h"
#include "gdk-pixbuf/gdk-pixbuf-io.h"

/* Compressed-input and frame-count limits. Each decoded frame goes
 * through gdk_pixbuf_check_decode_size, and the frames of one sequence
 * together stay inside GDK_PIXBUF_MAX_DECODED_BYTES. This is not a sandbox.
 */
#define AVIF_LOADER_MAX_INPUT ((gsize) 256 * 1024 * 1024)
#define AVIF_MAX_FRAMES 4096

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

typedef struct _GdkPixbufAvifAnim GdkPixbufAvifAnim;
typedef struct _GdkPixbufAvifAnimClass GdkPixbufAvifAnimClass;
typedef struct _GdkPixbufAvifAnimIter GdkPixbufAvifAnimIter;
typedef struct _GdkPixbufAvifAnimIterClass GdkPixbufAvifAnimIterClass;

typedef struct {
        GdkPixbuf *pixbuf;
        int delay_ms;
} AvifFrame;

struct _GdkPixbufAvifAnim {
        GdkPixbufAnimation parent_instance;
        int width;
        int height;
        int total_time;
        /* 0 means infinite. A positive value is the number of times to play
         * the sequence, then stay on the last frame.
         */
        unsigned int plays;
        int n_frames;
        AvifFrame *frames;
};

struct _GdkPixbufAvifAnimClass {
        GdkPixbufAnimationClass parent_class;
};

G_GNUC_BEGIN_IGNORE_DEPRECATIONS
struct _GdkPixbufAvifAnimIter {
        GdkPixbufAnimationIter parent_instance;
        GdkPixbufAvifAnim *anim;
        GTimeVal start_time;
        int current_frame;
        gboolean finished;
};
G_GNUC_END_IGNORE_DEPRECATIONS

struct _GdkPixbufAvifAnimIterClass {
        GdkPixbufAnimationIterClass parent_class;
};

G_GNUC_BEGIN_IGNORE_DEPRECATIONS
G_DEFINE_TYPE (GdkPixbufAvifAnim, gdk_pixbuf_avif_anim, GDK_TYPE_PIXBUF_ANIMATION)
G_DEFINE_TYPE (GdkPixbufAvifAnimIter, gdk_pixbuf_avif_anim_iter, GDK_TYPE_PIXBUF_ANIMATION_ITER)
G_GNUC_END_IGNORE_DEPRECATIONS

static void
gdk_pixbuf_avif_anim_finalize (GObject *object)
{
        GdkPixbufAvifAnim *anim = (GdkPixbufAvifAnim *) object;
        int i;

        for (i = 0; i < anim->n_frames; i++) {
                if (anim->frames[i].pixbuf)
                        g_object_unref (anim->frames[i].pixbuf);
        }
        g_free (anim->frames);

        G_OBJECT_CLASS (gdk_pixbuf_avif_anim_parent_class)->finalize (object);
}

static gboolean
gdk_pixbuf_avif_anim_is_static_image (GdkPixbufAnimation *animation)
{
        return ((GdkPixbufAvifAnim *) animation)->n_frames <= 1;
}

static GdkPixbuf *
gdk_pixbuf_avif_anim_get_static_image (GdkPixbufAnimation *animation)
{
        GdkPixbufAvifAnim *anim = (GdkPixbufAvifAnim *) animation;

        if (anim->n_frames < 1)
                return NULL;
        return anim->frames[0].pixbuf;
}

static void
gdk_pixbuf_avif_anim_get_size (GdkPixbufAnimation *animation,
                               int *width,
                               int *height)
{
        GdkPixbufAvifAnim *anim = (GdkPixbufAvifAnim *) animation;

        if (width)
                *width = anim->width;
        if (height)
                *height = anim->height;
}

/* repetitionCount is the number of extra plays. -1 is infinite. -2 means
 * the file did not say. n >= 0 means play the sequence n + 1 times.
 */
static unsigned int
avif_plays (int repetition_count)
{
        if (repetition_count == AVIF_REPETITION_COUNT_INFINITE)
                return 0;
        if (repetition_count < 0)
                return 1;
        return (unsigned int) repetition_count + 1u;
}

static void
avif_locate (GdkPixbufAvifAnim *anim, int position_ms, int *frame, gboolean *finished)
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
gdk_pixbuf_avif_anim_get_iter (GdkPixbufAnimation *animation,
                               const GTimeVal *start_time)
{
        GdkPixbufAvifAnimIter *iter;

        iter = g_object_new (gdk_pixbuf_avif_anim_iter_get_type (), NULL);
        iter->anim = (GdkPixbufAvifAnim *) animation;
        g_object_ref (iter->anim);
        iter->start_time = *start_time;
        iter->current_frame = 0;
        iter->finished = FALSE;
        return (GdkPixbufAnimationIter *) iter;
}
G_GNUC_END_IGNORE_DEPRECATIONS

static void
gdk_pixbuf_avif_anim_class_init (GdkPixbufAvifAnimClass *klass)
{
        GObjectClass *object_class = G_OBJECT_CLASS (klass);
        GdkPixbufAnimationClass *anim_class = GDK_PIXBUF_ANIMATION_CLASS (klass);

        object_class->finalize = gdk_pixbuf_avif_anim_finalize;
        anim_class->is_static_image = gdk_pixbuf_avif_anim_is_static_image;
        anim_class->get_static_image = gdk_pixbuf_avif_anim_get_static_image;
        anim_class->get_size = gdk_pixbuf_avif_anim_get_size;
        anim_class->get_iter = gdk_pixbuf_avif_anim_get_iter;
}

static void
gdk_pixbuf_avif_anim_init (GdkPixbufAvifAnim *anim)
{
}

static void
gdk_pixbuf_avif_anim_iter_finalize (GObject *object)
{
        GdkPixbufAvifAnimIter *iter = (GdkPixbufAvifAnimIter *) object;

        g_clear_object (&iter->anim);
        G_OBJECT_CLASS (gdk_pixbuf_avif_anim_iter_parent_class)->finalize (object);
}

static int
gdk_pixbuf_avif_anim_iter_get_delay_time (GdkPixbufAnimationIter *iter)
{
        GdkPixbufAvifAnimIter *avif_iter = (GdkPixbufAvifAnimIter *) iter;
        GdkPixbufAvifAnim *anim = avif_iter->anim;

        if (anim->n_frames <= 1 || avif_iter->finished)
                return -1;
        return anim->frames[avif_iter->current_frame].delay_ms;
}

static GdkPixbuf *
gdk_pixbuf_avif_anim_iter_get_pixbuf (GdkPixbufAnimationIter *iter)
{
        GdkPixbufAvifAnimIter *avif_iter = (GdkPixbufAvifAnimIter *) iter;

        return avif_iter->anim->frames[avif_iter->current_frame].pixbuf;
}

static gboolean
gdk_pixbuf_avif_anim_iter_on_currently_loading_frame (GdkPixbufAnimationIter *iter)
{
        (void) iter;
        return FALSE;
}

G_GNUC_BEGIN_IGNORE_DEPRECATIONS
static int
avif_time_offset_ms (const GTimeVal *start, const GTimeVal *now)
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
gdk_pixbuf_avif_anim_iter_advance (GdkPixbufAnimationIter *iter,
                                   const GTimeVal *current_time)
{
        GdkPixbufAvifAnimIter *avif_iter = (GdkPixbufAvifAnimIter *) iter;
        int position;
        int frame;
        gboolean finished;
        gboolean was_finished;

        position = avif_time_offset_ms (&avif_iter->start_time, current_time);
        avif_locate (avif_iter->anim, position, &frame, &finished);
        was_finished = avif_iter->finished;
        avif_iter->finished = finished;
        if (frame == avif_iter->current_frame && finished == was_finished)
                return FALSE;
        avif_iter->current_frame = frame;
        return TRUE;
}
G_GNUC_END_IGNORE_DEPRECATIONS

static void
gdk_pixbuf_avif_anim_iter_class_init (GdkPixbufAvifAnimIterClass *klass)
{
        GObjectClass *object_class = G_OBJECT_CLASS (klass);
        GdkPixbufAnimationIterClass *iter_class = GDK_PIXBUF_ANIMATION_ITER_CLASS (klass);

        object_class->finalize = gdk_pixbuf_avif_anim_iter_finalize;
        iter_class->get_delay_time = gdk_pixbuf_avif_anim_iter_get_delay_time;
        iter_class->get_pixbuf = gdk_pixbuf_avif_anim_iter_get_pixbuf;
        iter_class->on_currently_loading_frame = gdk_pixbuf_avif_anim_iter_on_currently_loading_frame;
        iter_class->advance = gdk_pixbuf_avif_anim_iter_advance;
}

static void
gdk_pixbuf_avif_anim_iter_init (GdkPixbufAvifAnimIter *iter)
{
        (void) iter;
}

static GdkPixbufAnimation *
avif_anim_new (AvifFrame *frames, int n_frames, int width, int height, unsigned int plays)
{
        GdkPixbufAvifAnim *anim;
        int i;
        int total = 0;

        anim = g_object_new (gdk_pixbuf_avif_anim_get_type (), NULL);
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

static int
duration_to_ms (double seconds)
{
        double ms;

        /* NaN and non-positive durations become a zero delay. */
        if (!(seconds > 0.0))
                return 0;
        if (seconds >= (double) G_MAXINT / 1000.0)
                return G_MAXINT;
        ms = seconds * 1000.0;
        if (ms >= (double) G_MAXINT)
                return G_MAXINT;
        return (int) (ms + 0.5);
}

static GdkPixbuf *
avif_image_to_pixbuf (avifImage *image, GError **error)
{
        avifRGBImage rgb;
        GdkPixbuf *pixbuf;
        avifResult result;

        if (image->width > G_MAXINT || image->height > G_MAXINT ||
            !gdk_pixbuf_check_decode_size ((int) image->width, (int) image->height, 4, error))
                return NULL;

        pixbuf = gdk_pixbuf_new (GDK_COLORSPACE_RGB, TRUE, 8,
                                 (int) image->width, (int) image->height);
        if (pixbuf == NULL) {
                g_set_error_literal (error, GDK_PIXBUF_ERROR,
                                     GDK_PIXBUF_ERROR_INSUFFICIENT_MEMORY,
                                     "Not enough memory for AVIF image");
                return NULL;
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
                g_object_unref (pixbuf);
                return NULL;
        }

        return pixbuf;
}

static gboolean
avif_decode (const guint8 *data,
             gsize len,
             gboolean want_animation,
             GdkPixbuf **out_pixbuf,
             GdkPixbufAnimation **out_anim,
             GError **error)
{
        avifDecoder *decoder = NULL;
        AvifFrame *frames = NULL;
        avifResult result;
        int width = 0;
        int height = 0;
        int n = 0;
        int i;
        gboolean sequence = FALSE;
        gboolean ok = FALSE;

        *out_pixbuf = NULL;
        if (out_anim)
                *out_anim = NULL;

        if (len == 0 || len > AVIF_LOADER_MAX_INPUT) {
                g_set_error_literal (error, GDK_PIXBUF_ERROR,
                                     len == 0 ? GDK_PIXBUF_ERROR_CORRUPT_IMAGE
                                              : GDK_PIXBUF_ERROR_INSUFFICIENT_MEMORY,
                                     len == 0 ? "AVIF image is empty" : "AVIF input is too large");
                return FALSE;
        }

        decoder = avifDecoderCreate ();
        if (decoder == NULL) {
                g_set_error_literal (error, GDK_PIXBUF_ERROR,
                                     GDK_PIXBUF_ERROR_INSUFFICIENT_MEMORY,
                                     "Not enough memory for AVIF image");
                return FALSE;
        }

        result = avifDecoderSetIOMemory (decoder, data, len);
        if (result == AVIF_RESULT_OK)
                result = avifDecoderParse (decoder);
        if (result != AVIF_RESULT_OK) {
                g_set_error (error, GDK_PIXBUF_ERROR, GDK_PIXBUF_ERROR_CORRUPT_IMAGE,
                             "Could not read AVIF image: %s", avifResultToString (result));
                goto out;
        }

        /* Progressive layers are not frames. allowProgressive stays off, so
         * a progressive file reports one image. A sequence is the track.
         */
        sequence = decoder->imageSequenceTrackPresent && decoder->imageCount > 1;
        if (sequence && (decoder->imageCount < 1 || decoder->imageCount > AVIF_MAX_FRAMES)) {
                g_set_error_literal (error, GDK_PIXBUF_ERROR, GDK_PIXBUF_ERROR_CORRUPT_IMAGE,
                                     "AVIF frame count is invalid");
                goto out;
        }
        if (decoder->image == NULL ||
            decoder->image->width > G_MAXINT || decoder->image->height > G_MAXINT) {
                g_set_error_literal (error, GDK_PIXBUF_ERROR, GDK_PIXBUF_ERROR_CORRUPT_IMAGE,
                                     "AVIF image dimensions are invalid");
                goto out;
        }
        if (!gdk_pixbuf_check_decode_size ((int) decoder->image->width,
                                           (int) decoder->image->height, 4, error))
                goto out;

        width = (int) decoder->image->width;
        height = (int) decoder->image->height;
        n = (want_animation && sequence) ? decoder->imageCount : 1;
        if (n > 1) {
                gsize one = (gsize) width * (gsize) height * 4;

                if (one == 0 || (gsize) n > GDK_PIXBUF_MAX_DECODED_BYTES / one) {
                        g_set_error_literal (error, GDK_PIXBUF_ERROR,
                                             GDK_PIXBUF_ERROR_INSUFFICIENT_MEMORY,
                                             "AVIF animation is too large");
                        goto out;
                }
        }

        frames = g_try_new0 (AvifFrame, n);
        if (frames == NULL) {
                g_set_error_literal (error, GDK_PIXBUF_ERROR,
                                     GDK_PIXBUF_ERROR_INSUFFICIENT_MEMORY,
                                     "Not enough memory for AVIF image");
                goto out;
        }
        for (i = 0; i < n; i++) {
                result = avifDecoderNextImage (decoder);
                if (result != AVIF_RESULT_OK) {
                        g_set_error (error, GDK_PIXBUF_ERROR, GDK_PIXBUF_ERROR_CORRUPT_IMAGE,
                                     "Could not decode AVIF frame: %s", avifResultToString (result));
                        goto out;
                }
                if (decoder->image->width != (uint32_t) width ||
                    decoder->image->height != (uint32_t) height) {
                        g_set_error_literal (error, GDK_PIXBUF_ERROR, GDK_PIXBUF_ERROR_CORRUPT_IMAGE,
                                             "AVIF frame size changed");
                        goto out;
                }
                frames[i].pixbuf = avif_image_to_pixbuf (decoder->image, error);
                frames[i].delay_ms = duration_to_ms (decoder->imageTiming.duration);
                if (frames[i].pixbuf == NULL)
                        goto out;
        }

        *out_pixbuf = g_object_ref (frames[0].pixbuf);
        if (n > 1 && out_anim) {
                *out_anim = avif_anim_new (frames, n, width, height,
                                           avif_plays (decoder->repetitionCount));
                frames = NULL;
        }
        ok = TRUE;

out:
        if (frames) {
                for (i = 0; i < n; i++) {
                        if (frames[i].pixbuf)
                                g_object_unref (frames[i].pixbuf);
                }
                g_free (frames);
        }
        avifDecoderDestroy (decoder);
        return ok;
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
        GdkPixbufAnimation *anim = NULL;
        gboolean ok = FALSE;

        if (!context->failed &&
            avif_decode (context->data->data, context->data->len, TRUE,
                         &pixbuf, &anim, error) &&
            pixbuf != NULL) {
                if (context->size_func) {
                        gint width = gdk_pixbuf_get_width (pixbuf);
                        gint height = gdk_pixbuf_get_height (pixbuf);

                        /* The loader scales afterwards when the requested size
                         * differs. Frames stay at the sequence's canvas size.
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
        }

        g_clear_object (&pixbuf);
        g_clear_object (&anim);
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
        if (!avif_decode (buf->data, buf->len, FALSE, &pixbuf, NULL, error))
                pixbuf = NULL;
        g_byte_array_unref (buf);
        return pixbuf;
}

static GdkPixbufAnimation *
gdk_pixbuf__avif_image_load_animation (FILE *f, GError **error)
{
        GByteArray *buf = g_byte_array_new ();
        GdkPixbuf *pixbuf = NULL;
        GdkPixbufAnimation *anim = NULL;

        if (!read_capped (f, buf, error)) {
                g_byte_array_unref (buf);
                return NULL;
        }
        if (!avif_decode (buf->data, buf->len, TRUE, &pixbuf, &anim, error)) {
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
        if (!gdk_pixbuf_check_decode_size (width, height, has_alpha ? 4 : 3, error))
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
        module->load_animation = gdk_pixbuf__avif_image_load_animation;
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
