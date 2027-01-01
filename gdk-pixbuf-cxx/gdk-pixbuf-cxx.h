/* Copyright (C) 2026 Randy Butler
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, see <http://www.gnu.org/licenses/>.
 */

#ifndef GDK_PIXBUF_CXX_H
#define GDK_PIXBUF_CXX_H

#include <gdk-pixbuf/gdk-pixbuf.h>

/* Thin holders around the C objects. Pixel buffers and loaders stay in
 * the C library. These classes only take and release references and
 * forward calls.
 */

#define GDK_PIXBUF_CXX_API __attribute__((visibility("default")))

namespace gdk {

class GDK_PIXBUF_CXX_API Pixbuf {
public:
  Pixbuf() noexcept;
  explicit Pixbuf(GdkPixbuf *pixbuf, bool add_ref = true) noexcept;
  Pixbuf(const Pixbuf &other);
  Pixbuf(Pixbuf &&other) noexcept;
  Pixbuf &operator=(const Pixbuf &other);
  Pixbuf &operator=(Pixbuf &&other) noexcept;
  ~Pixbuf();

  static Pixbuf create(GdkColorspace colorspace, bool has_alpha,
                        int bits_per_sample, int width, int height);
  static Pixbuf from_file(const char *filename, GError **error);
  static Pixbuf from_file_at_size(const char *filename, int width, int height,
                                  GError **error);

  bool save(const char *filename, const char *type, GError **error) const;
  Pixbuf copy() const;

  int width() const;
  int height() const;
  int n_channels() const;
  int bits_per_sample() const;
  int rowstride() const;
  bool has_alpha() const;
  const guint8 *read_pixels() const;
  guint8 *pixels() const;

  GdkPixbuf *get() const noexcept;
  explicit operator bool() const noexcept;

private:
  GdkPixbuf *pixbuf_;
};

class GDK_PIXBUF_CXX_API PixbufLoader {
public:
  PixbufLoader();
  explicit PixbufLoader(const char *mime_type, GError **error);
  PixbufLoader(const PixbufLoader &) = delete;
  PixbufLoader &operator=(const PixbufLoader &) = delete;
  PixbufLoader(PixbufLoader &&other) noexcept;
  PixbufLoader &operator=(PixbufLoader &&other) noexcept;
  ~PixbufLoader();

  bool write(const guint8 *buf, gsize count, GError **error);
  bool close(GError **error);
  Pixbuf pixbuf() const;

  GdkPixbufLoader *get() const noexcept;
  explicit operator bool() const noexcept;

private:
  GdkPixbufLoader *loader_;
};

} /* namespace gdk */

#endif
