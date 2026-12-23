#pragma once

#include <cstdint>

#include "cd_display_model.h"
#include "imgui.h"

namespace mycds::gui {

/// Renders a standalone CD cover & album summary block underneath the main controls
/// when there is sufficient vertical space in the left column.
void RenderCdCoverWidget(CdDisplayModel& model, const ImVec2& size = ImVec2(680.0f, 180.0f),
                         ImTextureID cover_texture = 0,
                         std::uint32_t tex_width = 0,
                         std::uint32_t tex_height = 0);

} // namespace mycds::gui
