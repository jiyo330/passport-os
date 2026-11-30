#include "apps/pokemon/app_pokemon.h"
#include "apps/pokemon/pokemon_core.h"
#include "apps/pokemon/pokemon_sprites.h"
#include "apps/xiaozhi/app_xiaozhi.h"
#include "apps/xiaozhi/xiaozhi_protocol.h"
#include "bsp_battery.h"
#include "bsp_display.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "fonts/app_fonts.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "launcher/app_registry.h"
#include "lvgl.h"
#include "ui_pixel.h"

#include <atomic>
#include <cstdio>
#include <cstring>

namespace {

constexpr char kTag[] = "app_pokemon";
constexpr uint32_t kTickMs = 100;

enum class Page {
    Select = 0,
    Battle,
};

struct VoiceBridgeCache {
    int state = static_cast<int>(xiaozhi::State::Disconnected);
    char status[64] = {};
    char caption[128] = {};
    uint32_t seq = 0;
};

portMUX_TYPE s_voice_lock = portMUX_INITIALIZER_UNLOCKED;
VoiceBridgeCache s_voice_cache{};

std::atomic<bool> s_active{false};
bool s_stopping = false;
bool s_xiaozhi_started = false;
Page s_page = Page::Select;
int s_selected_idx = 0;

lv_timer_t *s_timer = nullptr;
lv_obj_t *s_screen = nullptr;
ui_pixel_battery_t s_battery{};
int64_t s_battery_us = 0;

// 选人页控件
lv_obj_t *s_sel_index_lbl = nullptr;
lv_obj_t *s_sel_sprite = nullptr;
lv_obj_t *s_sel_name_lbl = nullptr;
lv_obj_t *s_sel_type_badge = nullptr;
lv_obj_t *s_sel_type_lbl = nullptr;
lv_obj_t *s_sel_stats_lbl = nullptr;
lv_obj_t *s_sel_move_lbl[4] = {};
lv_obj_t *s_sel_voice_lbl = nullptr;

// 战斗页控件
lv_obj_t *s_ai_name_lbl = nullptr;
lv_obj_t *s_ai_type_badge = nullptr;
lv_obj_t *s_ai_type_lbl = nullptr;
lv_obj_t *s_ai_hp_bar = nullptr;
lv_obj_t *s_ai_hp_lbl = nullptr;
lv_obj_t *s_ai_sprite = nullptr;

lv_obj_t *s_pl_name_lbl = nullptr;
lv_obj_t *s_pl_type_badge = nullptr;
lv_obj_t *s_pl_type_lbl = nullptr;
lv_obj_t *s_pl_hp_bar = nullptr;
lv_obj_t *s_pl_hp_lbl = nullptr;
lv_obj_t *s_pl_sprite = nullptr;

lv_obj_t *s_btl_move_lbl[4] = {};
lv_obj_t *s_btl_status_lbl = nullptr;
lv_obj_t *s_btl_msg_lbl = nullptr;

// 同步缓存，避免无效重绘
uint32_t s_last_battle_rev = 0;
uint32_t s_last_voice_seq = 0;
uint32_t s_last_ai_hit = 0;
uint32_t s_last_pl_hit = 0;
int s_ai_flash_ticks = 0;
int s_pl_flash_ticks = 0;
int s_sel_sprite_idx = 0;
int s_ai_sprite_id = 1;
pkm_type_t s_ai_sprite_type = PKM_TYPE_FIRE;
int s_pl_sprite_id = 0;
pkm_type_t s_pl_sprite_type = PKM_TYPE_ELECTRIC;

void reset_voice_cache() {
    taskENTER_CRITICAL(&s_voice_lock);
    s_voice_cache.state = static_cast<int>(xiaozhi::State::Disconnected);
    std::snprintf(s_voice_cache.status, sizeof(s_voice_cache.status), "正在连接小智…");
    s_voice_cache.caption[0] = '\0';
    s_voice_cache.seq++;
    taskEXIT_CRITICAL(&s_voice_lock);
}

void clear_voice_caption() {
    taskENTER_CRITICAL(&s_voice_lock);
    s_voice_cache.caption[0] = '\0';
    s_voice_cache.seq++;
    taskEXIT_CRITICAL(&s_voice_lock);
}

void delegate_on_state(int state) {
    taskENTER_CRITICAL(&s_voice_lock);
    s_voice_cache.state = state;
    s_voice_cache.seq++;
    taskEXIT_CRITICAL(&s_voice_lock);
}

void delegate_on_status(const char *text) {
    if (!text) return;
    taskENTER_CRITICAL(&s_voice_lock);
    std::snprintf(s_voice_cache.status, sizeof(s_voice_cache.status), "%s", text);
    s_voice_cache.seq++;
    taskEXIT_CRITICAL(&s_voice_lock);
}

void delegate_on_user_text(const char *text) {
    if (!text || !text[0]) return;
    taskENTER_CRITICAL(&s_voice_lock);
    std::snprintf(s_voice_cache.caption, sizeof(s_voice_cache.caption), "你：%s", text);
    s_voice_cache.seq++;
    taskEXIT_CRITICAL(&s_voice_lock);
}

void delegate_on_ai_text(const char *text) {
    if (!text || !text[0]) return;
    taskENTER_CRITICAL(&s_voice_lock);
    std::snprintf(s_voice_cache.caption, sizeof(s_voice_cache.caption), "%s", text);
    s_voice_cache.seq++;
    taskEXIT_CRITICAL(&s_voice_lock);
}

void delegate_on_volume(unsigned vol) {
    taskENTER_CRITICAL(&s_voice_lock);
    std::snprintf(s_voice_cache.status, sizeof(s_voice_cache.status), "音量 %u%%", vol);
    s_voice_cache.seq++;
    taskEXIT_CRITICAL(&s_voice_lock);
}

const xiaozhi_ui_delegate_t kXiaozhiDelegate = {
    .on_state = delegate_on_state,
    .on_status = delegate_on_status,
    .on_user_text = delegate_on_user_text,
    .on_ai_text = delegate_on_ai_text,
    .on_volume = delegate_on_volume,
};

struct SpriteDrawCfg {
    int sprite_id;
    pkm_type_t type;
    int pixel_size;
    bool hit_flash;
};

void draw_sprite(lv_layer_t *layer, const lv_area_t &box, const SpriteDrawCfg &cfg) {
    const pkm_sprite_t *sp = nullptr;
    if (cfg.sprite_id >= 0 && cfg.sprite_id < PKM_SPECIES_COUNT) {
        sp = &kPokemonSprites[cfg.sprite_id];
    } else {
        const int t = static_cast<int>(cfg.type);
        sp = &kTypeSprites[(t >= 0 && t < PKM_TYPE_COUNT) ? t : 0];
    }
    const lv_area_t clip = layer->_clip_area;

    lv_draw_rect_dsc_t paint;
    lv_draw_rect_dsc_init(&paint);
    paint.bg_opa = LV_OPA_COVER;

    for (int r = 0; r < 16; ++r) {
        const int32_t y1 = box.y1 + r * cfg.pixel_size;
        const int32_t y2 = y1 + cfg.pixel_size - 1;
        if (y1 > clip.y2) break;
        if (y2 < clip.y1) continue;

        const char *row = sp->rows[r];
        for (int c = 0; c < 16; ++c) {
            const char ch = row[c];
            if (ch < '1' || ch > '6') continue;
            const int32_t x1 = box.x1 + c * cfg.pixel_size;
            const int32_t x2 = x1 + cfg.pixel_size - 1;
            if (x1 > clip.x2 || x2 < clip.x1) continue;

            const uint32_t color = cfg.hit_flash ? 0xEF4444 : sp->palette[ch - '0'];
            paint.bg_color = lv_color_hex(color);
            const lv_area_t px = {x1, y1, x2, y2};
            lv_draw_rect(layer, &paint, &px);
        }
    }
}

void on_draw_select_sprite(lv_event_t *event) {
    if (!s_sel_sprite) return;
    lv_area_t box;
    lv_obj_get_coords(s_sel_sprite, &box);
    const pkm_species_t *sp = pokemon_get_species(s_sel_sprite_idx);
    draw_sprite(lv_event_get_layer(event), box,
                {s_sel_sprite_idx, sp ? sp->type : PKM_TYPE_NORMAL, 4, false});
}

void on_draw_ai_sprite(lv_event_t *event) {
    if (!s_ai_sprite) return;
    lv_area_t box;
    lv_obj_get_coords(s_ai_sprite, &box);
    draw_sprite(lv_event_get_layer(event), box,
                {s_ai_sprite_id, s_ai_sprite_type, 3, s_ai_flash_ticks > 0});
}

void on_draw_pl_sprite(lv_event_t *event) {
    if (!s_pl_sprite) return;
    lv_area_t box;
    lv_obj_get_coords(s_pl_sprite, &box);
    draw_sprite(lv_event_get_layer(event), box,
                {s_pl_sprite_id, s_pl_sprite_type, 3, s_pl_flash_ticks > 0});
}

lv_obj_t *make_card(lv_obj_t *parent, int x, int y, int w, int h, uint32_t bg, uint32_t border) {
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_radius(o, 8, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(bg), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(o, 1, 0);
    lv_obj_set_style_border_color(o, lv_color_hex(border), 0);
    lv_obj_set_style_pad_all(o, 0, 0);
    return o;
}

uint32_t hp_color(int hp, int max_hp) {
    if (max_hp <= 0) return 0x22C55E;
    const int pct = hp * 100 / max_hp;
    if (pct > 50) return 0x22C55E;
    if (pct > 20) return 0xF59E0B;
    return 0xEF4444;
}

void clear_ui_pointers() {
    s_sel_index_lbl = s_sel_sprite = s_sel_name_lbl = s_sel_type_badge = nullptr;
    s_sel_type_lbl = s_sel_stats_lbl = s_sel_voice_lbl = nullptr;
    for (auto *&l : s_sel_move_lbl) l = nullptr;
    s_ai_name_lbl = s_ai_type_badge = s_ai_type_lbl = s_ai_hp_bar = s_ai_hp_lbl = s_ai_sprite = nullptr;
    s_pl_name_lbl = s_pl_type_badge = s_pl_type_lbl = s_pl_hp_bar = s_pl_hp_lbl = s_pl_sprite = nullptr;
    for (auto *&l : s_btl_move_lbl) l = nullptr;
    s_btl_status_lbl = s_btl_msg_lbl = nullptr;
}

void update_select_voice_ui(bool force) {
    if (s_page != Page::Select || !s_sel_voice_lbl) return;
    VoiceBridgeCache vc{};
    taskENTER_CRITICAL(&s_voice_lock);
    vc = s_voice_cache;
    taskEXIT_CRITICAL(&s_voice_lock);
    if (!force && vc.seq == s_last_voice_seq) return;
    s_last_voice_seq = vc.seq;

    const char *line = vc.status;
    uint32_t color = UI_ACCENT;
    const auto vst = static_cast<xiaozhi::State>(vc.state);
    switch (vst) {
        case xiaozhi::State::Idle:
            line = "确定出战 · 双击语音选";
            color = 0x22C55E;
            break;
        case xiaozhi::State::Listening:
            line = "聆听中…直接喊精灵名";
            color = 0x38BDF8;
            break;
        case xiaozhi::State::Thinking:
            line = "小智识别精灵中…";
            color = 0xF59E0B;
            break;
        case xiaozhi::State::Speaking:
            line = "小智播报中…";
            color = 0xA855F7;
            break;
        default:
            if (!line[0]) line = "正在连接小智…";
            break;
    }
    ui_pixel_text_color(s_sel_voice_lbl, color);
    ui_pixel_label_set_text(s_sel_voice_lbl, line);
}

void update_select_ui() {
    const pkm_species_t *sp = pokemon_get_species(s_selected_idx);
    if (!sp || !s_sel_name_lbl) return;
    s_sel_sprite_idx = s_selected_idx;

    char buf[48];
    std::snprintf(buf, sizeof(buf), "%d/%d", s_selected_idx + 1, PKM_SPECIES_COUNT);
    ui_pixel_label_set_text(s_sel_index_lbl, buf);
    ui_pixel_label_set_text(s_sel_name_lbl, sp->name);

    ui_pixel_bg_color(s_sel_type_badge, pokemon_type_color(sp->type));
    ui_pixel_label_set_text(s_sel_type_lbl, pokemon_type_name(sp->type));

    std::snprintf(buf, sizeof(buf), "HP %d  攻 %d  速 %d", sp->max_hp, sp->atk, sp->spd);
    ui_pixel_label_set_text(s_sel_stats_lbl, buf);

    for (int i = 0; i < PKM_MOVE_COUNT; ++i) {
        if (s_sel_move_lbl[i]) ui_pixel_label_set_text(s_sel_move_lbl[i], sp->moves[i].name);
    }
    if (s_sel_sprite) lv_obj_invalidate(s_sel_sprite);
}

void build_select_ui() {
    if (s_screen) {
        lv_obj_delete(s_screen);
        s_screen = nullptr;
    }
    clear_ui_pointers();
    s_page = Page::Select;
    s_last_voice_seq = 0;

    s_screen = lv_obj_create(nullptr);
    ui_pixel_background(s_screen);

    lv_obj_t *title = ui_pixel_label(s_screen, "选择宝可梦", &buddy_font_16, UI_TEXT);
    lv_obj_set_pos(title, 14, 10);
    s_sel_index_lbl = ui_pixel_label(s_screen, "1/12", &buddy_font_16, UI_TEXT_DIM);
    lv_obj_set_pos(s_sel_index_lbl, 104, 10);
    s_battery = ui_pixel_battery_create(s_screen, UI_STATUS_BATTERY_X, 11, UI_TEXT, &buddy_font_16);
    ui_pixel_battery_set(&s_battery, bsp_battery_soc());

    lv_obj_t *card = make_card(s_screen, 12, 34, 216, 138, UI_SURFACE, UI_BORDER);
    s_sel_sprite = lv_obj_create(card);
    lv_obj_remove_style_all(s_sel_sprite);
    lv_obj_set_pos(s_sel_sprite, 76, 8);
    lv_obj_set_size(s_sel_sprite, 64, 64);
    lv_obj_add_event_cb(s_sel_sprite, on_draw_select_sprite, LV_EVENT_DRAW_MAIN_END, nullptr);

    s_sel_name_lbl = ui_pixel_label(card, "", &buddy_font_16, UI_TEXT);
    lv_obj_set_pos(s_sel_name_lbl, 14, 80);

    s_sel_type_badge = make_card(card, 144, 78, 58, 22, 0xEAB308, 0xEAB308);
    s_sel_type_lbl = ui_pixel_label(s_sel_type_badge, "", &buddy_font_16, 0xFFFFFF);
    lv_obj_set_width(s_sel_type_lbl, 56);
    lv_obj_set_style_text_align(s_sel_type_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_sel_type_lbl, LV_ALIGN_CENTER, 0, 0);

    s_sel_stats_lbl = ui_pixel_label(card, "", &buddy_font_16, UI_TEXT_DIM);
    lv_obj_set_pos(s_sel_stats_lbl, 14, 108);

    for (int i = 0; i < PKM_MOVE_COUNT; ++i) {
        const int col = i % 2;
        const int row = i / 2;
        lv_obj_t *m = make_card(s_screen, 12 + col * 111, 178 + row * 36, 105, 30, UI_SURFACE, UI_BORDER);
        s_sel_move_lbl[i] = ui_pixel_label(m, "", &buddy_font_16, UI_TEXT);
        lv_obj_set_width(s_sel_move_lbl[i], 99);
        lv_obj_set_style_text_align(s_sel_move_lbl[i], LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_align(s_sel_move_lbl[i], LV_ALIGN_CENTER, 0, 0);
    }

    lv_obj_t *voice_bar = make_card(s_screen, 12, 252, 216, 30, UI_SURFACE, UI_BORDER);
    s_sel_voice_lbl = ui_pixel_label(voice_bar, "", &buddy_font_16, UI_ACCENT);
    lv_obj_set_width(s_sel_voice_lbl, 204);
    lv_obj_set_style_text_align(s_sel_voice_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(s_sel_voice_lbl, LV_LABEL_LONG_DOT);
    lv_obj_align(s_sel_voice_lbl, LV_ALIGN_CENTER, 0, 0);

    lv_obj_t *tip = ui_pixel_label(s_screen, "上下图鉴 · 长按返回", &buddy_font_16, UI_TEXT_DIM);
    lv_obj_set_width(tip, 216);
    lv_obj_set_style_text_align(tip, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(tip, 12, 290);

    update_select_ui();
    update_select_voice_ui(true);
    lv_screen_load(s_screen);
}

void update_battle_ui(bool force) {
    if (s_page != Page::Battle || !s_ai_name_lbl) return;

    pkm_battle_state_t st{};
    pokemon_get_state(&st);

    VoiceBridgeCache vc{};
    taskENTER_CRITICAL(&s_voice_lock);
    vc = s_voice_cache;
    taskEXIT_CRITICAL(&s_voice_lock);

    const bool battle_changed = force || st.revision != s_last_battle_rev;
    const bool voice_changed = force || vc.seq != s_last_voice_seq;

    if (battle_changed) {
        s_last_battle_rev = st.revision;
        if (st.ai_hit_seq != s_last_ai_hit) {
            s_last_ai_hit = st.ai_hit_seq;
            s_ai_flash_ticks = 3;
        }
        if (st.player_hit_seq != s_last_pl_hit) {
            s_last_pl_hit = st.player_hit_seq;
            s_pl_flash_ticks = 3;
        }

        s_ai_sprite_id = st.ai.sprite_id;
        s_ai_sprite_type = st.ai.type;
        s_pl_sprite_id = st.player.sprite_id;
        s_pl_sprite_type = st.player.type;

        char buf[64];
        ui_pixel_label_set_text(s_ai_name_lbl, st.ai.name);
        ui_pixel_bg_color(s_ai_type_badge, pokemon_type_color(st.ai.type));
        ui_pixel_label_set_text(s_ai_type_lbl, pokemon_type_name(st.ai.type));
        lv_bar_set_range(s_ai_hp_bar, 0, st.ai.max_hp > 0 ? st.ai.max_hp : 1);
        lv_bar_set_value(s_ai_hp_bar, st.ai.hp, LV_ANIM_OFF);
        lv_obj_set_style_bg_color(s_ai_hp_bar, lv_color_hex(hp_color(st.ai.hp, st.ai.max_hp)), LV_PART_INDICATOR);
        std::snprintf(buf, sizeof(buf), "对手 HP %d/%d", st.ai.hp, st.ai.max_hp);
        ui_pixel_label_set_text(s_ai_hp_lbl, buf);

        ui_pixel_label_set_text(s_pl_name_lbl, st.player.name);
        ui_pixel_bg_color(s_pl_type_badge, pokemon_type_color(st.player.type));
        ui_pixel_label_set_text(s_pl_type_lbl, pokemon_type_name(st.player.type));
        lv_bar_set_range(s_pl_hp_bar, 0, st.player.max_hp > 0 ? st.player.max_hp : 1);
        lv_bar_set_value(s_pl_hp_bar, st.player.hp, LV_ANIM_OFF);
        lv_obj_set_style_bg_color(s_pl_hp_bar, lv_color_hex(hp_color(st.player.hp, st.player.max_hp)), LV_PART_INDICATOR);
        std::snprintf(buf, sizeof(buf), "我方 HP %d/%d", st.player.hp, st.player.max_hp);
        ui_pixel_label_set_text(s_pl_hp_lbl, buf);

        for (int i = 0; i < PKM_MOVE_COUNT; ++i) {
            if (s_btl_move_lbl[i]) ui_pixel_label_set_text(s_btl_move_lbl[i], st.player.moves[i].name);
        }
        if (s_ai_sprite) lv_obj_invalidate(s_ai_sprite);
        if (s_pl_sprite) lv_obj_invalidate(s_pl_sprite);
    }

    if (battle_changed || voice_changed) {
        s_last_voice_seq = vc.seq;
        const char *status_line = vc.status;
        uint32_t status_color = UI_ACCENT;

        if (st.finished) {
            status_line = st.winner == 1 ? "胜利！按确定再来一局" : "惜败！按确定再来一局";
            status_color = st.winner == 1 ? 0x22C55E : 0xEF4444;
        } else {
            const auto vst = static_cast<xiaozhi::State>(vc.state);
            switch (vst) {
                case xiaozhi::State::Idle:
                    status_line = "按确定键喊出技能";
                    status_color = 0x22C55E;
                    break;
                case xiaozhi::State::Listening:
                    status_line = "聆听中…请喊技能";
                    status_color = 0x38BDF8;
                    break;
                case xiaozhi::State::Thinking:
                    status_line = "小智思考中…";
                    status_color = 0xF59E0B;
                    break;
                case xiaozhi::State::Speaking:
                    status_line = "小智播报战况中…";
                    status_color = 0xA855F7;
                    break;
                default:
                    if (!status_line[0]) status_line = "正在连接小智…";
                    break;
            }
        }
        ui_pixel_text_color(s_btl_status_lbl, status_color);
        ui_pixel_label_set_text(s_btl_status_lbl, status_line);

        const char *msg = st.round > 0 ? st.last_summary : (vc.caption[0] ? vc.caption : st.last_summary);
        ui_pixel_label_set_text(s_btl_msg_lbl, msg);
    }
}

void build_battle_ui() {
    if (s_screen) {
        lv_obj_delete(s_screen);
        s_screen = nullptr;
    }
    clear_ui_pointers();
    s_page = Page::Battle;
    s_last_battle_rev = 0;
    s_last_voice_seq = 0;
    s_last_ai_hit = 0;
    s_last_pl_hit = 0;
    s_ai_flash_ticks = 0;
    s_pl_flash_ticks = 0;

    s_screen = lv_obj_create(nullptr);
    ui_pixel_background(s_screen);

    // 1. 对手区 (小智方)
    lv_obj_t *ai_card = make_card(s_screen, 12, 8, 216, 82, UI_SURFACE, UI_BORDER);
    s_ai_name_lbl = ui_pixel_label(ai_card, "", &buddy_font_16, UI_TEXT);
    lv_obj_set_pos(s_ai_name_lbl, 10, 8);
    lv_obj_set_width(s_ai_name_lbl, 86);
    lv_label_set_long_mode(s_ai_name_lbl, LV_LABEL_LONG_DOT);

    s_ai_type_badge = make_card(ai_card, 98, 7, 56, 20, 0x64748B, 0x64748B);
    s_ai_type_lbl = ui_pixel_label(s_ai_type_badge, "", &buddy_font_16, 0xFFFFFF);
    lv_obj_set_width(s_ai_type_lbl, 54);
    lv_obj_set_style_text_align(s_ai_type_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_ai_type_lbl, LV_ALIGN_CENTER, 0, 0);

    s_ai_hp_bar = lv_bar_create(ai_card);
    lv_obj_set_pos(s_ai_hp_bar, 10, 34);
    lv_obj_set_size(s_ai_hp_bar, 144, 10);
    lv_obj_set_style_radius(s_ai_hp_bar, 4, LV_PART_MAIN);
    lv_obj_set_style_radius(s_ai_hp_bar, 4, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s_ai_hp_bar, lv_color_hex(UI_SURFACE_ALT), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_ai_hp_bar, LV_OPA_COVER, LV_PART_MAIN);

    s_ai_hp_lbl = ui_pixel_label(ai_card, "", &buddy_font_16, UI_TEXT_DIM);
    lv_obj_set_pos(s_ai_hp_lbl, 10, 50);

    s_ai_sprite = lv_obj_create(ai_card);
    lv_obj_remove_style_all(s_ai_sprite);
    lv_obj_set_pos(s_ai_sprite, 160, 16);
    lv_obj_set_size(s_ai_sprite, 48, 48);
    lv_obj_add_event_cb(s_ai_sprite, on_draw_ai_sprite, LV_EVENT_DRAW_MAIN_END, nullptr);

    // 2. 我方区 (玩家方)
    lv_obj_t *pl_card = make_card(s_screen, 12, 96, 216, 82, UI_SURFACE, UI_BORDER);
    s_pl_sprite = lv_obj_create(pl_card);
    lv_obj_remove_style_all(s_pl_sprite);
    lv_obj_set_pos(s_pl_sprite, 8, 16);
    lv_obj_set_size(s_pl_sprite, 48, 48);
    lv_obj_add_event_cb(s_pl_sprite, on_draw_pl_sprite, LV_EVENT_DRAW_MAIN_END, nullptr);

    s_pl_name_lbl = ui_pixel_label(pl_card, "", &buddy_font_16, UI_TEXT);
    lv_obj_set_pos(s_pl_name_lbl, 62, 8);
    lv_obj_set_width(s_pl_name_lbl, 86);
    lv_label_set_long_mode(s_pl_name_lbl, LV_LABEL_LONG_DOT);

    s_pl_type_badge = make_card(pl_card, 150, 7, 56, 20, 0x64748B, 0x64748B);
    s_pl_type_lbl = ui_pixel_label(s_pl_type_badge, "", &buddy_font_16, 0xFFFFFF);
    lv_obj_set_width(s_pl_type_lbl, 54);
    lv_obj_set_style_text_align(s_pl_type_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_pl_type_lbl, LV_ALIGN_CENTER, 0, 0);

    s_pl_hp_bar = lv_bar_create(pl_card);
    lv_obj_set_pos(s_pl_hp_bar, 62, 34);
    lv_obj_set_size(s_pl_hp_bar, 144, 10);
    lv_obj_set_style_radius(s_pl_hp_bar, 4, LV_PART_MAIN);
    lv_obj_set_style_radius(s_pl_hp_bar, 4, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s_pl_hp_bar, lv_color_hex(UI_SURFACE_ALT), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_pl_hp_bar, LV_OPA_COVER, LV_PART_MAIN);

    s_pl_hp_lbl = ui_pixel_label(pl_card, "", &buddy_font_16, UI_TEXT_DIM);
    lv_obj_set_pos(s_pl_hp_lbl, 62, 50);

    // 3. 技能提示栏 (2x2)
    for (int i = 0; i < PKM_MOVE_COUNT; ++i) {
        const int col = i % 2;
        const int row = i / 2;
        lv_obj_t *m = make_card(s_screen, 12 + col * 111, 184 + row * 32, 105, 28, UI_SURFACE, UI_BORDER);
        s_btl_move_lbl[i] = ui_pixel_label(m, "", &buddy_font_16, UI_TEXT);
        lv_obj_set_width(s_btl_move_lbl[i], 99);
        lv_obj_set_style_text_align(s_btl_move_lbl[i], LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_long_mode(s_btl_move_lbl[i], LV_LABEL_LONG_DOT);
        lv_obj_align(s_btl_move_lbl[i], LV_ALIGN_CENTER, 0, 0);
    }

    // 4. 语音与战报栏
    lv_obj_t *msg_card = make_card(s_screen, 12, 252, 216, 60, UI_SURFACE, UI_BORDER);
    s_btl_status_lbl = ui_pixel_label(msg_card, "", &buddy_font_16, UI_ACCENT);
    lv_obj_set_pos(s_btl_status_lbl, 8, 4);
    lv_obj_set_width(s_btl_status_lbl, 200);
    lv_label_set_long_mode(s_btl_status_lbl, LV_LABEL_LONG_DOT);

    s_btl_msg_lbl = ui_pixel_label(msg_card, "", &buddy_font_16, UI_TEXT);
    lv_obj_set_pos(s_btl_msg_lbl, 8, 24);
    lv_obj_set_size(s_btl_msg_lbl, 200, 32);
    lv_label_set_long_mode(s_btl_msg_lbl, LV_LABEL_LONG_WRAP);

    update_battle_ui(true);
    lv_screen_load(s_screen);
}

void tick(lv_timer_t *) {
    if (!s_active.load()) return;
    if (!s_screen) {
        build_select_ui();
        return;
    }

    VoiceBridgeCache vc{};
    taskENTER_CRITICAL(&s_voice_lock);
    vc = s_voice_cache;
    taskEXIT_CRITICAL(&s_voice_lock);
    const auto vst = static_cast<xiaozhi::State>(vc.state);
    if (vst == xiaozhi::State::Listening || vst == xiaozhi::State::Thinking || vst == xiaozhi::State::Speaking) {
        app_registry_keep_awake();
    }

    if (s_page == Page::Select) {
        pkm_battle_state_t st{};
        pokemon_get_state(&st);
        if (st.active) {
            clear_voice_caption();
            build_battle_ui();
            return;
        }
        const int64_t now = esp_timer_get_time();
        if (now - s_battery_us >= 5000000) {
            ui_pixel_battery_set(&s_battery, bsp_battery_soc());
            s_battery_us = now;
        }
        update_select_voice_ui(false);
        return;
    }

    if (s_ai_flash_ticks > 0) {
        s_ai_flash_ticks--;
        if (s_ai_flash_ticks == 0 && s_ai_sprite) lv_obj_invalidate(s_ai_sprite);
    }
    if (s_pl_flash_ticks > 0) {
        s_pl_flash_ticks--;
        if (s_pl_flash_ticks == 0 && s_pl_sprite) lv_obj_invalidate(s_pl_sprite);
    }

    update_battle_ui(false);
}

} // namespace

extern "C" {

static void pokemon_init(void) {}

static void pokemon_start(void) {
    if (s_active.load()) return;
    s_stopping = false;
    s_page = Page::Select;
    s_battery_us = 0;
    s_active.store(true);
    pokemon_stop_battle();
    pokemon_set_preview(s_selected_idx);
    reset_voice_cache();

    bsp_lvgl_lock(-1);
    s_timer = lv_timer_create(tick, kTickMs, nullptr);
    bsp_lvgl_unlock();

    // 一进入选人页就启动小智并自动请求开麦，支持直接语音点将
    xiaozhi_app_set_ui_delegate(&kXiaozhiDelegate);
    xiaozhi_app_start();
    xiaozhi_app_request_conversation();
    s_xiaozhi_started = true;
    ESP_LOGI(kTag, "Pokemon battle started with auto voice selection");
}

static bool pokemon_prepare_stop(void) {
    s_stopping = true;
    xiaozhi_app_set_ui_delegate(nullptr);
    if (s_xiaozhi_started) {
        return xiaozhi_app_prepare_stop();
    }
    return true;
}

static void pokemon_stop(void) {
    if (!s_active.load()) return;
    s_active.store(false);

    if (s_timer) {
        bsp_lvgl_lock(-1);
        lv_timer_del(s_timer);
        s_timer = nullptr;
        bsp_lvgl_unlock();
    }

    xiaozhi_app_set_ui_delegate(nullptr);
    if (s_xiaozhi_started) {
        xiaozhi_app_stop();
        s_xiaozhi_started = false;
    }
    pokemon_stop_battle();

    bsp_lvgl_lock(-1);
    if (s_screen) {
        lv_obj_delete(s_screen);
        s_screen = nullptr;
    }
    clear_ui_pointers();
    bsp_lvgl_unlock();
    ESP_LOGI(kTag, "Pokemon battle stopped");
}

static void pokemon_on_key(uint8_t btn, app_btn_event_t event, uint16_t mv) {
    if (!s_active.load() || s_stopping || !s_screen) return;

    if (btn == BSP_BTN_OK && event == BTN_EVT_DOUBLE) {
        if (s_xiaozhi_started) {
            xiaozhi_app_request_conversation();
        }
        return;
    }
    if (event != BTN_EVT_CLICK) return;

    if (s_page == Page::Select) {
        if (btn == BSP_BTN_UP) {
            s_selected_idx = (s_selected_idx + PKM_SPECIES_COUNT - 1) % PKM_SPECIES_COUNT;
            pokemon_set_preview(s_selected_idx);
            if (bsp_lvgl_lock(-1)) {
                update_select_ui();
                bsp_lvgl_unlock();
            }
        } else if (btn == BSP_BTN_DOWN) {
            s_selected_idx = (s_selected_idx + 1) % PKM_SPECIES_COUNT;
            pokemon_set_preview(s_selected_idx);
            if (bsp_lvgl_lock(-1)) {
                update_select_ui();
                bsp_lvgl_unlock();
            }
        } else if (btn == BSP_BTN_OK) {
            pokemon_start_battle(s_selected_idx);
            clear_voice_caption();
            if (bsp_lvgl_lock(-1)) {
                build_battle_ui();
                bsp_lvgl_unlock();
            }
        }
        return;
    }

    // Battle 页
    pkm_battle_state_t st{};
    pokemon_get_state(&st);
    if (st.finished && btn == BSP_BTN_OK) {
        pokemon_stop_battle();
        pokemon_set_preview(s_selected_idx);
        clear_voice_caption();
        if (bsp_lvgl_lock(-1)) {
            build_select_ui();
            bsp_lvgl_unlock();
        }
        if (s_xiaozhi_started) {
            xiaozhi_app_request_conversation();
        }
        return;
    }

    if (s_xiaozhi_started) {
        xiaozhi_app_on_key(btn, event, mv);
    }
}

const passport_app_t g_pokemon_app = {
    .id = APP_ID_POKEMON,
    .name = "精灵对战",
    .en_name = "POKEMON",
    .desc = "语音喊出全世代宝可梦\n18系克制与小智实时对战",
    .tag = "AI对战",
    .theme_color = 0xFACC15,
    .init = pokemon_init,
    .start = pokemon_start,
    .stop = pokemon_stop,
    .on_key = pokemon_on_key,
    .prepare_stop = pokemon_prepare_stop,
};

} // extern "C"
