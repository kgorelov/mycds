#include "gui/artwork_texture_cache.h"

#include "library/image_codec.hpp"

#include <algorithm>
#include <fstream>
#include <vector>

#include <SDL3/SDL_opengl.h>
#include <SDL3/SDL_video.h>

namespace mycds::gui {

namespace {

std::vector<std::byte> read_file_bytes_safe(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in.is_open()) {
        return {};
    }
    const auto sz = in.tellg();
    if (sz <= 0) {
        return {};
    }
    in.seekg(0, std::ios::beg);
    std::vector<std::byte> out(static_cast<std::size_t>(sz));
    in.read(reinterpret_cast<char*>(out.data()), sz);
    if (!in.good()) {
        return {};
    }
    return out;
}

std::string ext_from_mime(std::string_view mime) {
    return mycds::library::mime_type_to_extension(mime);
}

unsigned int upload_rgba_texture(const mycds::library::DecodedImageRgba& img) {
    if (img.width == 0 || img.height == 0 || img.pixels.empty()) {
        return 0;
    }
    GLuint tex_id = 0;
    glGenTextures(1, &tex_id);
    if (tex_id == 0) {
        return 0;
    }
    glBindTexture(GL_TEXTURE_2D, tex_id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glTexImage2D(
        GL_TEXTURE_2D,
        0,
        GL_RGBA,
        static_cast<GLsizei>(img.width),
        static_cast<GLsizei>(img.height),
        0,
        GL_RGBA,
        GL_UNSIGNED_BYTE,
        img.pixels.data());
    glBindTexture(GL_TEXTURE_2D, 0);
    return static_cast<unsigned int>(tex_id);
}

void delete_gl_texture(unsigned int gl_tex_id) noexcept {
    if (gl_tex_id != 0 && SDL_GL_GetCurrentContext() != nullptr) {
        const GLuint id = static_cast<GLuint>(gl_tex_id);
        glDeleteTextures(1, &id);
    }
}

} // namespace

ArtworkTextureCache::~ArtworkTextureCache() {
    clear();
}

CachedTextureInfo ArtworkTextureCache::get_or_load(
    const mycds::library::ILibrary* library,
    const mycds::library::LibraryMetadataCache* disk_cache,
    std::string_view disc_uid,
    mycds::library::ArtworkRole role,
    std::uint32_t index,
    mycds::library::ArtworkVariant variant) {
    if (library == nullptr || disc_uid.empty() || !mycds::library::image_codec_available()) {
        return {};
    }
    if (SDL_GL_GetCurrentContext() == nullptr) {
        return {};
    }

    const std::string lib_id = library->getLibraryInfo().libraryId;
    TextureKey key{
        .libraryId = lib_id,
        .discUid = std::string(disc_uid),
        .role = role,
        .index = index,
        .variant = variant,
    };

    if (const auto it = entries_.find(key); it != entries_.end()) {
        if (it->second.negative_cached || it->second.gl_tex_id == 0) {
            return {};
        }
        return CachedTextureInfo{
            .texture_id = static_cast<ImTextureID>(static_cast<std::uintptr_t>(it->second.gl_tex_id)),
            .width = it->second.width,
            .height = it->second.height,
        };
    }

    std::vector<std::byte> encoded;
    // 1. Check local thumbnail cache first when available.
    if (disk_cache != nullptr) {
        if (const auto cached_path = disk_cache->findCachedThumbnail(disc_uid, role, index, variant)) {
            encoded = read_file_bytes_safe(*cached_path);
        }
    }

    // 2. Fall back to reading from ILibrary (and cache thumbnail locally if configured).
    if (encoded.empty()) {
        try {
            const auto payloads = library->readDiscImages(
                disc_uid,
                mycds::library::ArtworkQuery{
                    .role = role,
                    .index = index,
                    .variant = variant,
                    .maxCount = 1,
                });
            if (!payloads.empty() && !payloads.front().data.empty()) {
                encoded = payloads.front().data;
                if (disk_cache != nullptr) {
                    const std::string ext = (variant == mycds::library::ArtworkVariant::Original)
                        ? ext_from_mime(payloads.front().descriptor.mimeType)
                        : ".jpg";
                    (void)disk_cache->storeCachedThumbnail(disc_uid, role, index, variant, encoded, ext);
                }
            }
        } catch (...) {
            encoded.clear();
        }
    }

    if (encoded.empty()) {
        entries_[key] = Entry{.negative_cached = true};
        return {};
    }

    try {
        const auto decoded = mycds::library::decode_image_rgba(encoded);
        const unsigned int gl_id = upload_rgba_texture(decoded);
        if (gl_id == 0) {
            entries_[key] = Entry{.negative_cached = true};
            return {};
        }
        entries_[key] = Entry{
            .gl_tex_id = gl_id,
            .width = decoded.width,
            .height = decoded.height,
            .negative_cached = false,
        };
        return CachedTextureInfo{
            .texture_id = static_cast<ImTextureID>(static_cast<std::uintptr_t>(gl_id)),
            .width = decoded.width,
            .height = decoded.height,
        };
    } catch (...) {
        entries_[key] = Entry{.negative_cached = true};
        return {};
    }
}

CachedTextureInfo ArtworkTextureCache::get_or_load_bytes(
    std::string_view cache_key,
    std::span<const std::byte> encoded) {
    if (cache_key.empty() || encoded.empty() || !mycds::library::image_codec_available()) {
        return {};
    }
    if (SDL_GL_GetCurrentContext() == nullptr) {
        return {};
    }

    TextureKey key{
        .libraryId = "__bytes__",
        .discUid = std::string(cache_key),
        .role = mycds::library::ArtworkRole::FrontCover,
        .index = 0,
        .variant = mycds::library::ArtworkVariant::ThumbnailMedium,
    };

    if (const auto it = entries_.find(key); it != entries_.end()) {
        if (it->second.negative_cached || it->second.gl_tex_id == 0) {
            return {};
        }
        return CachedTextureInfo{
            .texture_id = static_cast<ImTextureID>(static_cast<std::uintptr_t>(it->second.gl_tex_id)),
            .width = it->second.width,
            .height = it->second.height,
        };
    }

    try {
        const auto decoded = mycds::library::decode_image_rgba(encoded);
        const unsigned int gl_id = upload_rgba_texture(decoded);
        if (gl_id == 0) {
            entries_[key] = Entry{.negative_cached = true};
            return {};
        }
        entries_[key] = Entry{
            .gl_tex_id = gl_id,
            .width = decoded.width,
            .height = decoded.height,
            .negative_cached = false,
        };
        return CachedTextureInfo{
            .texture_id = static_cast<ImTextureID>(static_cast<std::uintptr_t>(gl_id)),
            .width = decoded.width,
            .height = decoded.height,
        };
    } catch (...) {
        entries_[key] = Entry{.negative_cached = true};
        return {};
    }
}

void ArtworkTextureCache::invalidate_disc(std::string_view disc_uid) {
    for (auto it = entries_.begin(); it != entries_.end();) {
        if (it->first.discUid == disc_uid) {
            delete_gl_texture(it->second.gl_tex_id);
            it = entries_.erase(it);
        } else {
            ++it;
        }
    }
}

void ArtworkTextureCache::clear() {
    for (auto& [key, entry] : entries_) {
        (void)key;
        delete_gl_texture(entry.gl_tex_id);
    }
    entries_.clear();
}

void DrawCoverTextureFit(
    ImDrawList* draw_list,
    const CachedTextureInfo& tex,
    const ImVec2& box_min,
    const ImVec2& box_max,
    float rounding) {
    if (!draw_list || !tex.valid()) {
        return;
    }
    const float box_w = std::max(1.0f, box_max.x - box_min.x);
    const float box_h = std::max(1.0f, box_max.y - box_min.y);
    const float img_aspect = static_cast<float>(tex.width) / static_cast<float>(tex.height);
    const float box_aspect = box_w / box_h;

    ImVec2 draw_min = box_min;
    ImVec2 draw_max = box_max;
    if (img_aspect > box_aspect) {
        const float draw_h = box_w / img_aspect;
        const float pad_y = (box_h - draw_h) * 0.5f;
        draw_min.y += pad_y;
        draw_max.y -= pad_y;
    } else if (img_aspect < box_aspect) {
        const float draw_w = box_h * img_aspect;
        const float pad_x = (box_w - draw_w) * 0.5f;
        draw_min.x += pad_x;
        draw_max.x -= pad_x;
    }

    draw_list->AddImageRounded(
        tex.texture_id,
        draw_min,
        draw_max,
        ImVec2(0.0f, 0.0f),
        ImVec2(1.0f, 1.0f),
        IM_COL32(255, 255, 255, 255),
        rounding);
}

} // namespace mycds::gui
