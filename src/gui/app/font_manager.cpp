#include "gui/app/font_manager.h"

#include <cstddef>

#include "gui/embedded_fonts.h"

namespace mycds::gui {

void FontManager::load_embedded_fonts(ImGuiIO& io) {
    auto merge_roboto_fallback = [&]() {
        ImFontConfig merge_cfg;
        merge_cfg.MergeMode = true;
        io.Fonts->AddFontFromMemoryCompressedTTF(
            RobotoMedium_compressed_data,
            static_cast<int>(RobotoMedium_compressed_size),
            0.0f,
            &merge_cfg);
    };

    fonts_[0] = io.Fonts->AddFontDefaultVector();
    {
        ImFontConfig ext_cfg;
        ext_cfg.MergeMode = true;
        ext_cfg.PixelSnapH = true;
        ext_cfg.ExtraSizeScale *= 1.015f;
        io.Fonts->AddFontFromMemoryCompressedTTF(
            ProggyForeverExt_compressed_data,
            static_cast<int>(ProggyForeverExt_compressed_size),
            0.0f,
            &ext_cfg);
    }
    merge_roboto_fallback();
    fonts_[1] = io.Fonts->AddFontFromMemoryCompressedTTF(
        RobotoMedium_compressed_data,
        static_cast<int>(RobotoMedium_compressed_size),
        14.0f);
    fonts_[2] = io.Fonts->AddFontFromMemoryCompressedTTF(
        DroidSans_compressed_data,
        static_cast<int>(DroidSans_compressed_size),
        14.0f);
    fonts_[3] = io.Fonts->AddFontFromMemoryCompressedTTF(
        CousineRegular_compressed_data,
        static_cast<int>(CousineRegular_compressed_size),
        14.0f);
    merge_roboto_fallback();
    fonts_[4] = io.Fonts->AddFontFromMemoryCompressedTTF(
        KarlaRegular_compressed_data,
        static_cast<int>(KarlaRegular_compressed_size),
        15.0f);
    merge_roboto_fallback();
    fonts_[5] = io.Fonts->AddFontFromMemoryCompressedTTF(
        PixelOperator_compressed_data,
        static_cast<int>(PixelOperator_compressed_size),
        16.0f);
    merge_roboto_fallback();
}

void FontManager::apply_font(ImGuiIO& io, AppFont font) const {
    const std::size_t idx = static_cast<std::size_t>(font);
    if (idx < fonts_.size() && fonts_[idx] != nullptr) {
        io.FontDefault = fonts_[idx];
    } else {
        io.FontDefault = fonts_[0];
    }
}

void FontManager::apply_font_size(AppFontSize font_size) const {
    float scale = 1.0f;
    switch (font_size) {
        case AppFontSize::Small:
            scale = 0.85f;
            break;
        case AppFontSize::Normal:
            scale = 1.0f;
            break;
        case AppFontSize::Medium:
            scale = 1.15f;
            break;
        case AppFontSize::Large:
            scale = 1.30f;
            break;
        case AppFontSize::ExtraLarge:
            scale = 1.50f;
            break;
    }
    ImGui::GetStyle().FontScaleMain = scale;
}

} // namespace mycds::gui
