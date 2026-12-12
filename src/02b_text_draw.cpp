// Per-glyph text pass: evaluates the animation stack, applies squash/stretch
// and impact tint, and draws optional trail/echo copies. Split out of
// 02_draw.cpp so every chunk stays under the 1000-line cap.

static Quat pt_euler(float rx, float ry, float rz) {
    const float D = 0.0174532925f;
    return Quat::axis_angle(Vec3{0, 0, 1}, rz * D) *
           Quat::axis_angle(Vec3{0, 1, 0}, ry * D) *
           Quat::axis_angle(Vec3{1, 0, 0}, rx * D);
}

// Cheap deterministic noise for procedural text fills.
static float pt_noise(float x, float y) {
    float v = sinf(x * 12.9898f + y * 78.233f) * 43758.5453f;
    return v - floorf(v);
}

// Anchor: -1 left/bottom, 0 centre, +1 right/top. Strings accept left/right/
// top/bottom/centre and combinations such as "top_left".
static void pt_anchor(const json& spec, float& ax, float& ay) {
    ax = ay = 0;
    auto it = spec.find("anchor");
    if (it == spec.end()) return;
    if (it->is_array() && !it->empty()) {
        ax = (*it)[0].get<float>();
        if (it->size() > 1) ay = (*it)[1].get<float>();
    } else if (it->is_string()) {
        string s = it->get<string>();
        if (s.find("left") != string::npos) ax = -1;
        if (s.find("right") != string::npos) ax = 1;
        if (s.find("top") != string::npos) ay = 1;
        if (s.find("bottom") != string::npos) ay = -1;
    }
    ax = clamp(ax, -1.0f, 1.0f);
    ay = clamp(ay, -1.0f, 1.0f);
}

// Build PreparedText meshes for every scene text block. Split out of
// engine_create so 10_audio_engine.cpp has room for the audio-mapping layer.
static void prepare_texts(World& world, FontEngine& fe, const json& scene) {
    for (const auto& spec : scene.at("texts")) {
        PreparedText tx;
        tx.position = Vec3{spec.at("position")[0].get<float>(),
                           spec.at("position")[1].get<float>(),
                           spec.at("position")[2].get<float>()};
        tx.size = spec.at("size").get<float>();
        tx.alpha = spec.value("alpha", 1.0f);
        tx.anims = &spec.at("animations");
        tx.char_times = spec.contains("char_times") ? &spec.at("char_times") : nullptr;
        tx.z = spec.value("z", 0.0f);
        tx.spacing0 = max(0.0f, 1.0f + spec.value("letter_spacing", 0.0f));
        {
            float rx = 0, ry = 0, rz = 0;
            if (auto r = spec.find("rotation"); r != spec.end()) {
                if (r->is_number()) rz = r->get<float>();
                else if (r->is_array() && r->size() >= 2) {
                    rx = (*r)[0].get<float>();
                    ry = (*r)[1].get<float>();
                    if (r->size() > 2) rz = (*r)[2].get<float>();
                }
            }
            tx.base_rot = pt_euler(rx, ry, rz);
            if (auto s = spec.find("scale"); s != spec.end()) {
                if (s->is_number()) {
                    float v = s->get<float>();
                    tx.base_scale = Vec3{v, v, v};
                } else if (s->is_array() && s->size() >= 2) {
                    tx.base_scale = Vec3{(*s)[0].get<float>(), (*s)[1].get<float>(),
                                         s->size() > 2 ? (*s)[2].get<float>() : 1.0f};
                }
            }
            if (auto k = spec.find("skew"); k != spec.end() && k->is_array() && k->size() >= 2) {
                const float D = 0.0174532925f;
                tx.skew_x = tanf((*k)[0].get<float>() * D);
                tx.skew_y = tanf((*k)[1].get<float>() * D);
            }
            if (auto m = spec.find("mask"); m != spec.end() && m->is_object()) {
                tx.mask_on = true;
                tx.mask_circle = m->value("shape", "rect") == "circle";
                tx.mask_x = m->value("x", 0.0f);
                tx.mask_y = m->value("y", 0.0f);
                tx.mask_w = m->value("w", m->value("r", 1.0f));
                tx.mask_h = m->value("h", tx.mask_w);
            }
        }
        {
            // Fade anims define the block's visible span (unchanged P0 logic).
            bool has_fade = false, all_bounded = true;
            float lo = INFINITY, hi = -INFINITY;
            for (const auto& a : spec.at("animations")) {
                if (a.value("type", "") != "fade") continue;
                has_fade = true;
                lo = min(lo, a.value("start_at", 0.0f));
                auto fo_it = a.find("fade_out_at");
                if (fo_it != a.end() && fo_it->is_number())
                    hi = max(hi, fo_it->get<float>() + a.value("fade_out", 0.45f));
                else
                    all_bounded = false;
            }
            if (has_fade) {
                tx.vis_from = lo - 5.0f;
                if (all_bounded) tx.vis_to = hi + 5.0f;
            }
        }
        tx.neon = true;
        auto& mat = spec.at("material");
        hex_linear(mat.at("color").get<string>(), tx.color_lin);
        tx.strength = mat.value("strength", 1.0f);
        for (int k = 0; k < 3; k++) tx.color_lin[k] *= tx.strength;
        // Outline layers: single object or array, plus an optional `weight`
        // layer painted in the fill colour (cheap fake-bold).
        vector<pair<float, array<float, 3>>> outline_layers;
        auto add_outline = [&](const json& o) {
            if (!o.is_object() || !o.contains("color") || !o["color"].is_string()) return;
            float c[3];
            hex_linear(o["color"].get<string>(), c);
            float st = o.value("strength", 1.0f);
            for (int k = 0; k < 3; k++) c[k] *= st;
            outline_layers.push_back({o.value("width", 0.02f), {c[0], c[1], c[2]}});
        };
        if (auto o = mat.find("outline"); o != mat.end()) {
            if (o->is_object()) add_outline(*o);
            else if (o->is_array())
                for (const auto& e : *o) add_outline(e);
        }
        if (float weight = mat.value("weight", 0.0f); weight > 0)
            outline_layers.push_back({weight, {tx.color_lin[0], tx.color_lin[1], tx.color_lin[2]}});
        sort(outline_layers.begin(), outline_layers.end(),
             [](const auto& a, const auto& b) { return a.first > b.first; });
        for (const auto& l : outline_layers) {
            tx.outline_widths.push_back(l.first);
            tx.outline_cols.push_back(l.second);
        }
        // Shadow / texture / alternate layout.
        if (auto sh = mat.find("shadow"); sh != mat.end() && sh->is_object()) {
            tx.has_shadow = true;
            float c[3] = {0, 0, 0};
            if (sh->contains("color") && (*sh)["color"].is_string())
                hex_linear((*sh)["color"].get<string>(), c);
            for (int k = 0; k < 3; k++) tx.shadow_col[k] = c[k];
            tx.shadow_alpha = clamp(sh->value("alpha", 0.55f), 0.0f, 1.0f);
            if (auto off = sh->find("offset"); off != sh->end() && off->is_array() && off->size() >= 2)
                tx.shadow_off = Vec3{(*off)[0].get<float>(), (*off)[1].get<float>(), 0};
        }
        string tex = mat.value("texture", "");
        tx.texture = tex == "stripes" ? 1 : tex == "grid" ? 2 : tex == "noise" ? 3 : 0;
        tx.texture_scale = mat.value("texture_scale", 30.0f);
        tx.texture_speed = mat.value("texture_speed", 0.0f);
        string layout = spec.value("layout", "");
        tx.vertical = layout == "vertical";
        tx.arc = layout == "arc";
        if (tx.arc && spec.contains("arc") && spec["arc"].is_object()) {
            auto& a = spec["arc"];
            tx.arc_radius = a.value("radius", 4.0f);
            tx.arc_start = a.value("start", -60.0f);
            tx.arc_sweep = a.value("sweep", 120.0f);
        }
        if (auto au = spec.find("audio"); au != spec.end() && au->is_object()) {
            tx.audio_on = true;
            if (au->contains("band")) {
                if ((*au)["band"].is_number()) tx.audio_band = (*au)["band"].get<int>();
                else if ((*au)["band"].is_string() &&
                         (*au)["band"].get<string>() == "bass")
                    tx.audio_band = -1;
            }
            tx.audio_scale = au->value("scale", 0.0f);
            tx.audio_x = au->value("x", 0.0f);
            tx.audio_y = au->value("y", 0.0f);
            tx.audio_rot = au->value("rot", 0.0f);
            tx.audio_glow = au->value("glow", 0.0f);
            tx.audio_spacing = au->value("spacing", 0.0f);
            tx.audio_beat = au->value("beat", 0.0f);
        }
        // Per-char tint: explicit char_colors array first, else a horizontal
        // material gradient. Values are 1,1,1 when neither is present.
        vector<array<float, 3>> char_tints;
        if (auto cc = mat.find("char_colors"); cc != mat.end() && cc->is_array()) {
            for (const auto& c : *cc) {
                if (!c.is_string()) continue;
                float lin[3];
                hex_linear(c.get<string>(), lin);
                char_tints.push_back({lin[0], lin[1], lin[2]});
            }
        }
        bool has_grad = false;
        float grad_from[3] = {1, 1, 1}, grad_to[3] = {1, 1, 1};
        if (auto g = mat.find("gradient"); g != mat.end() && g->is_object()) {
            has_grad = true;
            hex_linear(g->value("from", "#ffffff"), grad_from);
            hex_linear(g->value("to", "#ffffff"), grad_to);
        }
        // layout (port of src/text/layout.rs)
        const string& text = spec.at("text").get<string>();
        float cursor = 0, max_asc = -1e30f, min_desc = 1e30f;
        struct Item {
            uint32_t cp;
            int glyph;
            float advance_em, center_x;
        };
        vector<Item> items;
        for (size_t i = 0; i < text.size();) {
            size_t nx;
            uint32_t cp = fe.codepoint(text, i, nx);
            i = nx;
            int glyph = fe.find_glyph(cp);
            float adv, lsb;
            fe.h_metrics(glyph, adv, lsb);
            max_asc = max(max_asc, fe.ascender);
            min_desc = min(min_desc, fe.descender);
            items.push_back({cp, glyph, adv, cursor + adv * 0.5f});
            cursor += adv;
        }
        float total_width = cursor;
        float line_center_y = (max_asc + min_desc) * 0.5f;
        float half = total_width * 0.5f;
        float half_h = (max_asc - min_desc) * 0.5f;
        float ax = 0, ay = 0;
        pt_anchor(spec, ax, ay);
        // fit_width (port of export::build)
        float size = tx.size;
        if (spec.contains("fit_width")) {
            float budget = spec.at("fit_width").get<float>();
            float w = total_width * size;
            if (w > budget && budget > 0 && w > 0) size *= budget / w;
        }
        tx.size = size;
        tx.total_width_em = total_width;
        float depth = spec.value("depth", 0.09f);
        const json* cts = tx.char_times;
        for (size_t gi = 0; gi < items.size(); gi++) {
            auto& it = items[gi];
            float cx_local, cy_local;
            Quat path_rot = Quat::identity();
            if (tx.arc) {
                float u = clamp(it.center_x / max(total_width, 1e-6f), 0.0f, 1.0f);
                float ang = (tx.arc_start + tx.arc_sweep * u) * 0.0174532925f;
                cx_local = cosf(ang) * tx.arc_radius;
                cy_local = sinf(ang) * tx.arc_radius;
                path_rot = Quat::axis_angle(Vec3{0, 0, 1}, ang + 1.5707963f);
            } else if (tx.vertical) {
                cx_local = 0;
                cy_local = half - it.center_x - ay * half;
            } else {
                cx_local = it.center_x - half - ax * half;
                cy_local = -line_center_y - ay * half_h;
            }
            bool empty = it.glyph == 0 || fe.glyph_empty(it.glyph);
            PreparedChar ch;
            ch.idx = gi;
            ch.path_rot = path_rot;
            ch.lands_at = 0;
            for (const auto& a : spec.at("animations")) {
                if (a.value("type", "") == "fade") {
                    float sa = a.value("start_at", 0.0f), stg = a.value("stagger", 0.04f);
                    if (cts && gi < cts->size() && (*cts)[gi].is_number())
                        ch.lands_at = (*cts)[gi].get<float>();
                    else ch.lands_at = sa + (float)gi * stg;
                }
            }
            if (!char_tints.empty()) {
                const auto& t = char_tints[gi % char_tints.size()];
                ch.tint[0] = t[0]; ch.tint[1] = t[1]; ch.tint[2] = t[2];
            } else if (has_grad) {
                float u = clamp(it.center_x / max(total_width, 1e-6f), 0.0f, 1.0f);
                for (int c = 0; c < 3; c++)
                    ch.tint[c] = grad_from[c] + (grad_to[c] - grad_from[c]) * u;
            }
            if (empty) {
                // no mesh, but the char still occupies the index stream
                Vec3 local{(cx_local - it.advance_em * 0.5f) * size, cy_local * size, 0};
                ch.local = local;
                ch.base_position = tx.position + local;
                tx.chars.push_back(move(ch));
                continue;
            }
            if (TRACE) {
                fprintf(stderr, "[trace] mesh glyph=%d\n", it.glyph);
                fflush(stderr);
            }
            float org_x = 0, org_y = 0;
            if (!build_glyph_mesh(fe, it.glyph, depth, ch.mesh, org_x, org_y)) {
                Vec3 local{(cx_local - it.advance_em * 0.5f) * size, cy_local * size, 0};
                ch.local = local;
                ch.base_position = tx.position + local;
                tx.chars.push_back(move(ch));
                continue;
            }
            // Keep the original arithmetic order: org is added in em space
            // before the single size multiply.
            Vec3 local{(cx_local - it.advance_em * 0.5f + org_x) * size,
                       (cy_local + org_y) * size, 0};
            ch.local = local;
            ch.base_position = tx.position + local;
            if (!tx.outline_widths.empty()) {
                ch.hulls.reserve(tx.outline_widths.size());
                for (float ow : tx.outline_widths)
                    ch.hulls.push_back(smooth_hull(ch.mesh, ow));
            }
            tx.chars.push_back(move(ch));
        }
        if (auto tr = spec.find("trail"); tr != spec.end() && tr->is_object()) {
            tx.trail_count = tr->value("count", 0);
            tx.trail_delay = max(tr->value("delay", 0.035f), 0.0f);
            tx.trail_alpha = clamp(tr->value("alpha", 0.35f), 0.0f, 1.0f);
            if (tr->contains("color") && (*tr)["color"].is_string())
                hex_linear((*tr)["color"].get<string>(), tx.trail_color);
        }
        tx.hw = clamp(tx.total_width_em * tx.size * 0.5f, 1.0f, 9.0f);
        world.texts.push_back(move(tx));
    }
}

static void draw_texts(const World& world, Frame& f, const Cam& cam, float t, float tw) {
    const auto& texts = world.texts;
    float bands[64], bass, energy;
    world.env.sample(t, bands, bass, energy);
    float beat = world.beat_env(t);
    vector<size_t> order(texts.size());
    for (size_t i = 0; i < texts.size(); i++) order[i] = i;
    sort(order.begin(), order.end(), [&](size_t a, size_t b) {
        if (texts[a].z != texts[b].z) return texts[a].z < texts[b].z;
        return (texts[b].position - cam.eye).length() >
               (texts[a].position - cam.eye).length();
    });
    for (size_t bi : order) {
        const auto& tx = texts[bi];
        if (t < tx.vis_from || t > tx.vis_to) continue;
        f.depth_bias = -tx.z * 0.002f;
        if (tx.mask_on) {
            if (tx.mask_circle)
                f.set_clip_circle(tx.mask_x * f.w, tx.mask_y * f.h,
                                  tx.mask_w * (float)min(f.w, f.h));
            else
                f.set_clip_rect((int)(tx.mask_x * f.w), (int)(tx.mask_y * f.h),
                                (int)((tx.mask_x + tx.mask_w) * f.w),
                                (int)((tx.mask_y + tx.mask_h) * f.h));
        }
        if (TRACE && !tx.chars.empty()) {
            AnimState st0 = eval_all(*tx.anims, tw, tx.chars[0].idx, tx.size, tx.char_times);
            fprintf(stderr,
                    "[dbg] text %zu a0=%.2f pos=(%.1f,%.1f) base0=(%.1f,%.1f) verts=%zu scale=%.2f\n",
                    bi, tx.alpha * st0.alpha, tx.position.x, tx.position.y,
                    tx.chars[0].base_position.x, tx.chars[0].base_position.y,
                    tx.chars[0].mesh.verts.size(), st0.scale);
        }
        int trails = clamp(tx.trail_count, 0, 8);
        // Main pass first (it owns the depth buffer), then the older echoes.
        for (int k = 0; k <= trails; k++) {
            if (k > 0 && tx.trail_alpha <= 0.002f) break;
            float te = tw - (float)k * tx.trail_delay;
            float trail_gain = 1.0f;
            if (k > 0) {
                float u = 1.0f - (float)k / (float)(trails + 1);
                trail_gain = tx.trail_alpha * u * u;
            }
            for (const auto& ch : tx.chars) {
                AnimState st = eval_all(*tx.anims, te, ch.idx, tx.size, tx.char_times);
                if (tx.audio_on) {
                    float av = tx.audio_band < 0
                                   ? bass
                                   : bands[clamp(tx.audio_band, 0, 63)];
                    st.scale *= 1 + tx.audio_scale * av;
                    st.spacing *= 1 + tx.audio_spacing * av;
                    st.offset.x += tx.audio_x * av * tx.size;
                    st.offset.y += tx.audio_y * av * tx.size;
                    if (tx.audio_rot != 0)
                        st.rotation = Quat::axis_angle(
                                          Vec3{0, 0, 1}, tx.audio_rot * av * 0.0174533f) *
                                      st.rotation;
                    st.color_add += tx.audio_glow * av;
                    st.scale *= 1 + tx.audio_beat * beat;
                }
                float alpha = tx.alpha * st.alpha * trail_gain;
                if (alpha <= 0.002f || st.scale <= 1e-3f) continue;
                if (st.wipe_set && st.wipe < 1.0f) {
                    float halfw = max(tx.total_width_em * tx.size * 0.5f, 1e-4f);
                    float u = st.wipe_axis == 0
                                  ? clamp((ch.local.x + halfw) / (2 * halfw), 0.0f, 1.0f)
                                  : clamp(ch.local.y / max(tx.size * 2.0f, 1e-4f) + 0.5f,
                                          0.0f, 1.0f);
                    alpha *= clamp((st.wipe - u) / st.wipe_soft + 0.5f, 0.0f, 1.0f);
                    if (alpha <= 0.002f) continue;
                }
                float fr = world.follow_roll(cam.roll, t, ch.lands_at);
                Quat q = ch.path_rot * st.rotation * Quat::axis_angle(Vec3{0, 0, 1}, fr);
                float s = tx.size * st.scale;
                Vec3 sv{s * st.scale3.x, s * st.scale3.y, s * st.scale3.z};
                // Block-level layout: letter spacing (around the block centre),
                // shear, base scale, base rotation and animated block transform.
                // The same block matrix is applied to glyph vertices so scale
                // and rotation affect the type itself, not just its positions.
                Vec3 local = ch.local;
                if (tx.vertical)
                    local.y *= tx.spacing0 * st.spacing;
                else
                    local.x *= tx.spacing0 * st.spacing;
                Quat bq = tx.base_rot * st.block_rotation;
                auto block_xf = [&](Vec3 v) {
                    Vec3 sk{v.x + tx.skew_x * v.y, v.y + tx.skew_y * v.x, v.z};
                    return bq.mul_vec3(Vec3{sk.x * tx.base_scale.x * st.block_scale,
                                            sk.y * tx.base_scale.y * st.block_scale,
                                            sk.z * tx.base_scale.z * st.block_scale});
                };
                Vec3 pos = tx.position + block_xf(local) + st.offset;
                auto xf = [&](const array<float, 3>& v) {
                    Vec3 p{v[0] * sv.x, v[1] * sv.y, v[2] * sv.z};
                    return pos + q.mul_vec3(block_xf(p));
                };
                float tex = 1.0f;
                if (tx.texture == 1) {
                    tex = 0.55f + 0.45f * (0.5f + 0.5f * sinf(
                        (ch.local.x + ch.local.y) * tx.texture_scale + tw * tx.texture_speed));
                } else if (tx.texture == 2) {
                    float gx = sinf(ch.local.x * tx.texture_scale + tw * tx.texture_speed);
                    float gy = sinf(ch.local.y * tx.texture_scale);
                    tex = 0.5f + 0.5f * gx * gy;
                } else if (tx.texture == 3) {
                    tex = 0.6f + 0.4f * pt_noise(ch.local.x * tx.texture_scale + tw * tx.texture_speed,
                                                 ch.local.y * tx.texture_scale);
                }
                const float sc[3] = {st.color.x, st.color.y, st.color.z};
                float col[3];
                for (int c = 0; c < 3; c++) {
                    float m = tx.trail_color[c];
                    col[c] = (tx.color_lin[c] * ch.tint[c] * tex * sc[c] + st.color_add) *
                             (k == 0 ? 1.0f : m);
                }
                if (k == 0 && tx.has_shadow) {
                    Vec3 spos = pos + Vec3{tx.shadow_off.x * s, tx.shadow_off.y * s, 0};
                    float saved_bias = f.depth_bias;
                    f.depth_bias += 0.02f;  // keep the shadow behind the fill
                    auto sxf = [&](const array<float, 3>& v) {
                        Vec3 p{v[0] * sv.x, v[1] * sv.y, v[2] * sv.z};
                        return spos + q.mul_vec3(block_xf(p));
                    };
                    for (size_t i = 0; i + 2 < ch.mesh.indices.size(); i += 3) {
                        uint32_t i0 = ch.mesh.indices[i], i1 = ch.mesh.indices[i + 1],
                                 i2 = ch.mesh.indices[i + 2];
                        f.tri(cam, sxf(ch.mesh.verts[i0]), sxf(ch.mesh.verts[i1]),
                              sxf(ch.mesh.verts[i2]), tx.shadow_col, alpha * tx.shadow_alpha, 0);
                    }
                    f.depth_bias = saved_bias;
                }
                for (size_t i = 0; i + 2 < ch.mesh.indices.size(); i += 3) {
                    uint32_t i0 = ch.mesh.indices[i], i1 = ch.mesh.indices[i + 1],
                             i2 = ch.mesh.indices[i + 2];
                    f.tri(cam, xf(ch.mesh.verts[i0]), xf(ch.mesh.verts[i1]),
                          xf(ch.mesh.verts[i2]), col, alpha, 0);
                }
                // Widest layer first at prep time; paint narrow -> wide so the
                // outermost rim survives.
                for (size_t hi = ch.hulls.size(); hi-- > 0;) {
                    const Mesh& hull = ch.hulls[hi];
                    const auto& oc0 = tx.outline_cols[hi];
                    float oc[3];
                    for (int c = 0; c < 3; c++) {
                        float m = tx.trail_color[c];
                        oc[c] = (oc0[c] * sc[c] + st.color_add) * (k == 0 ? 1.0f : m);
                    }
                    for (size_t i = 0; i + 2 < hull.indices.size(); i += 3) {
                        uint32_t i0 = hull.indices[i], i1 = hull.indices[i + 1],
                                 i2 = hull.indices[i + 2];
                        f.tri(cam, xf(hull.verts[i0]), xf(hull.verts[i1]),
                              xf(hull.verts[i2]), oc, alpha, 2);
                    }
                }
            }
        }
        f.clear_clip();
        f.depth_bias = 0;
    }
}
