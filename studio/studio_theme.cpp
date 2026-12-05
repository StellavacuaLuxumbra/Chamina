// ---------------------------------------------------------------------------
// studio_theme.cpp — fonts + ImGui style implementation.
// ---------------------------------------------------------------------------
#include "studio_theme.h"

#include <cstdio>

namespace studio {

ImVec4 with_alpha(ImVec4 c, float a) {
    c.w = a;
    return c;
}

ImFont* setup_fonts(float dpi_scale, float size_px) {
    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->Clear();
    const float sz = size_px * dpi_scale;

    // CJK + fullwidth + symbols coverage (merged after the latin face).
    static const ImWchar cjk_ranges[] = {
        0x0020, 0x00FF, // basic latin (fallback, segoe covers it anyway)
        0x2000, 0x206F, // punctuation
        0x3000, 0x303F, // CJK punct
        0x3040, 0x30FF, // kana
        0x4E00, 0x9FFF, // CJK unified ideographs
        0xFF00, 0xFFEF, // fullwidth forms
        0,
    };
    static const ImWchar sym_ranges[] = {
        0x2190, 0x2193, // arrows
        0x23E9, 0x23FA, // media symbols (⏩⏪⏭⏮⏯⏸⏹⏺ …)
        0x25B6, 0x25C0, // ▶ ◀
        0x2605, 0x2606, // ★ ☆
        0x2699, 0x2699, // gear
        0x2713, 0x2717, // ✓ ✗
        0,
    };

    auto exists = [](const char* p) {
        FILE* f = fopen(p, "rb");
        if (!f) return false;
        fclose(f);
        return true;
    };

    const char* segoe = "C:\\Windows\\Fonts\\segoeui.ttf";
    const char* msyh = exists("C:\\Windows\\Fonts\\msyh.ttc") ? "C:\\Windows\\Fonts\\msyh.ttc"
                                                             : "C:\\Windows\\Fonts\\simhei.ttf";
    const char* sym = exists("C:\\Windows\\Fonts\\seguisym.ttf") ? "C:\\Windows\\Fonts\\seguisym.ttf"
                                                                 : nullptr;

    ImFontConfig cfg;
    cfg.OversampleH = 2;
    cfg.OversampleV = 1;
    cfg.PixelSnapH = true;
    if (!exists(segoe) || !io.Fonts->AddFontFromFileTTF(segoe, sz, &cfg,
                                                        io.Fonts->GetGlyphRangesDefault()))
        io.Fonts->AddFontDefault();

    ImFontConfig cjk;
    cjk.OversampleH = 2;
    cjk.OversampleV = 1;
    cjk.MergeMode = true;
    cjk.PixelSnapH = true;
    io.Fonts->AddFontFromFileTTF(msyh, sz, &cjk, cjk_ranges);
    if (sym) io.Fonts->AddFontFromFileTTF(sym, sz, &cjk, sym_ranges);

    // Bold face for headers / toolbar.
    ImFont* bold = nullptr;
    const char* segoeb = "C:\\Windows\\Fonts\\segoeuib.ttf";
    const char* msyhbd = exists("C:\\Windows\\Fonts\\msyhbd.ttc") ? "C:\\Windows\\Fonts\\msyhbd.ttc"
                                                                  : nullptr;
    if (exists(segoeb)) {
        ImFontConfig bc;
        bc.OversampleH = 2;
        bc.OversampleV = 1;
        bc.PixelSnapH = true;
        bold = io.Fonts->AddFontFromFileTTF(segoeb, sz, &bc,
                                            io.Fonts->GetGlyphRangesDefault());
        if (bold && msyhbd) {
            ImFontConfig bcc;
            bcc.OversampleH = 2;
            bcc.OversampleV = 1;
            bcc.MergeMode = true;
            bcc.PixelSnapH = true;
            io.Fonts->AddFontFromFileTTF(msyhbd, sz, &bcc, cjk_ranges);
        }
    }
    return bold;
}

void apply_theme(float dpi_scale) {
    ImGuiStyle& st = ImGui::GetStyle();
    st = ImGuiStyle(); // reset to defaults, then restyle

    st.WindowRounding = 12.0f;
    st.ChildRounding = 9.0f;
    st.PopupRounding = 9.0f;
    st.FrameRounding = 7.0f;
    st.TabRounding = 7.0f;
    st.GrabRounding = 6.0f;
    st.ScrollbarRounding = 9.0f;

    st.WindowPadding = ImVec2(12, 10);
    st.FramePadding = ImVec2(10, 6);
    st.ItemSpacing = ImVec2(9, 7);
    st.ItemInnerSpacing = ImVec2(7, 5);
    st.CellPadding = ImVec2(6, 4);
    st.ScrollbarSize = 10.0f;
    st.GrabMinSize = 10.0f;
    st.WindowBorderSize = 1.0f;
    st.ChildBorderSize = 1.0f;
    st.PopupBorderSize = 1.0f;
    st.FrameBorderSize = 1.0f;
    st.TabBorderSize = 1.0f;
    st.WindowMenuButtonPosition = ImGuiDir_None;

    ImVec4* c = st.Colors;
    c[ImGuiCol_Text] = col::text;
    c[ImGuiCol_TextDisabled] = col::faint;
    c[ImGuiCol_WindowBg] = col::bg;
    c[ImGuiCol_ChildBg] = col::panel;
    c[ImGuiCol_PopupBg] = col::panel2;
    c[ImGuiCol_Border] = col::border;
    c[ImGuiCol_BorderShadow] = ImVec4(0, 0, 0, 0.45f);
    c[ImGuiCol_FrameBg] = col::panel2;
    c[ImGuiCol_FrameBgHovered] = col::panel3;
    c[ImGuiCol_FrameBgActive] = col::panel3;
    c[ImGuiCol_TitleBg] = col::panel;
    c[ImGuiCol_TitleBgActive] = col::panel2;
    c[ImGuiCol_TitleBgCollapsed] = col::panel;
    c[ImGuiCol_MenuBarBg] = col::panel;
    c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0.25f);
    c[ImGuiCol_ScrollbarGrab] = col::border_hi;
    c[ImGuiCol_ScrollbarGrabHovered] = with_alpha(col::accent, 0.75f);
    c[ImGuiCol_ScrollbarGrabActive] = col::accent;
    c[ImGuiCol_CheckMark] = col::accent;
    c[ImGuiCol_SliderGrab] = with_alpha(col::accent, 0.85f);
    c[ImGuiCol_SliderGrabActive] = col::accent;
    c[ImGuiCol_Button] = col::panel2;
    c[ImGuiCol_ButtonHovered] = col::panel3;
    c[ImGuiCol_ButtonActive] = with_alpha(col::accent_dim, 0.9f);
    c[ImGuiCol_Header] = col::panel2;
    c[ImGuiCol_HeaderHovered] = col::panel3;
    c[ImGuiCol_HeaderActive] = col::panel3;
    c[ImGuiCol_Separator] = col::border;
    c[ImGuiCol_SeparatorHovered] = col::border_hi;
    c[ImGuiCol_SeparatorActive] = col::accent;
    c[ImGuiCol_ResizeGrip] = with_alpha(col::border_hi, 0.6f);
    c[ImGuiCol_ResizeGripHovered] = col::accent;
    c[ImGuiCol_ResizeGripActive] = col::accent;
    c[ImGuiCol_Tab] = col::panel2;
    c[ImGuiCol_TabHovered] = col::panel3;
    c[ImGuiCol_TabSelected] = with_alpha(col::accent_dim, 0.8f);
    c[ImGuiCol_TabDimmed] = col::panel2;
    c[ImGuiCol_TabDimmedSelected] = col::panel3;
    c[ImGuiCol_TabSelectedOverline] = col::accent;
    c[ImGuiCol_TabDimmedSelectedOverline] = with_alpha(col::accent, 0.5f);
    c[ImGuiCol_TextSelectedBg] = with_alpha(col::accent_dim, 0.6f);
    c[ImGuiCol_DragDropTarget] = with_alpha(col::accent, 0.6f);
    c[ImGuiCol_DragDropTargetBg] = with_alpha(col::accent, 0.25f);
    c[ImGuiCol_NavCursor] = col::accent;
    c[ImGuiCol_NavWindowingHighlight] = col::accent;
    c[ImGuiCol_NavWindowingDimBg] = ImVec4(0, 0, 0, 0.5f);
    c[ImGuiCol_ModalWindowDimBg] = ImVec4(0.02f, 0.03f, 0.05f, 0.72f);

    if (dpi_scale > 0) st.ScaleAllSizes(dpi_scale);
}

void begin_accent_separator(const char* label) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImVec2 avail = ImGui::GetContentRegionAvail();
    float y = p.y + ImGui::GetFrameHeight() * 0.5f;
    dl->AddRectFilled(ImVec2(p.x, y - 1), ImVec2(p.x + 3, y + 1), u32(col::accent), 1.0f);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 8);
    ImGui::TextUnformatted(label);
    ImGui::SameLine();
    float lx = ImGui::GetCursorPosX();
    dl->AddLine(ImVec2(p.x + 2, y), ImVec2(p.x + avail.x - 2, y), u32(col::border), 1.0f);
    ImGui::SetCursorPosX(lx);
    ImGui::Spacing();
    ImGui::Spacing();
}

} // namespace studio
