#pragma once

#include "library/library_types.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace mycds::library {

struct ImageDimensions {
    std::uint32_t width{0};
    std::uint32_t height{0};
};

struct DecodedImageRgba {
    std::uint32_t width{0};
    std::uint32_t height{0};
    std::vector<std::uint8_t> pixels{}; // Tightly packed RGBA8 (width * height * 4)
};

/// Returns true if gdk-pixbuf image decoding/resizing is enabled in this build.
[[nodiscard]] bool image_codec_available() noexcept;

/// Validates and decodes an encoded image payload (JPEG/PNG/WebP/etc.) to RGBA8.
/// Throws LibraryError(InvalidArgument) on invalid/unsupported image data.
[[nodiscard]] DecodedImageRgba decode_image_rgba(std::span<const std::byte> encoded_bytes);

/// Validates an encoded image payload and extracts its pixel dimensions.
[[nodiscard]] ImageDimensions probe_image_dimensions(std::span<const std::byte> encoded_bytes);

/// Resizes an encoded image proportionally to fit within `max_dimension x max_dimension`
/// (never upscaling smaller images) and encodes the result as JPEG.
[[nodiscard]] std::vector<std::byte> generate_thumbnail_jpeg(
    std::span<const std::byte> encoded_bytes,
    std::uint32_t max_dimension,
    int quality = 88);

/// Maps MIME type (e.g. "image/png") to a canonical lowercase file extension (".png").
[[nodiscard]] std::string mime_type_to_extension(std::string_view mime_type);

/// Returns canonical original artwork filename inside a disc directory
/// (e.g. "cover.jpg", "back.jpg", "disc_art.jpg", "booklet_01.jpg").
[[nodiscard]] std::string artwork_original_filename(
    ArtworkRole role,
    std::uint32_t index,
    std::string_view extension = ".jpg");

/// Returns canonical thumbnail filename inside `<disc_dir>/.thumbs/`
/// (e.g. "cover_256.jpg", "cover_512.jpg", "booklet_01_256.jpg").
[[nodiscard]] std::string artwork_thumbnail_filename(
    ArtworkRole role,
    std::uint32_t index,
    ArtworkVariant variant);

} // namespace mycds::library
