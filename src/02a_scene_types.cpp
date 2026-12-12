// Prepared-scene types: text blocks, glyphs, visibility windows and the
// sampled audio envelope. Split from 02_draw.cpp so the raster/text chunks
// stay under the 1000-line cap.

struct PreparedChar {
    size_t idx;
    Vec3 base_position;
    // Block-centred local offset (already multiplied by the text size). The
    // draw pass re-applies letter-spacing / block transforms to this.
    Vec3 local;
    float tint[3] = {1, 1, 1};  // per-char colour (gradient / char_colors)
    Mesh mesh;
    vector<Mesh> hulls;          // one inflated hull per material outline layer
    Quat path_rot = Quat::identity();  // arc layout tangent
    float lands_at;
};

struct PreparedText {
    vector<PreparedChar> chars;
    // copied spec fields used per frame
    Vec3 position;
    float size, alpha;
    bool neon;
    float color_lin[3];
    float strength;
    // Outline layers, widest first. Colours already include their strength.
    vector<float> outline_widths;
    vector<array<float, 3>> outline_cols;
    const json* anims;
    const json* char_times;
    // Block-level visibility window from its fade anims (the only alpha
    // source). Outside [vis_from, vis_to] every char's alpha is 0 — skip the
    // whole block's eval_all. Defaults keep never-fading blocks always on.
    float vis_from = -INFINITY, vis_to = INFINITY;
    float total_width_em = 0;
    float hw = 1;
    // Trail/echo: redraw the same glyphs at earlier times with falling alpha.
    int trail_count = 0;
    float trail_delay = 0.035f, trail_alpha = 0.35f;
    float trail_color[3] = {1, 1, 1};
    // Block transform / layout.
    Quat base_rot = Quat::identity();
    Vec3 base_scale{1, 1, 1};
    float skew_x = 0, skew_y = 0;  // radians
    float spacing0 = 1;            // authored letter-spacing multiplier
    float z = 0;                   // explicit paint order (higher = on top)
    // Normalised screen-space mask; rect uses x/y as top-left, circle as centre.
    bool mask_on = false, mask_circle = false;
    float mask_x = 0, mask_y = 0, mask_w = 1, mask_h = 1;
    // Shadow / procedural texture / alternate layout.
    bool has_shadow = false;
    float shadow_col[3] = {0, 0, 0};
    float shadow_alpha = 0.55f;
    Vec3 shadow_off{0.06f, -0.06f, 0};
    int texture = 0;  // 0 none, 1 stripes, 2 grid, 3 noise
    float texture_scale = 30, texture_speed = 0;
    bool vertical = false, arc = false;
    float arc_radius = 4, arc_start = -60, arc_sweep = 120;
    // Audio mapping (band < 0 = bass). Values are 0..1 multipliers.
    bool audio_on = false;
    int audio_band = -1;
    float audio_scale = 0, audio_x = 0, audio_y = 0;
    float audio_rot = 0, audio_glow = 0, audio_spacing = 0, audio_beat = 0;
};

struct Window {
    float start, fade_in, end, fade_out;
    float at(float t) const {
        if (t < start || t > end) return 0;
        float f = 1;
        if (t < start + fade_in) f = (t - start) / fade_in;
        float fo = end - fade_out;
        if (t > fo) f = min(f, (end - t) / fade_out);
        return clamp(f, 0.0f, 1.0f);
    }
};

struct AudioEnv {
    float fps = 60;
    vector<vector<float>> data;
    void sample(float t, float bands[64], float& bass, float& energy) const {
        for (int i = 0; i < 64; i++) bands[i] = 0;
        if (data.empty()) {
            bass = energy = 0;
            return;
        }
        long fi = lrintf(t * fps);
        fi = clamp(fi, 0L, (long)data.size() - 1);
        const auto& row = data[fi];
        float sum = 0;
        for (int i = 0; i < 64; i++) {
            float v = row[min((int)row.size() - 1, (int)((int64_t)i * (int64_t)row.size() / 64))];
            bands[i] = v;
            sum += v;
        }
        bass = 0;
        for (int i = 0; i < 8; i++) bass += bands[i];
        bass /= 8;
        energy = sum / 64;
    }
};
