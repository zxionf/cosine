#include "timeline_view.hpp"

#include "graphics/drawable.hpp"
#include "graphics/shapes.hpp"
#include "graphics/text/font_atlas.hpp"
#include "ui/paint/glyphs.hpp"
#include "ui/paint/paint_context.hpp"
#include "ui/style/theme.hpp"
#include "ui/system/uicontext.hpp"

namespace xel::ui
{
namespace
{
model::Easing next_easing(model::Easing easing)
{
    switch (easing) {
        case model::Easing::Linear:      return model::Easing::EaseIn;
        case model::Easing::EaseIn:      return model::Easing::EaseOut;
        case model::Easing::EaseOut:     return model::Easing::EaseInOut;
        case model::Easing::EaseInOut:   return model::Easing::CubicBezier;
        case model::Easing::CubicBezier: return model::Easing::Linear;
    }
    return model::Easing::Linear;
}

glm::vec4 easing_color(model::Easing easing, const Theme& theme)
{
    // 浅色底上同一组色需要压暗一档 保证关键帧与轨道底可辨
    const bool light_bg = theme.panel_bg.r + theme.panel_bg.g + theme.panel_bg.b > 1.0f;
    switch (easing) {
        case model::Easing::EaseIn:
            return srgb_hex(light_bg ? 0x2F5FA8 : 0x7BA4E0);
        case model::Easing::EaseOut:
            return srgb_hex(light_bg ? 0x2E6B43 : 0x8FBF9D);
        case model::Easing::EaseInOut:
            return srgb_hex(light_bg ? 0x8A6526 : 0xD6B77E);
        case model::Easing::CubicBezier:
            return srgb_hex(light_bg ? 0x6B4FA0 : 0xB496D9);
        case model::Easing::Linear: default: return theme.text_muted;
    }
}

// 菱形关键帧
void append_diamond(graphics::DrawList& list, glm::vec2 center, float radius, glm::vec4 color)
{
    list.set_texture(graphics::kWhiteTexture);
    auto& batch = list.batch();
    const glm::vec4 premultiplied{color.r * color.a, color.g * color.a, color.b * color.a,
                                  color.a};
    const glm::vec2 uv = graphics::kWhiteUv;
    const uint32_t base = static_cast<uint32_t>(batch.vertices.size());
    batch.vertices.push_back({center + glm::vec2{0.0f, -radius}, premultiplied, uv});
    batch.vertices.push_back({center + glm::vec2{radius, 0.0f}, premultiplied, uv});
    batch.vertices.push_back({center + glm::vec2{0.0f, radius}, premultiplied, uv});
    batch.vertices.push_back({center + glm::vec2{-radius, 0.0f}, premultiplied, uv});
    batch.indices.insert(batch.indices.end(),
                         {base, base + 1, base + 2, base + 2, base + 3, base});
}
} // namespace

void TimelineView::set_pixels_per_second(float pixels)
{
    pps_ = std::clamp(pixels, 10.0f, 1200.0f);
    clamp_scroll();
    mark_layout_dirty();
}

void TimelineView::zoom_by(float factor)
{
    const float center_x = track_left() + track_area_width() * 0.5f;
    const float anchor = time_at_x(center_x);
    pps_ = std::clamp(pps_ * factor, 10.0f, 1200.0f);
    clamp_scroll();
    scroll_h_.jump_to(track_left() + 8.0f + anchor * pps_ - center_x);
    mark_layout_dirty();
}

void TimelineView::fit_duration()
{
    const float duration = timeline_ != nullptr ? timeline_->duration() : 5.0f;
    const float area = track_area_width();
    if (area <= 20.0f || duration <= 0.0f) return;
    pps_ = std::clamp((area - 16.0f) / duration, 10.0f, 1200.0f);
    scroll_h_.jump_to(0.0f);
    scroll_v_.jump_to(0.0f);
    clamp_scroll();
    mark_layout_dirty();
}

void TimelineView::set_scroll_y(float pixels)
{
    clamp_scroll();
    scroll_v_.jump_to(pixels);
    mark_layout_dirty();
}

void TimelineView::set_scroll_x(float pixels)
{
    clamp_scroll();
    scroll_h_.jump_to(pixels);
    mark_layout_dirty();
}

void TimelineView::toggle_collapsed(scene::NodeId node)
{
    if (node == scene::kInvalidNode) return;
    if (collapsed_.count(node) != 0) collapsed_.erase(node);
    else collapsed_.insert(node);
    clamp_scroll();
    mark_layout_dirty();
}

void TimelineView::clear_selection()
{
    selection_.clear();
    selected_track_ = -1;
    selected_time_ = 0.0f;
    notify_selection_changed();
}

void TimelineView::select_keys(const std::vector<KeyRef>& refs)
{
    selection_ = refs;
    selected_track_ = refs.empty() ? -1 : refs.front().track;
    selected_time_ = refs.empty() ? 0.0f : refs.front().time;
    notify_selection_changed();
}

model::Easing TimelineView::selected_easing() const
{
    if (selection_.empty() || timeline_ == nullptr) return model::Easing::Linear;
    const KeyRef& ref = selection_.front();
    const auto& tracks = timeline_->tracks();
    if (ref.track < 0 || ref.track >= static_cast<int>(tracks.size())) {
        return model::Easing::Linear;
    }
    const model::Track& track = tracks[static_cast<std::size_t>(ref.track)];
    for (const model::Keyframe& key : track.keys()) {
        if (std::fabs(key.time - ref.time) < 1.0e-4f) return key.easing;
    }
    return model::Easing::Linear;
}

float TimelineView::layout_height() const
{
    float total = 0.0f;
    if (timeline_ == nullptr) return total;
    const auto& tracks = timeline_->tracks();
    if (!grouped_) return static_cast<float>(tracks.size()) * row_height();

    std::unordered_set<scene::NodeId> seen;
    for (const model::Track& track : tracks) {
        if (seen.insert(track.node()).second) total += header_height();
        if (is_collapsed(track.node())) continue;
        total += row_height();
    }
    return total;
}

void TimelineView::clamp_scroll()
{
    // 范围随缩放/折叠/尺寸变化：先重算可见与内容尺寸 再夹取
    const float viewport_h = std::max(0.0f, bounds_.size.y - ruler_height());
    scroll_v_.set_range(viewport_h, layout_height());

    const float content_w = timeline_ != nullptr ? timeline_->duration() * pps_ + 16.0f : 0.0f;
    scroll_h_.set_range(track_area_width(), content_w);
}

std::vector<TimelineView::Row> TimelineView::rows() const
{
    std::vector<Row> out;
    if (timeline_ == nullptr) return out;

    const auto& tracks = timeline_->tracks();
    float y = bounds_.pos.y + ruler_height() - scroll_v_.offset();

    if (!grouped_) {
        for (std::size_t i = 0; i < tracks.size(); ++i) {
            out.push_back(Row{false, static_cast<int>(i), tracks[i].node(), y, row_height()});
            y += row_height();
        }
        return out;
    }

    std::vector<scene::NodeId> order;
    for (const model::Track& track : tracks) {
        if (std::find(order.begin(), order.end(), track.node()) == order.end()) {
            order.push_back(track.node());
        }
    }

    for (const scene::NodeId node : order) {
        out.push_back(Row{true, -1, node, y, header_height()});
        y += header_height();
        if (is_collapsed(node)) continue;
        for (std::size_t i = 0; i < tracks.size(); ++i) {
            if (tracks[i].node() != node) continue;
            out.push_back(Row{false, static_cast<int>(i), node, y, row_height()});
            y += row_height();
        }
    }
    return out;
}

std::optional<TimelineView::Row> TimelineView::row_at(glm::vec2 pos) const
{
    for (const Row& row : rows()) {
        if (pos.y >= row.y && pos.y < row.y + row.height) return row;
    }
    return std::nullopt;
}

std::string TimelineView::node_label(scene::NodeId node) const
{
    if (scene_ != nullptr) {
        if (const scene::Node* found = scene_->find(node);
            found != nullptr && !found->name.empty()) {
            return found->name;
        }
    }
    return "node " + std::to_string(node);
}

std::string TimelineView::property_label(model::PropertyId property) const
{
    const std::string_view name = model::builtin_properties().name_of(property);
    if (!name.empty()) return std::string{name};
    return "prop " + std::to_string(property);
}

float TimelineView::tick_step() const
{
    constexpr float kCandidates[] = {0.1f, 0.2f, 0.5f, 1.0f, 2.0f, 5.0f, 10.0f, 30.0f};
    for (float step : kCandidates) {
        if (step * pps_ >= 64.0f) return step;
    }
    return 60.0f;
}

void TimelineView::paint(PaintContext& ctx) const
{
    graphics::DrawList& list = ctx.list;
    const auto& t = ui_theme();
    const glm::vec4 bounds{bounds_.pos.x, bounds_.pos.y, bounds_.size.x, bounds_.size.y};

    const BoxStyle surface = t.style(StyleRole::Surface, ControlState::Normal);
    const float small_size = t.style(StyleRole::Tooltip, ControlState::Normal).text_size;
    graphics::draw_rect(list, bounds, surface.fill);

    list.push_clip(bounds);

    auto* atlas = font_atlas();
    const float ruler = ruler_height();
    const float left = track_left();
    const float area = track_area_width();
    const float duration = timeline_ != nullptr ? timeline_->duration() : 5.0f;
    // 标尺底比面板暗一档 让时间轴栏与轨道内容分出层级
    graphics::draw_rect(list, {bounds_.pos.x, bounds_.pos.y, bounds_.size.x, ruler}, t.window_bg);
    graphics::draw_rect(list, {bounds_.pos.x, bounds_.pos.y + ruler - 1.0f,
                               bounds_.size.x, 1.0f}, t.panel_border);

    // 刻度：只画可见时间窗 且不超出时长
    const float t0 = std::max(0.0f, time_at_x(left));
    const float t1 = std::min(duration, time_at_x(left + area));
    const float step = tick_step();
    for (float time = std::floor(t0 / step) * step; time <= t1 + 1.0e-4f; time += step) {
        const float x = x_at_time(time);
        if (x < left - 0.5f || x > left + area + 0.5f) continue;

        graphics::draw_rect(list, {x, bounds_.pos.y + ruler, 1.0f, bounds_.size.y - ruler},
                            glm::vec4{t.panel_border.r, t.panel_border.g, t.panel_border.b, 0.35f});

        if (atlas != nullptr) {
            const std::string text =
                step < 1.0f ? std::format("{:.2f}s", time) : std::format("{:.1f}s", time);
            atlas->append_text(list, x + 4.0f, bounds_.pos.y + 6.0f, small_size, text,
                               t.text_muted);
        }
    }

    // 行：节点标题 + 属性轨道
    const auto layout = rows();
    const bool has_tracks = timeline_ != nullptr && !timeline_->tracks().empty();
    for (const Row& row : layout) {
        if (row.y + row.height < bounds_.pos.y + ruler) continue;
        if (row.y > bounds_.pos.y + bounds_.size.y) break;

        if (row.header) {
            const bool active = row.node == selected_node_;
            const glm::vec4 bg = active
                ? glm::vec4{t.selection_bg.r, t.selection_bg.g, t.selection_bg.b, 0.75f}
                : glm::vec4{t.chrome_bg.r, t.chrome_bg.g, t.chrome_bg.b, 0.9f};
            graphics::draw_rect(list, {bounds_.pos.x, row.y, bounds_.size.x, row.height}, bg);

            // 折叠三角：展开朝下 收起朝右
            const float cx = bounds_.pos.x + 14.0f;
            const float cy = row.y + row.height * 0.5f;
            const glm::vec4 glyph = t.text_muted;
            graphics::ShapeStyle glyph_style = graphics::smooth_style();
            glyph_style.stroke = glyph;
            glyph_style.stroke_width = 1.5f;
            glyph_style.cap = graphics::LineCap::Butt;
            glyph_style.join = graphics::LineJoin::Miter;
            if (is_collapsed(row.node)) {
                const glm::vec2 pts[3] = {{cx - 3.0f, cy - 4.0f}, {cx + 3.0f, cy}, {cx - 3.0f, cy + 4.0f}};
                graphics::draw_polyline(list, pts, 3, glyph_style);
            } else {
                const glm::vec2 pts[3] = {{cx - 4.0f, cy - 3.0f}, {cx, cy + 3.0f}, {cx + 4.0f, cy - 3.0f}};
                graphics::draw_polyline(list, pts, 3, glyph_style);
            }

            if (atlas != nullptr) {
                atlas->append_text(list, bounds_.pos.x + 26.0f, row.y + 3.0f, small_size,
                                   node_label(row.node), active ? t.text : t.text_muted);
            }
        } else {
            // 轨道行轻微交替底色 选中行用 soft accent 整行提示
            if ((row.track & 1) == 1) {
                graphics::draw_rect(list, {bounds_.pos.x, row.y, bounds_.size.x, row.height},
                                    glm::vec4{t.row_stripe.r, t.row_stripe.g,
                                              t.row_stripe.b, 0.45f});
            }
            const bool row_active =
                row.track == selected_track_ || row.node == selected_node_;
            if (row_active) {
                graphics::draw_rect(list, {bounds_.pos.x, row.y, bounds_.size.x, row.height},
                                    glm::vec4{t.selection_bg.r, t.selection_bg.g,
                                              t.selection_bg.b, 0.55f});
            }

            if (atlas != nullptr && timeline_ != nullptr) {
                const auto& tracks = timeline_->tracks();
                if (row.track >= 0 && row.track < static_cast<int>(tracks.size())) {
                    const model::Track& track = tracks[static_cast<std::size_t>(row.track)];
                    atlas->append_text(list, bounds_.pos.x + 40.0f, row.y + 3.0f, small_size,
                                       property_label(track.property()), t.text_muted);
                }
            }

            if (timeline_ != nullptr) {
                const auto& tracks = timeline_->tracks();
                if (row.track >= 0 && row.track < static_cast<int>(tracks.size())) {
                    for (const model::Keyframe& key : tracks[static_cast<std::size_t>(row.track)]
                                                               .keys()) {
                        const float x = x_at_time(key.time);
                        if (x < left - 8.0f || x > left + area + 8.0f) continue;
                        const bool selected = is_selected(row.track, key.time);
                        const glm::vec2 key_center{x, row.y + row.height * 0.5f};
                        if (selected) {
                            append_diamond(list, key_center, 7.5f,
                                           glm::vec4{t.accent.r, t.accent.g, t.accent.b, 0.30f});
                            append_diamond(list, key_center, 5.5f, t.accent_text);
                        } else {
                            append_diamond(list, key_center, 5.0f, easing_color(key.easing, t));
                        }
                    }
                }
            }
        }

        // 行分隔线与标签列分隔线
        graphics::draw_rect(list, {bounds_.pos.x, row.y + row.height - 1.0f,
                                   bounds_.size.x, 1.0f},
                            glm::vec4{t.panel_border.r, t.panel_border.g, t.panel_border.b, 0.40f});
    }

    graphics::draw_rect(list, {left - 1.0f, bounds_.pos.y, 1.0f, bounds_.size.y}, t.panel_border);

    if (!has_tracks && atlas != nullptr) {
        atlas->append_text(list, bounds_.pos.x + 12.0f, bounds_.pos.y + ruler + 8.0f, small_size,
                           "No tracks - select a node and add a key", t.text_muted);
    }

    // 播放头：标尺区顶部 handle + 贯穿轨道区的 1px 线
    const float head = x_at_time(playhead_);
    if (head >= left - 1.0f && head <= left + area + 1.0f) {
        const float handle_top = bounds_.pos.y + 4.0f;
        graphics::draw_rect(list, {head - 1.0f, handle_top + 8.0f, 2.0f,
                                   std::max(0.0f, bounds_.size.y - handle_top - 8.0f)}, t.accent);
        ::xel::ui::paint::triangle(list, {head - 5.0f, handle_top}, {head + 5.0f, handle_top},
                            {head, handle_top + 9.0f}, t.accent);
        if (scrubbing_ && atlas != nullptr) {
            const std::string label = std::format("{:.2f}s", playhead_);
            const float w = atlas->measure_width(label, small_size) + 10.0f;
            const float x = std::clamp(head + 7.0f, left, std::max(left, left + area - w));
            graphics::draw_rounded_rect(list, {x, bounds_.pos.y + 4.0f, w, 16.0f},
                                        corner_radius(t.radius_small), t.accent);
            atlas->append_text(list, x + 5.0f, bounds_.pos.y + 5.0f, small_size, label,
                               t.accent_on);
        }
    }

    if (box_selecting_) {
        const float x0 = std::min(box_start_.x, box_end_.x);
        const float x1 = std::max(box_start_.x, box_end_.x);
        const float y0 = std::min(box_start_.y, box_end_.y);
        const float y1 = std::max(box_start_.y, box_end_.y);

        graphics::draw_rect(list, {x0, y0, x1 - x0, y1 - y0},
                            glm::vec4{t.accent.r, t.accent.g, t.accent.b, 0.15f});
        graphics::draw_rect(list, {x0, y0, x1 - x0, 1.0f}, t.accent);
        graphics::draw_rect(list, {x0, y1 - 1.0f, x1 - x0, 1.0f}, t.accent);
        graphics::draw_rect(list, {x0, y0, 1.0f, y1 - y0}, t.accent);
        graphics::draw_rect(list, {x1 - 1.0f, y0, 1.0f, y1 - y0}, t.accent);
    }

    list.pop_clip();
}

// 菱形关键帧已在匿名命名空间定义

TimelineView::KeyHit TimelineView::hit_key(glm::vec2 pos) const
{
    if (timeline_ == nullptr) return {};
    const auto row = row_at(pos);
    if (!row.has_value() || row->header) return {};

    const auto& tracks = timeline_->tracks();
    if (row->track < 0 || row->track >= static_cast<int>(tracks.size())) return {};

    for (const model::Keyframe& key : tracks[static_cast<std::size_t>(row->track)].keys()) {
        if (std::fabs(pos.x - x_at_time(key.time)) <= 8.0f) {
            return {row->track, key.time};
        }
    }
    return {};
}

bool TimelineView::modifiers_extend() const
{
    const UIContext* ctx = context();
    if (ctx == nullptr) return false;
    return event::has_modifier(ctx->modifiers, event::Modifier::Shift)
        || event::has_modifier(ctx->modifiers, event::Modifier::Control);
}

bool TimelineView::is_selected(int track, float time) const
{
    for (const KeyRef& ref : selection_) {
        if (ref.track == track && std::fabs(ref.time - time) < 1.0e-4f) return true;
    }
    return false;
}

float TimelineView::snap_time(float seconds) const
{
    if (!snap_ || timeline_ == nullptr) return seconds;
    constexpr float kSnapPixels = 6.0f;
    const float tolerance = kSnapPixels / pps_;

    // 先吸附整秒 再吸附其它关键帧
    const float nearest_second = std::round(seconds);
    if (std::fabs(seconds - nearest_second) <= tolerance) return nearest_second;

    float best = seconds;
    float best_distance = tolerance;
    for (const model::Track& track : timeline_->tracks()) {
        for (const model::Keyframe& key : track.keys()) {
            const float distance = std::fabs(key.time - seconds);
            if (distance < best_distance) {
                best_distance = distance;
                best = key.time;
            }
        }
    }
    return best;
}

void TimelineView::capture_drag_origins()
{
    drag_origins_.clear();
    if (timeline_ == nullptr) return;
    const auto& tracks = timeline_->tracks();
    for (const KeyRef& ref : selection_) {
        if (ref.track < 0 || ref.track >= static_cast<int>(tracks.size())) continue;
        drag_origins_.push_back(DragOrigin{ref.track, ref.time, ref.time});
    }
}

void TimelineView::collect_box_selection()
{
    if (timeline_ == nullptr) return;

    const float x0 = std::min(box_start_.x, box_end_.x);
    const float x1 = std::max(box_start_.x, box_end_.x);
    const float y0 = std::min(box_start_.y, box_end_.y);
    const float y1 = std::max(box_start_.y, box_end_.y);

    const auto& tracks = timeline_->tracks();
    for (const Row& row : rows()) {
        if (row.header) continue;
        if (row.track < 0 || row.track >= static_cast<int>(tracks.size())) continue;
        if (row.y + row.height < y0 || row.y > y1) continue;
        for (const model::Keyframe& key : tracks[static_cast<std::size_t>(row.track)].keys()) {
            const float x = x_at_time(key.time);
            const float y = row.y + row.height * 0.5f;
            if (x >= x0 && x <= x1 && y >= y0 && y <= y1) {
                if (!is_selected(row.track, key.time)) {
                    selection_.push_back(KeyRef{row.track, key.time});
                }
            }
        }
    }

    if (!selection_.empty()) {
        selected_track_ = selection_.front().track;
        selected_time_ = selection_.front().time;
    }
    notify_selection_changed();
}

void TimelineView::emit_remove(const std::vector<KeyRef>& refs)
{
    if (refs.empty()) return;
    if (remove_keys_) {
        remove_keys_(refs);
        return;
    }
    for (const KeyRef& ref : refs) {
        if (remove_key_) remove_key_(ref.track, ref.time);
    }
}

bool TimelineView::on_mouse_down(glm::vec2 pos, int button)
{
    if (button != 0) return false;

    // 标尺优先：滚动时行可能盖到标尺区域
    if (pos.y < bounds_.pos.y + ruler_height()) {
        if (pos.x < track_left()) return false;
        scrubbing_ = true;
        playhead_ = std::clamp(time_at_x(pos.x), 0.0f,
                               timeline_ != nullptr ? timeline_->duration() : 5.0f);
        if (on_seek_) on_seek_(playhead_);
        return true;
    }

    const auto row = row_at(pos);
    if (row.has_value() && row->header) {
        selected_node_ = row->node;
        toggle_collapsed(row->node);
        return true;
    }

    if (pos.x < track_left()) {
        if (row.has_value() && !row->header) {
            selected_track_ = row->track;
            selected_time_ = 0.0f;
            selected_node_ = row->node;
            return true;
        }
        return false;
    }

    const bool extend = modifiers_extend();
    const KeyHit hit = hit_key(pos);
    if (hit.valid()) {
        if (extend) {
            const auto it = std::find_if(selection_.begin(), selection_.end(),
                                         [&](const KeyRef& ref) {
                                             return ref.track == hit.track
                                                 && std::fabs(ref.time - hit.time) < 1.0e-4f;
                                         });
            if (it != selection_.end()) selection_.erase(it);
            else selection_.push_back(KeyRef{hit.track, hit.time});
            selected_track_ = hit.track;
            selected_time_ = hit.time;
            notify_selection_changed();
            return true;
        }

        if (!is_selected(hit.track, hit.time)) {
            selection_.clear();
            selection_.push_back(KeyRef{hit.track, hit.time});
        }
        selected_track_ = hit.track;
        selected_time_ = hit.time;
        notify_selection_changed();
        input.dragging = true;
        primary_origin_ = hit.time;
        drag_start_time_ = time_at_x(pos.x);
        capture_drag_origins();
        if (move_begin_) move_begin_();
        return true;
    }

    // 轨道空白：框选（Shift/Ctrl 保留已有选择）
    box_selecting_ = true;
    box_start_ = pos;
    box_end_ = pos;
    if (!extend) selection_.clear();
    selected_track_ = -1;
    notify_selection_changed();
    return true;
}

bool TimelineView::on_mouse_move(glm::vec2 pos)
{
    if (scrubbing_) {
        playhead_ = std::clamp(time_at_x(pos.x), 0.0f,
                               timeline_ != nullptr ? timeline_->duration() : 5.0f);
        if (on_seek_) on_seek_(playhead_);
        return true;
    }

    if (box_selecting_) {
        box_end_ = pos;
        return true;
    }

    if (!input.dragging || timeline_ == nullptr || drag_origins_.empty()) return false;

    const float duration = timeline_->duration();
    float delta = time_at_x(pos.x) - drag_start_time_;
    delta = snap_time(primary_origin_ + delta) - primary_origin_;

    auto& tracks = timeline_->tracks();

    // 防碰撞：向右拖时先移时间大的 向左拖时先移时间小的
    std::vector<DragOrigin*> ordered;
    ordered.reserve(drag_origins_.size());
    for (DragOrigin& entry : drag_origins_) ordered.push_back(&entry);
    if (delta >= 0.0f) {
        std::sort(ordered.begin(), ordered.end(),
                  [](const DragOrigin* a, const DragOrigin* b) { return a->origin > b->origin; });
    } else {
        std::sort(ordered.begin(), ordered.end(),
                  [](const DragOrigin* a, const DragOrigin* b) { return a->origin < b->origin; });
    }

    for (DragOrigin* entry : ordered) {
        if (entry->track < 0 || entry->track >= static_cast<int>(tracks.size())) continue;
        const float next = std::clamp(entry->origin + delta, 0.0f, duration);
        model::Track& track = tracks[static_cast<std::size_t>(entry->track)];
        if (track.set_key_time(entry->current, next)) entry->current = next;
    }
    selected_time_ = std::clamp(primary_origin_ + delta, 0.0f, duration);
    for (std::size_t i = 0; i < selection_.size() && i < drag_origins_.size(); ++i) {
        selection_[i].time = drag_origins_[i].current;
    }

    if (on_key_moved_) on_key_moved_();
    return true;
}

bool TimelineView::on_mouse_up(glm::vec2, int)
{
    const bool handled = input.dragging || scrubbing_ || box_selecting_;
    if (box_selecting_) {
        box_selecting_ = false;
        collect_box_selection();
    }

    if (input.dragging) {
        std::vector<KeyMove> moves;
        for (const DragOrigin& entry : drag_origins_) {
            if (std::fabs(entry.current - entry.origin) > 1.0e-4f) {
                moves.push_back(KeyMove{entry.track, entry.origin, entry.current});
            }
        }
        if (!moves.empty() && move_end_) {
            move_end_(moves);
        } else if (moves.empty() && move_cancel_) {
            move_cancel_();
        }
    }

    input.dragging = false;
    scrubbing_ = false;
    drag_origins_.clear();
    return handled;
}

bool TimelineView::on_right_click(glm::vec2 pos)
{
    if (!on_context_menu_) return false;
    if (timeline_ == nullptr || pos.x < track_left()) return false;

    // 右键命中关键帧：先把它（或当前选择）作为菜单对象
    const KeyHit hit = hit_key(pos);
    if (hit.valid()) {
        if (!is_selected(hit.track, hit.time)) {
            selection_.clear();
            selection_.push_back(KeyRef{hit.track, hit.time});
        }
        selected_track_ = hit.track;
        selected_time_ = hit.time;
    } else {
        // 点在轨道空白：不删帧 菜单只给「这里能做什么」
        selection_.clear();
        selected_track_ = -1;
    }
    notify_selection_changed();

    on_context_menu_(pos, hit.valid(), selection_.size());
    return true;
}

bool TimelineView::on_double_click(glm::vec2 pos, int button)
{
    if (button != 0 || timeline_ == nullptr || pos.x < track_left()) return false;

    const KeyHit hit = hit_key(pos);
    if (hit.valid()) {
        auto& tracks = timeline_->tracks();
        auto& track = tracks[static_cast<std::size_t>(hit.track)];
        const model::Easing* current = nullptr;
        for (const model::Keyframe& key : track.keys()) {
            if (key.time == hit.time) {
                current = &key.easing;
                break;
            }
        }
        if (current == nullptr) return false;

        const model::Easing from = *current;
        const model::Easing to = next_easing(from);
        if (cycle_easing_) cycle_easing_(hit.track, hit.time, from, to);
        return true;
    }

    const auto row = row_at(pos);
    if (!row.has_value() || row->header) return false;

    const float duration = timeline_->duration();
    const float time = std::clamp(time_at_x(pos.x), 0.0f, duration);
    if (add_key_) add_key_(row->track, time);
    return true;
}

bool TimelineView::on_scroll(glm::vec2 pos, glm::vec2 delta)
{
    if (!bounds_.contains(pos) || std::fabs(delta.y) < 1.0e-4f) return false;

    const event::Modifier mods =
        context() != nullptr ? context()->modifiers : event::Modifier::None;

    if (event::has_modifier(mods, event::Modifier::Control)) {
        const float anchor = time_at_x(pos.x);
        pps_ = std::clamp(pps_ * std::pow(1.15f, delta.y), 10.0f, 1200.0f);
        clamp_scroll();
        scroll_h_.jump_to(track_left() + 8.0f + anchor * pps_ - pos.x);
        mark_layout_dirty();
        return true;
    }
    if (event::has_modifier(mods, event::Modifier::Shift)) {
        clamp_scroll();
        scroll_h_.set_steps(40.0f, 40.0f);
        scroll_h_.scroll_by(-delta.y * 40.0f, true);
        mark_layout_dirty();
        return true;
    }

    clamp_scroll();
    scroll_v_.set_steps(30.0f, 30.0f);
    scroll_v_.scroll_by(-delta.y * 30.0f, true);
    mark_layout_dirty();
    return true;
}

bool TimelineView::on_key_down(event::KeyCode key, event::Modifier)
{
    if (key != event::KeyCode::Delete || selection_.empty()) return false;

    const std::vector<KeyRef> refs = selection_;
    emit_remove(refs);
    selection_.clear();
    selected_track_ = -1;
    notify_selection_changed();
    return true;
}
} // namespace xel::ui
