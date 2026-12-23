#include "library/image_codec.hpp"

#include "library/library_error.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>

#ifdef MYCDS_HAVE_GDK_PIXBUF
#include <gdk-pixbuf/gdk-pixbuf.h>
#endif

namespace mycds::library {

namespace {

std::string to_lower_ascii(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (const unsigned char c : sv) {
        out.push_back(static_cast<char>(std::tolower(c)));
    }
    return out;
}

std::string format_index_suffix(std::uint32_t index) {
    char buf[16]{};
    std::snprintf(buf, sizeof(buf), "_%02u", static_cast<unsigned int>(index + 1U));
    return std::string(buf);
}

#ifdef MYCDS_HAVE_GDK_PIXBUF

GdkPixbuf* load_pixbuf_from_bytes(std::span<const std::byte> encoded_bytes) {
    if (encoded_bytes.empty()) {
        throw LibraryError(LibraryErrorKind::InvalidArgument, "Image payload is empty");
    }

    GError* error = nullptr;
    GdkPixbufLoader* loader = gdk_pixbuf_loader_new();
    if (!loader) {
        throw LibraryError(LibraryErrorKind::IoError, "Failed to allocate GdkPixbufLoader");
    }

    const gboolean ok_write = gdk_pixbuf_loader_write(
        loader,
        reinterpret_cast<const guchar*>(encoded_bytes.data()),
        encoded_bytes.size(),
        &error);
    if (!ok_write) {
        std::string msg = "Failed to decode image payload: ";
        msg += (error ? error->message : "invalid image data");
        if (error) g_error_free(error);
        gdk_pixbuf_loader_close(loader, nullptr);
        g_object_unref(loader);
        throw LibraryError(LibraryErrorKind::InvalidArgument, msg);
    }

    if (!gdk_pixbuf_loader_close(loader, &error)) {
        std::string msg = "Failed to finalize image decode: ";
        msg += (error ? error->message : "truncated image data");
        if (error) g_error_free(error);
        g_object_unref(loader);
        throw LibraryError(LibraryErrorKind::InvalidArgument, msg);
    }

    GdkPixbuf* pixbuf = gdk_pixbuf_loader_get_pixbuf(loader);
    if (!pixbuf) {
        g_object_unref(loader);
        throw LibraryError(LibraryErrorKind::InvalidArgument, "Image payload produced no pixels");
    }
    g_object_ref(pixbuf);
    g_object_unref(loader);
    return pixbuf;
}

#endif

} // namespace

bool image_codec_available() noexcept {
#ifdef MYCDS_HAVE_GDK_PIXBUF
    return true;
#else
    return false;
#endif
}

DecodedImageRgba decode_image_rgba(std::span<const std::byte> encoded_bytes) {
#ifdef MYCDS_HAVE_GDK_PIXBUF
    GdkPixbuf* raw = load_pixbuf_from_bytes(encoded_bytes);
    GdkPixbuf* rgba_pb = gdk_pixbuf_get_has_alpha(raw)
        ? static_cast<GdkPixbuf*>(g_object_ref(raw))
        : gdk_pixbuf_add_alpha(raw, FALSE, 0, 0, 0);
    g_object_unref(raw);

    if (!rgba_pb) {
        throw LibraryError(LibraryErrorKind::InvalidArgument, "Failed to convert image to RGBA");
    }

    const int w = gdk_pixbuf_get_width(rgba_pb);
    const int h = gdk_pixbuf_get_height(rgba_pb);
    const int stride = gdk_pixbuf_get_rowstride(rgba_pb);
    const guchar* src = gdk_pixbuf_get_pixels(rgba_pb);
    if (w <= 0 || h <= 0 || !src) {
        g_object_unref(rgba_pb);
        throw LibraryError(LibraryErrorKind::InvalidArgument, "Decoded image has invalid dimensions");
    }

    DecodedImageRgba out{};
    out.width = static_cast<std::uint32_t>(w);
    out.height = static_cast<std::uint32_t>(h);
    const std::size_t row_bytes = static_cast<std::size_t>(w) * 4U;
    out.pixels.resize(row_bytes * static_cast<std::size_t>(h));
    for (int y = 0; y < h; ++y) {
        std::memcpy(
            out.pixels.data() + static_cast<std::size_t>(y) * row_bytes,
            src + static_cast<std::size_t>(y) * static_cast<std::size_t>(stride),
            row_bytes);
    }

    g_object_unref(rgba_pb);
    return out;
#else
    (void)encoded_bytes;
    throw LibraryError(
        LibraryErrorKind::InvalidArgument,
        "Image decoding requires gdk-pixbuf-2.0 at build time");
#endif
}

ImageDimensions probe_image_dimensions(std::span<const std::byte> encoded_bytes) {
#ifdef MYCDS_HAVE_GDK_PIXBUF
    GdkPixbuf* pb = load_pixbuf_from_bytes(encoded_bytes);
    const ImageDimensions dims{
        .width = static_cast<std::uint32_t>(std::max(0, gdk_pixbuf_get_width(pb))),
        .height = static_cast<std::uint32_t>(std::max(0, gdk_pixbuf_get_height(pb))),
    };
    g_object_unref(pb);
    return dims;
#else
    (void)encoded_bytes;
    throw LibraryError(
        LibraryErrorKind::InvalidArgument,
        "Image dimension probing requires gdk-pixbuf-2.0 at build time");
#endif
}

std::vector<std::byte> generate_thumbnail_jpeg(
    std::span<const std::byte> encoded_bytes,
    std::uint32_t max_dimension,
    int quality) {
#ifdef MYCDS_HAVE_GDK_PIXBUF
    if (max_dimension == 0) {
        throw LibraryError(LibraryErrorKind::InvalidArgument, "Thumbnail max_dimension must be > 0");
    }
    const int clamped_quality = std::clamp(quality, 1, 100);

    GdkPixbuf* src = load_pixbuf_from_bytes(encoded_bytes);
    const int w = gdk_pixbuf_get_width(src);
    const int h = gdk_pixbuf_get_height(src);
    if (w <= 0 || h <= 0) {
        g_object_unref(src);
        throw LibraryError(LibraryErrorKind::InvalidArgument, "Source image has invalid dimensions");
    }

    int target_w = w;
    int target_h = h;
    const int max_dim = static_cast<int>(max_dimension);
    if (w > max_dim || h > max_dim) {
        if (w >= h) {
            target_w = max_dim;
            target_h = std::max(1, static_cast<int>((static_cast<double>(h) * max_dim) / w + 0.5));
        } else {
            target_h = max_dim;
            target_w = std::max(1, static_cast<int>((static_cast<double>(w) * max_dim) / h + 0.5));
        }
    }

    GdkPixbuf* scaled = (target_w == w && target_h == h)
        ? static_cast<GdkPixbuf*>(g_object_ref(src))
        : gdk_pixbuf_scale_simple(src, target_w, target_h, GDK_INTERP_BILINEAR);
    g_object_unref(src);
    if (!scaled) {
        throw LibraryError(LibraryErrorKind::IoError, "Failed to scale image thumbnail");
    }

    // JPEG does not support an alpha channel; composite onto neutral dark background if needed.
    GdkPixbuf* rgb_pb = scaled;
    if (gdk_pixbuf_get_has_alpha(scaled)) {
        rgb_pb = gdk_pixbuf_composite_color_simple(
            scaled,
            target_w,
            target_h,
            GDK_INTERP_BILINEAR,
            255,
            16,
            0x00181818U,
            0x00181818U);
        g_object_unref(scaled);
        if (!rgb_pb) {
            throw LibraryError(LibraryErrorKind::IoError, "Failed to strip alpha for JPEG thumbnail");
        }
    }

    gchar* buffer = nullptr;
    gsize buffer_size = 0;
    GError* error = nullptr;
    const std::string q_str = std::to_string(clamped_quality);
    const gboolean saved = gdk_pixbuf_save_to_buffer(
        rgb_pb,
        &buffer,
        &buffer_size,
        "jpeg",
        &error,
        "quality",
        q_str.c_str(),
        nullptr);
    g_object_unref(rgb_pb);

    if (!saved || !buffer) {
        std::string msg = "Failed to encode JPEG thumbnail: ";
        msg += (error ? error->message : "unknown error");
        if (error) g_error_free(error);
        if (buffer) g_free(buffer);
        throw LibraryError(LibraryErrorKind::IoError, msg);
    }

    std::vector<std::byte> out(buffer_size);
    std::memcpy(out.data(), buffer, buffer_size);
    g_free(buffer);
    return out;
#else
    (void)encoded_bytes;
    (void)max_dimension;
    (void)quality;
    throw LibraryError(
        LibraryErrorKind::InvalidArgument,
        "Thumbnail generation requires gdk-pixbuf-2.0 at build time");
#endif
}

std::string mime_type_to_extension(std::string_view mime_type) {
    const std::string lower = to_lower_ascii(mime_type);
    if (lower == "image/png" || lower == "png") return ".png";
    if (lower == "image/webp" || lower == "webp") return ".webp";
    if (lower == "image/gif" || lower == "gif") return ".gif";
    return ".jpg";
}

std::string artwork_original_filename(
    ArtworkRole role,
    std::uint32_t index,
    std::string_view extension) {
    const std::string ext = extension.empty()
        ? ".jpg"
        : (extension.front() == '.' ? std::string(extension) : "." + std::string(extension));

    switch (role) {
        case ArtworkRole::FrontCover:
            return (index == 0 ? "cover" : ("cover" + format_index_suffix(index))) + ext;
        case ArtworkRole::BackInlay:
            return (index == 0 ? "back" : ("back" + format_index_suffix(index))) + ext;
        case ArtworkRole::DiscArt:
            return (index == 0 ? "disc_art" : ("disc_art" + format_index_suffix(index))) + ext;
        case ArtworkRole::Booklet:
            return "booklet" + format_index_suffix(index) + ext;
        case ArtworkRole::Matrix:
            return "matrix" + format_index_suffix(index) + ext;
        case ArtworkRole::Other:
            return "other" + format_index_suffix(index) + ext;
    }
    return "other" + format_index_suffix(index) + ext;
}

std::string artwork_thumbnail_filename(
    ArtworkRole role,
    std::uint32_t index,
    ArtworkVariant variant) {
    const char* size_suffix = (variant == ArtworkVariant::ThumbnailSmall) ? "_256" : "_512";
    const std::string stem = std::filesystem::path(artwork_original_filename(role, index, ".jpg")).stem().string();
    return stem + size_suffix + ".jpg";
}

} // namespace mycds::library
