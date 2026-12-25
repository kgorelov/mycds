#pragma once

#include "imgui.h"
#include "library/library.hpp"
#include "library/library_metadata_cache.hpp"
#include "library/library_types.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <string_view>

namespace mycds::gui {

struct CachedTextureInfo {
    ImTextureID texture_id{0};
    std::uint32_t width{0};
    std::uint32_t height{0};

    [[nodiscard]] bool valid() const noexcept { return texture_id != 0 && width > 0 && height > 0; }
};

/// Owns OpenGL textures decoded from ILibrary artwork / LibraryMetadataCache thumbnails.
/// Safely no-ops in headless unit tests where no OpenGL context is current.
class ArtworkTextureCache {
public:
    ArtworkTextureCache() = default;
    ~ArtworkTextureCache();

    ArtworkTextureCache(const ArtworkTextureCache&) = delete;
    ArtworkTextureCache& operator=(const ArtworkTextureCache&) = delete;

    /// Returns a cached (or newly loaded & uploaded) OpenGL texture for the requested slot.
    /// Negative-caches missing or non-decodable artwork so placeholder discs never retry every frame.
    [[nodiscard]] CachedTextureInfo get_or_load(
        const mycds::library::ILibrary* library,
        const mycds::library::LibraryMetadataCache* disk_cache,
        std::string_view disc_uid,
        mycds::library::ArtworkRole role,
        std::uint32_t index,
        mycds::library::ArtworkVariant variant);

    /// Returns a cached (or newly uploaded) OpenGL texture decoded from raw image bytes.
    [[nodiscard]] CachedTextureInfo get_or_load_bytes(
        std::string_view cache_key,
        std::span<const std::byte> encoded);

    /// Invalidates all textures for a specific disc (e.g. after artwork update).
    void invalidate_disc(std::string_view disc_uid);

    /// Releases all OpenGL textures owned by this cache.
    void clear();

private:
    struct TextureKey {
        std::string libraryId{};
        std::string discUid{};
        mycds::library::ArtworkRole role{mycds::library::ArtworkRole::FrontCover};
        std::uint32_t index{0};
        mycds::library::ArtworkVariant variant{mycds::library::ArtworkVariant::ThumbnailSmall};

        auto operator<=>(const TextureKey&) const = default;
    };

    struct Entry {
        unsigned int gl_tex_id{0};
        std::uint32_t width{0};
        std::uint32_t height{0};
        bool negative_cached{false};
    };

    std::map<TextureKey, Entry> entries_{};
};

/// Renders `tex` centered with aspect-ratio preservation inside `[box_min, box_max]`.
void DrawCoverTextureFit(
    ImDrawList* draw_list,
    const CachedTextureInfo& tex,
    const ImVec2& box_min,
    const ImVec2& box_max,
    float rounding = 4.0f);

} // namespace mycds::gui
