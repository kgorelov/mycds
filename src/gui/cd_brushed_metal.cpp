#include "cd_brushed_metal.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include <SDL3/SDL_video.h>
#include "imgui_impl_opengl3.h"

namespace mycds::gui {

namespace {

constexpr float kPi = 3.14159265358979323846f;

float Smoothstep(float t) {
    return t * t * (3.0f - 2.0f * t);
}

using PFNGLGENFRAMEBUFFERSPROC = void (APIENTRY *)(GLsizei n, GLuint *framebuffers);
using PFNGLBINDFRAMEBUFFERPROC = void (APIENTRY *)(GLenum target, GLuint framebuffer);
using PFNGLFRAMEBUFFERTEXTURE2DPROC = void (APIENTRY *)(GLenum target, GLenum attachment, GLenum textarget, GLuint texture, GLint level);
using PFNGLCHECKFRAMEBUFFERSTATUSPROC = GLenum (APIENTRY *)(GLenum target);
using PFNGLDELETEFRAMEBUFFERSPROC = void (APIENTRY *)(GLsizei n, const GLuint *framebuffers);

PFNGLGENFRAMEBUFFERSPROC glGenFramebuffers_fn = nullptr;
PFNGLBINDFRAMEBUFFERPROC glBindFramebuffer_fn = nullptr;
PFNGLFRAMEBUFFERTEXTURE2DPROC glFramebufferTexture2D_fn = nullptr;
PFNGLCHECKFRAMEBUFFERSTATUSPROC glCheckFramebufferStatus_fn = nullptr;
PFNGLDELETEFRAMEBUFFERSPROC glDeleteFramebuffers_fn = nullptr;

bool InitFboProcs() {
    if (glBindFramebuffer_fn != nullptr) {
        return true;
    }
    glGenFramebuffers_fn = reinterpret_cast<PFNGLGENFRAMEBUFFERSPROC>(SDL_GL_GetProcAddress("glGenFramebuffers"));
    glBindFramebuffer_fn = reinterpret_cast<PFNGLBINDFRAMEBUFFERPROC>(SDL_GL_GetProcAddress("glBindFramebuffer"));
    glFramebufferTexture2D_fn = reinterpret_cast<PFNGLFRAMEBUFFERTEXTURE2DPROC>(SDL_GL_GetProcAddress("glFramebufferTexture2D"));
    glCheckFramebufferStatus_fn = reinterpret_cast<PFNGLCHECKFRAMEBUFFERSTATUSPROC>(SDL_GL_GetProcAddress("glCheckFramebufferStatus"));
    glDeleteFramebuffers_fn = reinterpret_cast<PFNGLDELETEFRAMEBUFFERSPROC>(SDL_GL_GetProcAddress("glDeleteFramebuffers"));

    return (glGenFramebuffers_fn != nullptr &&
            glBindFramebuffer_fn != nullptr &&
            glFramebufferTexture2D_fn != nullptr &&
            glCheckFramebufferStatus_fn != nullptr &&
            glDeleteFramebuffers_fn != nullptr);
}

} // namespace

CdBrushedMetal::~CdBrushedMetal() {
    Shutdown();
}

std::vector<RgbaPixel> CdBrushedMetal::GeneratePixels(int width, int height, uint32_t seed) {
    SurfaceMaterialParams params;
    params.base_luminance = 40.0f;
    params.min_luminance = 10.0f;
    params.max_luminance = 95.0f;
    params.grain_contrast = 1.0f;
    params.tint_r = 0.96f;
    params.tint_g = 0.98f;
    params.tint_b = 1.04f;
    return GeneratePixels(width, height, params, seed);
}

std::vector<RgbaPixel> CdBrushedMetal::GeneratePixels(int width, int height,
                                                      const SurfaceMaterialParams& params,
                                                      uint32_t seed) {
    if (width <= 0 || height <= 0) {
        return {};
    }

    static std::vector<RgbaPixel> s_cached_default_pixels;
    static SurfaceMaterialParams s_cached_default_params{};
    static bool s_has_default_cached = false;

    if (width == kDefaultTileSizeWidth && height == kDefaultTileSizeHeight &&
        seed == 0x4D594344 && s_has_default_cached && s_cached_default_params == params) {
        return s_cached_default_pixels;
    }

    std::vector<RgbaPixel> pixels(width * height);

    uint32_t state = seed;
    auto lcg = [&state]() -> float {
        state = state * 1664525u + 1013904223u;
        return static_cast<float>(state) / 4294967296.0f;
    };

    const int half_y = (height + 1) / 2;
    const int half_x = (width + 1) / 2;

    // 1. Symmetric row baseline roughness (subtle row-to-row variation)
    std::vector<float> row_base(height);
    for (int y = 0; y < half_y; ++y) {
        const float val = (lcg() - 0.5f) * 8.0f;
        row_base[y] = val;
        row_base[height - 1 - y] = val;
    }

    // 2. Symmetric horizontal streak grids (fine multi-scale streaks without coarse macro blobs)
    constexpr int kK1 = 4;
    constexpr int kK2 = 8;
    constexpr int kK3 = 16;

    std::vector<float> g1(half_y * kK1);
    std::vector<float> g2(half_y * kK2);
    std::vector<float> g3(half_y * kK3);

    for (int y = 0; y < half_y; ++y) {
        for (int k = 0; k < kK1; ++k) {
            g1[y * kK1 + k] = (lcg() - 0.5f) * 8.0f;
        }
        for (int k = 0; k < kK2; ++k) {
            g2[y * kK2 + k] = (lcg() - 0.5f) * 6.0f;
        }
        for (int k = 0; k < kK3; ++k) {
            g3[y * kK3 + k] = (lcg() - 0.5f) * 4.0f;
        }
    }

    // 3. Symmetric micro-grain buffer (crisp horizontal hairline scratches)
    std::vector<float> micro_half(half_y * half_x);
    for (int y = 0; y < half_y; ++y) {
        std::vector<float> raw(half_x);
        for (int x = 0; x < half_x; ++x) {
            raw[x] = (lcg() - 0.5f) * 12.5f;
        }
        for (int x = 0; x < half_x; ++x) {
            const int prev_x = std::max(0, x - 1);
            const int next_x = std::min(half_x - 1, x + 1);
            micro_half[y * half_x + x] = 0.25f * raw[prev_x] + 0.50f * raw[x] + 0.25f * raw[next_x];
        }
    }

    // 4. Evaluate half-quadrant and mirror symmetrically to all 4 quadrants
    const float base_lum = params.base_luminance;
    const float min_lum = params.min_luminance;
    const float max_lum = params.max_luminance;
    const float grain_scale = params.grain_contrast;
    for (int y = 0; y < half_y; ++y) {
        const float r_b = row_base[y];
        const float* row_g1 = &g1[y * kK1];
        const float* row_g2 = &g2[y * kK2];
        const float* row_g3 = &g3[y * kK3];

        for (int x = 0; x < half_x; ++x) {
            auto sample_grid = [&](const float* g, int K) -> float {
                const float step = static_cast<float>(half_x) / static_cast<float>(K);
                const float pos = static_cast<float>(x) / step;
                const int k0 = std::clamp(static_cast<int>(pos), 0, K - 1);
                const int k1 = std::clamp(k0 + 1, 0, K - 1);
                const float t = pos - std::floor(pos);
                const float w = Smoothstep(t);
                return (1.0f - w) * g[k0] + w * g[k1];
            };

            const float s = sample_grid(row_g1, kK1) + sample_grid(row_g2, kK2) + sample_grid(row_g3, kK3);
            const float m = micro_half[y * half_x + x];
            float lum = base_lum + (r_b + s + m) * grain_scale;
            lum = std::clamp(lum, min_lum, max_lum);

            RgbaPixel px;
            px.r = static_cast<uint8_t>(std::clamp(lum * params.tint_r, 0.0f, 255.0f));
            px.g = static_cast<uint8_t>(std::clamp(lum * params.tint_g, 0.0f, 255.0f));
            px.b = static_cast<uint8_t>(std::clamp(lum * params.tint_b, 0.0f, 255.0f));
            px.a = 255;

            pixels[y * width + x] = px;
            pixels[y * width + (width - 1 - x)] = px;
            pixels[(height - 1 - y) * width + x] = px;
            pixels[(height - 1 - y) * width + (width - 1 - x)] = px;
        }
    }

    if (width == kDefaultTileSizeWidth && height == kDefaultTileSizeHeight && seed == 0x4D594344) {
        s_cached_default_pixels = pixels;
        s_cached_default_params = params;
        s_has_default_cached = true;
    }

    return pixels;
}

std::vector<RgbaPixel> CdBrushedMetal::GenerateButtonGrainPixels(int width, int height, uint32_t seed) {
    if (width <= 0 || height <= 0) {
        return {};
    }

    std::vector<RgbaPixel> pixels(width * height);
    for (int y = 0; y < height; ++y) {
        uint32_t n = static_cast<uint32_t>(y * 15731 + seed);
        n = (n << 13) ^ n;
        n = n * (n * n * 15731 + 789221) + 1376312589;
        const float row_n = static_cast<float>(n & 0x7FFFFFFF) / 2147483648.0f;

        uint8_t r = 0, g = 0, b = 0;
        int base_a = 0;

        if (row_n > 0.58f) {
            r = g = b = 255;
            base_a = static_cast<int>((row_n - 0.58f) / 0.42f * 42.0f);
        } else if (row_n < 0.42f) {
            r = g = b = 0;
            base_a = static_cast<int>((0.42f - row_n) / 0.42f * 38.0f);
        }

        for (int x = 0; x < width; ++x) {
            if (base_a == 0) {
                pixels[y * width + x] = {0, 0, 0, 0};
                continue;
            }
            uint32_t nx = (n * 33 + static_cast<uint32_t>(x)) * 1664525u + 1013904223u;
            const float x_n = 0.8f + (static_cast<float>(nx & 0xFFFF) / 65535.0f) * 0.4f;
            const int a = std::max(0, std::min(255, static_cast<int>(base_a * x_n)));
            pixels[y * width + x] = {r, g, b, static_cast<uint8_t>(a)};
        }
    }
    return pixels;
}

bool CdBrushedMetal::Initialize(int width, int height) {
    if (width <= 0 || height <= 0) {
        return false;
    }

    if (texture_id_ != 0) {
        Shutdown();
    }

    width_ = width;
    height_ = height;

    const std::vector<RgbaPixel> pixels = GeneratePixels(width_, height_, material_params_, 0x4D594344);
    if (pixels.empty()) {
        return false;
    }

    glGenTextures(1, &texture_id_);
    if (texture_id_ != 0) {
        glBindTexture(GL_TEXTURE_2D, texture_id_);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width_, height_, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        glBindTexture(GL_TEXTURE_2D, 0);
    }

    const std::vector<RgbaPixel> btn_pixels = GenerateButtonGrainPixels(64, 64);
    if (!btn_pixels.empty()) {
        glGenTextures(1, &button_texture_id_);
        if (button_texture_id_ != 0) {
            glBindTexture(GL_TEXTURE_2D, button_texture_id_);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 64, 64, 0, GL_RGBA, GL_UNSIGNED_BYTE, btn_pixels.data());
            glBindTexture(GL_TEXTURE_2D, 0);
        }
    }

    initialized_ = true;
    return true;
}

bool CdBrushedMetal::EnsureCapacity(int required_width, int required_height) {
    if (required_width <= 0 || required_height <= 0) {
        return false;
    }
    if (initialized_) {
        return true;
    }
    return Initialize(kDefaultTileSizeWidth, kDefaultTileSizeHeight);
}

void CdBrushedMetal::DestroyFbo() {
    if (fbo_id_ != 0) {
        if (glDeleteFramebuffers_fn != nullptr) {
            glDeleteFramebuffers_fn(1, &fbo_id_);
        }
        fbo_id_ = 0;
    }
    if (cached_texture_id_ != 0) {
        glDeleteTextures(1, &cached_texture_id_);
        cached_texture_id_ = 0;
    }
    cached_width_ = 0;
    cached_height_ = 0;
    cached_logical_width_ = 0;
    cached_logical_height_ = 0;
    cache_dirty_ = true;
}

void CdBrushedMetal::Shutdown() {
    DestroyFbo();
    if (texture_id_ != 0) {
        glDeleteTextures(1, &texture_id_);
        texture_id_ = 0;
    }
    if (button_texture_id_ != 0) {
        glDeleteTextures(1, &button_texture_id_);
        button_texture_id_ = 0;
    }
    initialized_ = false;
    width_ = 0;
    height_ = 0;
}

void CdBrushedMetal::InvalidateCache() {
    cache_dirty_ = true;
}

void CdBrushedMetal::SetMaterialParams(const SurfaceMaterialParams& params, const ImVec4& clear_color) {
    const bool same_params = (material_params_ == params);
    const bool same_clear =
        (clear_color_.x == clear_color.x &&
         clear_color_.y == clear_color.y &&
         clear_color_.z == clear_color.z &&
         clear_color_.w == clear_color.w);
    if (same_params && same_clear) {
        return;
    }
    material_params_ = params;
    clear_color_ = clear_color;
    cache_dirty_ = true;
    if (!same_params && initialized_ && texture_id_ != 0) {
        const std::vector<RgbaPixel> pixels = GeneratePixels(width_, height_, material_params_, 0x4D594344);
        if (!pixels.empty()) {
            glBindTexture(GL_TEXTURE_2D, texture_id_);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width_, height_, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
            glBindTexture(GL_TEXTURE_2D, 0);
        }
    }
}

ImTextureRef CdBrushedMetal::GetButtonTextureRef() const {
    return ImTextureRef(reinterpret_cast<void*>(static_cast<intptr_t>(button_texture_id_)));
}

ImTextureRef CdBrushedMetal::GetCachedTextureRef() const {
    return ImTextureRef(reinterpret_cast<void*>(static_cast<intptr_t>(cached_texture_id_)));
}

bool CdBrushedMetal::RebuildCache(int width, int height, const UiTheme& theme) {
    return RebuildCache(width, height, ImVec2(1.0f, 1.0f), theme);
}

bool CdBrushedMetal::RebuildCache(int logical_width, int logical_height,
                                  const ImVec2& fb_scale, const UiTheme& theme) {
    if (logical_width <= 0 || logical_height <= 0) {
        return false;
    }

    if (SDL_GL_GetCurrentContext() == nullptr || !InitFboProcs()) {
        return false;
    }

    if (ImGui::GetCurrentContext() == nullptr) {
        return false;
    }

    const float scale_x = (fb_scale.x > 0.0f) ? fb_scale.x : 1.0f;
    const float scale_y = (fb_scale.y > 0.0f) ? fb_scale.y : 1.0f;
    const int fb_w = std::max(1, static_cast<int>(std::lround(static_cast<float>(logical_width) * scale_x)));
    const int fb_h = std::max(1, static_cast<int>(std::lround(static_cast<float>(logical_height) * scale_y)));

    if (cached_width_ != fb_w || cached_height_ != fb_h || cached_texture_id_ == 0 || fbo_id_ == 0) {
        DestroyFbo();

        glGenTextures(1, &cached_texture_id_);
        if (cached_texture_id_ == 0) {
            return false;
        }

        glBindTexture(GL_TEXTURE_2D, cached_texture_id_);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, fb_w, fb_h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glBindTexture(GL_TEXTURE_2D, 0);

        glGenFramebuffers_fn(1, &fbo_id_);
        if (fbo_id_ == 0) {
            glDeleteTextures(1, &cached_texture_id_);
            cached_texture_id_ = 0;
            return false;
        }

        GLint prev_fbo = 0;
        glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prev_fbo);
        glBindFramebuffer_fn(GL_FRAMEBUFFER, fbo_id_);
        glFramebufferTexture2D_fn(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, cached_texture_id_, 0);

        const GLenum status = glCheckFramebufferStatus_fn(GL_FRAMEBUFFER);
        glBindFramebuffer_fn(GL_FRAMEBUFFER, prev_fbo);

        if (status != GL_FRAMEBUFFER_COMPLETE) {
            DestroyFbo();
            return false;
        }

        cached_width_ = fb_w;
        cached_height_ = fb_h;
    }

    cached_logical_width_ = logical_width;
    cached_logical_height_ = logical_height;

    const float lw = static_cast<float>(logical_width);
    const float lh = static_cast<float>(logical_height);

    // Build the draw list for the background faceplate in logical coordinates
    ImDrawList draw_list(ImGui::GetDrawListSharedData());
    draw_list._ResetForNewFrame();
    draw_list.PushClipRect(ImVec2(0.0f, 0.0f), ImVec2(lw, lh), false);
    ImGuiIO& io = ImGui::GetIO();
    if (io.Fonts && io.Fonts->IsBuilt()) {
        draw_list.PushTexture(io.Fonts->TexRef);
    }

    RenderBackgroundDirect(&draw_list, ImVec2(0.0f, 0.0f), ImVec2(lw, lh), theme);

    if (io.Fonts && io.Fonts->IsBuilt()) {
        draw_list.PopTexture();
    }
    draw_list.PopClipRect();

    ImDrawData draw_data;
    draw_data.Valid = true;
    draw_data.AddDrawList(&draw_list);
    draw_data.DisplayPos = ImVec2(0.0f, 0.0f);
    draw_data.DisplaySize = ImVec2(lw, lh);
    draw_data.FramebufferScale = ImVec2(scale_x, scale_y);

    // Save previous framebuffer and viewport state
    GLint prev_fbo = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prev_fbo);
    GLint prev_viewport[4];
    glGetIntegerv(GL_VIEWPORT, prev_viewport);

    const ImVec4 clear_col = theme.chassis.window_clear_color;
    glBindFramebuffer_fn(GL_FRAMEBUFFER, fbo_id_);
    glViewport(0, 0, fb_w, fb_h);
    glClearColor(clear_col.x, clear_col.y, clear_col.z, clear_col.w);
    glClear(GL_COLOR_BUFFER_BIT);

    ImGui_ImplOpenGL3_RenderDrawData(&draw_data);

    glBindFramebuffer_fn(GL_FRAMEBUFFER, prev_fbo);
    glViewport(prev_viewport[0], prev_viewport[1], prev_viewport[2], prev_viewport[3]);

    cache_dirty_ = false;
    return true;
}

ImTextureRef CdBrushedMetal::GetTextureRef() const {
    return ImTextureRef(reinterpret_cast<void*>(static_cast<intptr_t>(texture_id_)));
}

void CdBrushedMetal::RenderChassisBolt(ImDrawList* draw_list, const ImVec2& center,
                                       const UiTheme& theme, float radius) {
    if (!draw_list) {
        return;
    }

    const auto& ch = theme.chassis;

    // Outer recessed counterbore well
    draw_list->AddCircleFilled(center, radius + 2.0f, ch.bolt_well_fill);
    draw_list->AddCircle(center, radius + 2.0f, ch.bolt_well_ring, 24, 1.0f);

    // Milled outer bolt head
    draw_list->AddCircleFilled(center, radius, ch.bolt_head_fill);
    draw_list->AddCircle(center, radius, ch.bolt_head_outer_ring, 24, 1.2f);
    draw_list->AddCircle(center, radius - 1.2f, ch.bolt_head_inner_ring, 24, 1.0f);

    // Rim specular highlight (top-left) and shadow (bottom-right)
    draw_list->PathArcTo(center, radius - 0.5f, 3.4f, 5.2f, 12);
    draw_list->PathStroke(ch.bolt_specular_arc, 0, 1.2f);

    draw_list->PathArcTo(center, radius - 0.5f, 0.3f, 2.1f, 12);
    draw_list->PathStroke(ch.bolt_shadow_arc, 0, 1.2f);

    // Recessed hex socket with precalculated unit offsets
    const float r_hex = radius * 0.48f;
    static const ImVec2 kHexUnitOffsets[6] = {
        ImVec2(std::cos(0.0f * (kPi / 3.0f) + (kPi / 6.0f)), std::sin(0.0f * (kPi / 3.0f) + (kPi / 6.0f))),
        ImVec2(std::cos(1.0f * (kPi / 3.0f) + (kPi / 6.0f)), std::sin(1.0f * (kPi / 3.0f) + (kPi / 6.0f))),
        ImVec2(std::cos(2.0f * (kPi / 3.0f) + (kPi / 6.0f)), std::sin(2.0f * (kPi / 3.0f) + (kPi / 6.0f))),
        ImVec2(std::cos(3.0f * (kPi / 3.0f) + (kPi / 6.0f)), std::sin(3.0f * (kPi / 3.0f) + (kPi / 6.0f))),
        ImVec2(std::cos(4.0f * (kPi / 3.0f) + (kPi / 6.0f)), std::sin(4.0f * (kPi / 3.0f) + (kPi / 6.0f))),
        ImVec2(std::cos(5.0f * (kPi / 3.0f) + (kPi / 6.0f)), std::sin(5.0f * (kPi / 3.0f) + (kPi / 6.0f)))
    };

    ImVec2 hex_pts[6];
    for (int i = 0; i < 6; ++i) {
        hex_pts[i] = ImVec2(center.x + r_hex * kHexUnitOffsets[i].x, center.y + r_hex * kHexUnitOffsets[i].y);
    }
    draw_list->AddConvexPolyFilled(hex_pts, 6, ch.bolt_hex_fill);
    draw_list->AddPolyline(hex_pts, 6, ch.bolt_hex_outline, ImDrawFlags_Closed, 1.0f);
    draw_list->AddLine(hex_pts[0], hex_pts[1], ch.bolt_hex_highlight, 1.0f);
}

void CdBrushedMetal::RenderBackground(ImDrawList* draw_list, const ImVec2& screen_pos,
                                      const ImVec2& screen_size, const UiTheme& theme) {
    if (!draw_list) {
        return;
    }

    const int logical_w = static_cast<int>(screen_size.x);
    const int logical_h = static_cast<int>(screen_size.y);

    ImVec2 fb_scale(1.0f, 1.0f);
    if (ImGui::GetCurrentContext() != nullptr) {
        const ImVec2 io_scale = ImGui::GetIO().DisplayFramebufferScale;
        fb_scale.x = (io_scale.x > 0.0f) ? io_scale.x : 1.0f;
        fb_scale.y = (io_scale.y > 0.0f) ? io_scale.y : 1.0f;
    }
    const int target_fb_w = std::max(1, static_cast<int>(std::lround(static_cast<float>(logical_w) * fb_scale.x)));
    const int target_fb_h = std::max(1, static_cast<int>(std::lround(static_cast<float>(logical_h) * fb_scale.y)));

    if (cache_dirty_ || cached_texture_id_ == 0 ||
        cached_width_ != target_fb_w || cached_height_ != target_fb_h ||
        cached_logical_width_ != logical_w || cached_logical_height_ != logical_h) {
        RebuildCache(logical_w, logical_h, fb_scale, theme);
    }

    if (cached_texture_id_ != 0) {
        draw_list->AddImage(
            GetCachedTextureRef(),
            screen_pos,
            ImVec2(screen_pos.x + screen_size.x, screen_pos.y + screen_size.y),
            ImVec2(0.0f, 1.0f),
            ImVec2(1.0f, 0.0f)
        );
    } else {
        RenderBackgroundDirect(draw_list, screen_pos, screen_size, theme);
    }

    // 4 Corner heavy-duty faceplate bolts (classic Hi-Fi rack/chassis mount bolts)
    // Rendered directly to preserve crisp sub-pixel specular highlights and hex socket geometry
    constexpr float bolt_margin_x = 18.0f;
    constexpr float bolt_margin_y = 16.0f;
    const ImVec2 max_pos(screen_pos.x + screen_size.x, screen_pos.y + screen_size.y);
    RenderChassisBolt(draw_list, ImVec2(screen_pos.x + bolt_margin_x, screen_pos.y + bolt_margin_y), theme, 6.5f);
    RenderChassisBolt(draw_list, ImVec2(max_pos.x - bolt_margin_x, screen_pos.y + bolt_margin_y), theme, 6.5f);
    RenderChassisBolt(draw_list, ImVec2(screen_pos.x + bolt_margin_x, max_pos.y - bolt_margin_y), theme, 6.5f);
    RenderChassisBolt(draw_list, ImVec2(max_pos.x - bolt_margin_x, max_pos.y - bolt_margin_y), theme, 6.5f);
}

void CdBrushedMetal::RenderBackgroundDirect(ImDrawList* draw_list, const ImVec2& screen_pos,
                                            const ImVec2& screen_size, const UiTheme& theme) {
    if (!draw_list) {
        return;
    }

    const auto& ch = theme.chassis;
    const ImVec2 max_pos(screen_pos.x + screen_size.x, screen_pos.y + screen_size.y);

    if (texture_id_ != 0 && width_ > 0 && height_ > 0) {
        const float tile_w = static_cast<float>(width_);
        const float tile_h = static_cast<float>(height_);

        // Tile the small symmetric texture seamlessly across the window
        for (float y = screen_pos.y; y < max_pos.y; y += tile_h) {
            const float h = std::min(tile_h, max_pos.y - y);
            const float uv1_y = h / tile_h;

            for (float x = screen_pos.x; x < max_pos.x; x += tile_w) {
                const float w = std::min(tile_w, max_pos.x - x);
                const float uv1_x = w / tile_w;

                draw_list->AddImage(
                    GetTextureRef(),
                    ImVec2(x, y),
                    ImVec2(x + w, y + h),
                    ImVec2(0.0f, 0.0f),
                    ImVec2(uv1_x, uv1_y)
                );
            }
        }
    } else {
        draw_list->AddRectFilled(screen_pos, max_pos, ch.metal.fallback_fill);
    }

    // Overhead ambient light gradient across the faceplate
    draw_list->AddRectFilledMultiColor(
        screen_pos,
        max_pos,
        ch.metal.ambient_top,
        ch.metal.ambient_top,
        ch.metal.ambient_bottom,
        ch.metal.ambient_bottom
    );

    // Machined top chamfer highlight lines (precision-cut aluminum faceplate top edge)
    draw_list->AddLine(ImVec2(screen_pos.x, screen_pos.y),
                       ImVec2(max_pos.x, screen_pos.y),
                       ch.outer_chamfer.top, 1.2f);
    draw_list->AddLine(ImVec2(screen_pos.x, screen_pos.y + 1.2f),
                       ImVec2(max_pos.x, screen_pos.y + 1.2f),
                       ch.outer_chamfer_secondary, 1.0f);

    // Bottom chassis shadow / contact lines
    draw_list->AddLine(ImVec2(screen_pos.x, max_pos.y - 1.0f),
                       ImVec2(max_pos.x, max_pos.y - 1.0f),
                       ch.outer_chamfer.bottom, 1.0f);
    draw_list->AddLine(ImVec2(screen_pos.x, max_pos.y),
                       ImVec2(max_pos.x, max_pos.y),
                       ch.outer_bottom_contact, 1.0f);

    // Left and right edge subtle depth shading
    draw_list->AddLine(ImVec2(screen_pos.x, screen_pos.y),
                       ImVec2(screen_pos.x, max_pos.y),
                       ch.outer_chamfer.left, 1.0f);
    draw_list->AddLine(ImVec2(max_pos.x - 1.0f, screen_pos.y),
                       ImVec2(max_pos.x - 1.0f, max_pos.y),
                       ch.outer_chamfer.right, 1.0f);
}

void CdBrushedMetal::RenderPanelChassis(ImDrawList* draw_list, const ImVec2& min_pos,
                                        const ImVec2& max_pos, const UiTheme& theme, float rounding) {
    if (!draw_list) {
        return;
    }

    const auto& ch = theme.chassis;
    // The brushed metal background spans the entire window faceplate. The panel modules
    // sit seamlessly on this surface; a subtle recess tint and milled bezel create
    // authentic physical modular depth without redundant texture redraws or state changes.
    draw_list->AddRectFilled(min_pos, max_pos, ch.panel_recess_tint, rounding);

    // Outer precision-milled metallic bezel
    draw_list->AddRect(min_pos, max_pos, ch.panel_bezel, rounding, 0, 1.5f);

    // Chamfer highlight on top edge of panel
    draw_list->AddLine(ImVec2(min_pos.x + rounding, min_pos.y),
                       ImVec2(max_pos.x - rounding, min_pos.y),
                       ch.panel_top_highlight, 1.0f);
}

} // namespace mycds::gui
