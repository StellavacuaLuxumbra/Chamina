// ---------------------------------------------------------------------------
// studio_theme.h — Chamina Studio look: fonts + ImGui style.
//
// Dark, blue-grey "render suite" theme: deep panels, one electric accent,
// rounded corners, thin scrollbars, CJK-ready type stack (Segoe UI + 微软雅黑
// + Segoe UI Symbol). All sizes scale with the monitor DPI.
// ---------------------------------------------------------------------------
#pragma once

#include "imgui.h"

namespace studio {

// ImGui 1.93 drawlist primitives take ImU32 colours only.
inline ImU32 u32(ImVec4 c) { return ImGui::ColorConvertFloat4ToU32(c); }

// Palette (ImVec4)
namespace col {
inline constexpr ImVec4 bg{0.051f, 0.059f, 0.082f, 1.0f};       // deepest
inline constexpr ImVec4 panel{0.078f, 0.090f, 0.122f, 1.0f};    // side panels
inline constexpr ImVec4 panel2{0.100f, 0.114f, 0.150f, 1.0f};   // nested cards
inline constexpr ImVec4 panel3{0.130f, 0.148f, 0.190f, 1.0f};   // hover fill
inline constexpr ImVec4 border{0.160f, 0.185f, 0.235f, 1.0f};
inline constexpr ImVec4 border_hi{0.250f, 0.290f, 0.360f, 1.0f};
inline constexpr ImVec4 text{0.850f, 0.880f, 0.930f, 1.0f};
inline constexpr ImVec4 dim{0.560f, 0.600f, 0.680f, 1.0f};
inline constexpr ImVec4 faint{0.360f, 0.400f, 0.470f, 1.0f};
inline constexpr ImVec4 accent{0.310f, 0.610f, 1.000f, 1.0f};   // electric blue
inline constexpr ImVec4 accent_dim{0.190f, 0.360f, 0.620f, 1.0f};
inline constexpr ImVec4 violet{0.560f, 0.450f, 1.000f, 1.0f};   // secondary accent
inline constexpr ImVec4 cyan{0.310f, 0.900f, 0.860f, 1.0f};
inline constexpr ImVec4 green{0.240f, 0.840f, 0.530f, 1.0f};
inline constexpr ImVec4 amber{1.000f, 0.700f, 0.330f, 1.0f};
inline constexpr ImVec4 red{1.000f, 0.370f, 0.430f, 1.0f};
} // namespace col

// Loads the font stack and returns the bold font for headers.
// dpi_scale = GetDpiForWindow / 96.
ImFont* setup_fonts(float dpi_scale, float size_px);

// Applies the whole ImGui style. Call once after context creation.
void apply_theme(float dpi_scale);

// Small helpers used across panels.
ImVec4 with_alpha(ImVec4 c, float a);
void begin_accent_separator(const char* label); // section header line

} // namespace studio
