// Per-glyph text pass: evaluates the animation stack, applies squash/stretch
// and impact tint, and draws optional trail/echo copies. Split out of
// 02_draw.cpp so every chunk stays under the 1000-line cap.

static void draw_texts(const World& world, Frame& f, const Cam& cam, float t, float tw) {
    const auto& texts = world.texts;
    vector<size_t> order(texts.size());
    for (size_t i = 0; i < texts.size(); i++) order[i] = i;
    sort(order.begin(), order.end(), [&](size_t a, size_t b) {
        return (texts[b].position - cam.eye).length() >
               (texts[a].position - cam.eye).length();
    });
    for (size_t bi : order) {
        const auto& tx = texts[bi];
        if (t < tx.vis_from || t > tx.vis_to) continue;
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
                float alpha = tx.alpha * st.alpha * trail_gain;
                if (alpha <= 0.002f || st.scale <= 1e-3f) continue;
                float fr = world.follow_roll(cam.roll, t, ch.lands_at);
                Quat q = st.rotation * Quat::axis_angle(Vec3{0, 0, 1}, fr);
                float s = tx.size * st.scale;
                Vec3 sv{s * st.scale3.x, s * st.scale3.y, s * st.scale3.z};
                Vec3 pos = ch.base_position + st.offset;
                auto xf = [&](const array<float, 3>& v) {
                    return pos + q.mul_vec3(Vec3{v[0] * sv.x, v[1] * sv.y, v[2] * sv.z});
                };
                float col[3], ocol[3];
                const float sc[3] = {st.color.x, st.color.y, st.color.z};
                for (int c = 0; c < 3; c++) {
                    float m = tx.trail_color[c];
                    col[c] = (tx.color_lin[c] * sc[c] + st.color_add) *
                             (k == 0 ? 1.0f : m);
                    ocol[c] = (tx.outline_lin[c] * sc[c] + st.color_add) *
                              (k == 0 ? 1.0f : m);
                }
                for (size_t i = 0; i + 2 < ch.mesh.indices.size(); i += 3) {
                    uint32_t i0 = ch.mesh.indices[i], i1 = ch.mesh.indices[i + 1],
                             i2 = ch.mesh.indices[i + 2];
                    f.tri(cam, xf(ch.mesh.verts[i0]), xf(ch.mesh.verts[i1]),
                          xf(ch.mesh.verts[i2]), col, alpha, 0);
                }
                if (tx.has_outline) {
                    for (size_t i = 0; i + 2 < ch.hull.indices.size(); i += 3) {
                        uint32_t i0 = ch.hull.indices[i], i1 = ch.hull.indices[i + 1],
                                 i2 = ch.hull.indices[i + 2];
                        f.tri(cam, xf(ch.hull.verts[i0]), xf(ch.hull.verts[i1]),
                              xf(ch.hull.verts[i2]), ocol, alpha, 2);
                    }
                }
            }
        }
    }
}
