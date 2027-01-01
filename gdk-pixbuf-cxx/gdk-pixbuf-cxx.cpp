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

#include "gdk-pixbuf-cxx.h"

namespace gdk {

Pixbuf::Pixbuf() noexcept : pixbuf_(nullptr) {}

Pixbuf::Pixbuf(GdkPixbuf *pixbuf, bool add_ref) noexcept : pixbuf_(pixbuf) {
  if (pixbuf_ != nullptr && add_ref)
    g_object_ref(pixbuf_);
}

Pixbuf::Pixbuf(const Pixbuf &other) : pixbuf_(other.pixbuf_) {
  if (pixbuf_ != nullptr)
    g_object_ref(pixbuf_);
}

Pixbuf::Pixbuf(Pixbuf &&other) noexcept : pixbuf_(other.pixbuf_) {
  other.pixbuf_ = nullptr;
}

Pixbuf &
Pixbuf::operator=(const Pixbuf &other) {
  if (this == &other)
    return *this;
  if (other.pixbuf_ != nullptr)
    g_object_ref(other.pixbuf_);
  if (pixbuf_ != nullptr)
    g_object_unref(pixbuf_);
  pixbuf_ = other.pixbuf_;
  return *this;
}

Pixbuf &
Pixbuf::operator=(Pixbuf &&other) noexcept {
  if (this == &other)
    return *this;
  if (pixbuf_ != nullptr)
    g_object_unref(pixbuf_);
  pixbuf_ = other.pixbuf_;
  other.pixbuf_ = nullptr;
  return *this;
}

Pixbuf::~Pixbuf() {
  if (pixbuf_ != nullptr)
    g_object_unref(pixbuf_);
}

Pixbuf
Pixbuf::create(GdkColorspace colorspace, bool has_alpha, int bits_per_sample,
               int width, int height) {
  return Pixbuf(gdk_pixbuf_new(colorspace, has_alpha ? TRUE : FALSE,
                               bits_per_sample, width, height),
                false);
}

Pixbuf
Pixbuf::from_file(const char *filename, GError **error) {
  return Pixbuf(gdk_pixbuf_new_from_file(filename, error), false);
}

Pixbuf
Pixbuf::from_file_at_size(const char *filename, int width, int height,
                          GError **error) {
  return Pixbuf(gdk_pixbuf_new_from_file_at_size(filename, width, height, error),
                false);
}

bool
Pixbuf::save(const char *filename, const char *type, GError **error) const {
  if (pixbuf_ == nullptr)
    return false;
  return gdk_pixbuf_savev(pixbuf_, filename, type, nullptr, nullptr, error) != FALSE;
}

Pixbuf
Pixbuf::copy() const {
  if (pixbuf_ == nullptr)
    return Pixbuf();
  return Pixbuf(gdk_pixbuf_copy(pixbuf_), false);
}

int
Pixbuf::width() const {
  return pixbuf_ != nullptr ? gdk_pixbuf_get_width(pixbuf_) : 0;
}

int
Pixbuf::height() const {
  return pixbuf_ != nullptr ? gdk_pixbuf_get_height(pixbuf_) : 0;
}

int
Pixbuf::n_channels() const {
  return pixbuf_ != nullptr ? gdk_pixbuf_get_n_channels(pixbuf_) : 0;
}

int
Pixbuf::bits_per_sample() const {
  return pixbuf_ != nullptr ? gdk_pixbuf_get_bits_per_sample(pixbuf_) : 0;
}

int
Pixbuf::rowstride() const {
  return pixbuf_ != nullptr ? gdk_pixbuf_get_rowstride(pixbuf_) : 0;
}

bool
Pixbuf::has_alpha() const {
  return pixbuf_ != nullptr && gdk_pixbuf_get_has_alpha(pixbuf_) != FALSE;
}

const guint8 *
Pixbuf::read_pixels() const {
  return pixbuf_ != nullptr ? gdk_pixbuf_read_pixels(pixbuf_) : nullptr;
}

guint8 *
Pixbuf::pixels() const {
  return pixbuf_ != nullptr ? gdk_pixbuf_get_pixels(pixbuf_) : nullptr;
}

GdkPixbuf *
Pixbuf::get() const noexcept {
  return pixbuf_;
}

Pixbuf::operator bool() const noexcept {
  return pixbuf_ != nullptr;
}

PixbufLoader::PixbufLoader() : loader_(gdk_pixbuf_loader_new()) {}

PixbufLoader::PixbufLoader(const char *mime_type, GError **error)
    : loader_(gdk_pixbuf_loader_new_with_mime_type(mime_type, error)) {}

PixbufLoader::PixbufLoader(PixbufLoader &&other) noexcept
    : loader_(other.loader_) {
  other.loader_ = nullptr;
}

PixbufLoader &
PixbufLoader::operator=(PixbufLoader &&other) noexcept {
  if (this == &other)
    return *this;
  if (loader_ != nullptr)
    g_object_unref(loader_);
  loader_ = other.loader_;
  other.loader_ = nullptr;
  return *this;
}

PixbufLoader::~PixbufLoader() {
  if (loader_ != nullptr)
    g_object_unref(loader_);
}

bool
PixbufLoader::write(const guint8 *buf, gsize count, GError **error) {
  if (loader_ == nullptr)
    return false;
  return gdk_pixbuf_loader_write(loader_, buf, count, error) != FALSE;
}

bool
PixbufLoader::close(GError **error) {
  if (loader_ == nullptr)
    return false;
  return gdk_pixbuf_loader_close(loader_, error) != FALSE;
}

Pixbuf
PixbufLoader::pixbuf() const {
  if (loader_ == nullptr)
    return Pixbuf();
  GdkPixbuf *raw = gdk_pixbuf_loader_get_pixbuf(loader_);
  if (raw == nullptr)
    return Pixbuf();
  return Pixbuf(static_cast<GdkPixbuf *>(g_object_ref(raw)), false);
}

GdkPixbufLoader *
PixbufLoader::get() const noexcept {
  return loader_;
}

PixbufLoader::operator bool() const noexcept {
  return loader_ != nullptr;
}

} /* namespace gdk */
