/* -*- Mode: C; tab-width: 8; indent-tabs-mode: nil; c-basic-offset: 2 -*- */
/* GdkPixbuf library - SVG image loader
 *
 * Copyright (C) 2002 Matthias Clasen
 * Copyright (C) 2002-2004 Dom Lachowicz
 * Copyright (C) 2026 Randy Butler
 *
 * Authors: Matthias Clasen <maclas@gmx.de>
 *          Dom Lachowicz <cinamod@hotmail.com>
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
 * Adapted from oss-fbs/librsvg gdk-pixbuf-loader/io-svg.c. Link the pure-C
 * librsvg (2.63 or newer). Do not link GNOME's Rust librsvg.
 * RSVG_HANDLE_FLAG_UNLIMITED is not set, so librsvg's default limits stay.
 */

#include "config.h"

#include <librsvg/rsvg.h>

#include "gdk-pixbuf/gdk-pixbuf.h"
#include "gdk-pixbuf/gdk-pixbuf-io.h"

typedef struct {
        RsvgHandle *handle;
        GdkPixbufModuleUpdatedFunc updated_func;
        GdkPixbufModulePreparedFunc prepared_func;
        GdkPixbufModuleSizeFunc size_func;
        gboolean first_write;
        gpointer user_data;
} SvgContext;

static void
svg_context_free (SvgContext *context)
{
        if (context == NULL)
                return;
        if (context->handle)
                g_object_unref (context->handle);
        g_free (context);
}

static gpointer
gdk_pixbuf__svg_image_begin_load (GdkPixbufModuleSizeFunc size_func,
                                  GdkPixbufModulePreparedFunc prepared_func,
                                  GdkPixbufModuleUpdatedFunc updated_func,
                                  gpointer user_data,
                                  GError **error)
{
        SvgContext *context = g_new0 (SvgContext, 1);

        context->first_write = TRUE;
        context->size_func = size_func;
        context->prepared_func = prepared_func;
        context->updated_func = updated_func;
        context->user_data = user_data;
        (void) error;
        return context;
}

static gboolean
gdk_pixbuf__svg_image_load_increment (gpointer data,
                                      const guchar *buf,
                                      guint size,
                                      GError **error)
{
        SvgContext *context = data;

        if (context->first_write) {
                context->first_write = FALSE;
                context->handle = rsvg_handle_new ();
                if (context->handle == NULL) {
                        g_set_error_literal (error, GDK_PIXBUF_ERROR, GDK_PIXBUF_ERROR_FAILED,
                                             "Could not create SVG handle");
                        return FALSE;
                }
                if (context->size_func)
                        rsvg_handle_set_size_callback (context->handle,
                                                       context->size_func,
                                                       context->user_data,
                                                       NULL);
        }

        if (context->handle == NULL) {
                g_set_error_literal (error, GDK_PIXBUF_ERROR, GDK_PIXBUF_ERROR_FAILED,
                                     "Could not create SVG handle");
                return FALSE;
        }

        if (!rsvg_handle_write (context->handle, buf, size, error)) {
                if (error && *error == NULL)
                        g_set_error_literal (error, GDK_PIXBUF_ERROR, GDK_PIXBUF_ERROR_CORRUPT_IMAGE,
                                             "Could not read SVG");
                return FALSE;
        }
        return TRUE;
}

static gboolean
gdk_pixbuf__svg_image_stop_load (gpointer data, GError **error)
{
        SvgContext *context = data;
        GdkPixbuf *pixbuf;
        gboolean ok = FALSE;

        if (context->handle == NULL) {
                g_set_error_literal (error, GDK_PIXBUF_ERROR, GDK_PIXBUF_ERROR_CORRUPT_IMAGE,
                                     "SVG image is empty");
                svg_context_free (context);
                return FALSE;
        }

        if (!rsvg_handle_close (context->handle, error)) {
                svg_context_free (context);
                return FALSE;
        }

        {
                gdouble intrinsic_w = 0;
                gdouble intrinsic_h = 0;

                if (rsvg_handle_get_intrinsic_size_in_pixels (context->handle,
                                                             &intrinsic_w,
                                                             &intrinsic_h) &&
                    (intrinsic_w > G_MAXINT || intrinsic_h > G_MAXINT ||
                     !gdk_pixbuf_check_decode_size ((int) intrinsic_w,
                                                    (int) intrinsic_h,
                                                    4,
                                                    error))) {
                        svg_context_free (context);
                        return FALSE;
                }
        }

        pixbuf = rsvg_handle_get_pixbuf_and_error (context->handle, error);
        if (pixbuf != NULL &&
            !gdk_pixbuf_check_decode_size (gdk_pixbuf_get_width (pixbuf),
                                           gdk_pixbuf_get_height (pixbuf),
                                           gdk_pixbuf_get_n_channels (pixbuf),
                                           error)) {
                g_clear_object (&pixbuf);
        }
        if (pixbuf != NULL) {
                if (context->prepared_func)
                        context->prepared_func (pixbuf, NULL, context->user_data);
                if (context->updated_func)
                        context->updated_func (pixbuf, 0, 0,
                                               gdk_pixbuf_get_width (pixbuf),
                                               gdk_pixbuf_get_height (pixbuf),
                                               context->user_data);
                g_object_unref (pixbuf);
                ok = TRUE;
        }

        svg_context_free (context);
        return ok;
}

#ifndef INCLUDE_svg
#define MODULE_ENTRY(function) G_MODULE_EXPORT void function
#else
#define MODULE_ENTRY(function) void _gdk_pixbuf__svg_ ## function
#endif

MODULE_ENTRY (fill_vtable) (GdkPixbufModule *module)
{
        module->begin_load = gdk_pixbuf__svg_image_begin_load;
        module->stop_load = gdk_pixbuf__svg_image_stop_load;
        module->load_increment = gdk_pixbuf__svg_image_load_increment;
}

MODULE_ENTRY (fill_info) (GdkPixbufFormat *info)
{
        static const GdkPixbufModulePattern signature[] = {
                { " <svg", "*    ", 100 },
                { " <!DOCTYPE svg", "*             ", 100 },
                { NULL, NULL, 0 }
        };
        static const gchar *mime_types[] = {
                "image/svg+xml",
                "image/svg",
                "image/svg-xml",
                "image/vnd.adobe.svg+xml",
                "text/xml-svg",
                "image/svg+xml-compressed",
                NULL
        };
        static const gchar *extensions[] = {
                "svg",
                "svgz",
                "svg.gz",
                NULL
        };

        info->name = "svg";
        info->signature = (GdkPixbufModulePattern *) signature;
        info->description = "Scalable Vector Graphics";
        info->mime_types = (gchar **) mime_types;
        info->extensions = (gchar **) extensions;
        info->flags = GDK_PIXBUF_FORMAT_SCALABLE | GDK_PIXBUF_FORMAT_THREADSAFE;
        info->license = "LGPL";
}
