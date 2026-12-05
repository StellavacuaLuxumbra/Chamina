// ---------------------------------------------------------------------------
// studio_timeline.h — bottom timeline, export modal, log window.
// ---------------------------------------------------------------------------
#pragma once

#include "studio_ui.h"

namespace studio {

void draw_timeline(App& app, Bridge& bridge);
void draw_export_dialog(App& app, Bridge& bridge);
void draw_log_window(App& app, Bridge& bridge);

// Shared file-dialog helper (also used by the toolbar).
bool save_file_dialog(std::string& out, const wchar_t* filter, const wchar_t* title,
                      const wchar_t* def);

} // namespace studio
