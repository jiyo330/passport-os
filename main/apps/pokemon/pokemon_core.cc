#include "apps/pokemon/pokemon_core.h"

#include "esp_random.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <cstdio>
#include <cstring>
#include <string>

namespace {

const pkm_species_t kSpecies[PKM_SPECIES_COUNT] = {
    {
        "皮卡丘",
        PKM_TYPE_ELECTRIC,
        100,
        30,
        18,
        95,
        0xFACC15,
        {
            {"电击", PKM_TYPE_ELECTRIC, 22, PKM_EFFECT_NONE},
            {"十万伏特", PKM_TYPE_ELECTRIC, 34, PKM_EFFECT_NONE},
            {"电光一闪", PKM_TYPE_NORMAL, 20, PKM_EFFECT_PRIORITY},
            {"铁尾", PKM_TYPE_NORMAL, 30, PKM_EFFECT_NONE},
        },
    },
    {
        "小火龙",
        PKM_TYPE_FIRE,
        105,
        31,
        19,
        80,
        0xF97316,
        {
            {"火花", PKM_TYPE_FIRE, 22, PKM_EFFECT_NONE},
            {"喷射火焰", PKM_TYPE_FIRE, 34, PKM_EFFECT_NONE},
            {"抓", PKM_TYPE_NORMAL, 20, PKM_EFFECT_NONE},
            {"龙息", PKM_TYPE_NORMAL, 28, PKM_EFFECT_NONE},
        },
    },
    {
        "杰尼龟",
        PKM_TYPE_WATER,
        115,
        26,
        25,
        70,
        0x38BDF8,
        {
            {"水枪", PKM_TYPE_WATER, 22, PKM_EFFECT_NONE},
            {"水炮", PKM_TYPE_WATER, 34, PKM_EFFECT_NONE},
            {"缩入壳中", PKM_TYPE_WATER, 0, PKM_EFFECT_SHIELD},
            {"火箭头锤", PKM_TYPE_NORMAL, 28, PKM_EFFECT_NONE},
        },
    },
    {
        "妙蛙种子",
        PKM_TYPE_GRASS,
        115,
        27,
        24,
        65,
        0x22C55E,
        {
            {"藤鞭", PKM_TYPE_GRASS, 22, PKM_EFFECT_NONE},
            {"飞叶快刀", PKM_TYPE_GRASS, 32, PKM_EFFECT_NONE},
            {"寄生种子", PKM_TYPE_GRASS, 18, PKM_EFFECT_DRAIN},
            {"撞击", PKM_TYPE_NORMAL, 20, PKM_EFFECT_NONE},
        },
    },
    {
        "伊布",
        PKM_TYPE_NORMAL,
        105,
        28,
        22,
        85,
        0xD97706,
        {
            {"电光一闪", PKM_TYPE_NORMAL, 20, PKM_EFFECT_PRIORITY},
            {"撞击", PKM_TYPE_NORMAL, 22, PKM_EFFECT_NONE},
            {"咬住", PKM_TYPE_GHOST, 28, PKM_EFFECT_NONE},
            {"高速星星", PKM_TYPE_NORMAL, 30, PKM_EFFECT_NONE},
        },
    },
    {
        "耿鬼",
        PKM_TYPE_GHOST,
        100,
        34,
        17,
        90,
        0xA855F7,
        {
            {"暗影球", PKM_TYPE_GHOST, 34, PKM_EFFECT_NONE},
            {"舔舐", PKM_TYPE_GHOST, 22, PKM_EFFECT_NONE},
            {"暗影拳", PKM_TYPE_GHOST, 28, PKM_EFFECT_NONE},
            {"催眠术", PKM_TYPE_GHOST, 12, PKM_EFFECT_DROWSY},
        },
    },
};

portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
pkm_battle_state_t s_state{};

float type_effectiveness(pkm_type_t atk, pkm_type_t def) {
    if (atk == PKM_TYPE_ELECTRIC && def == PKM_TYPE_WATER) return 1.5f;
    if (atk == PKM_TYPE_FIRE && def == PKM_TYPE_GRASS) return 1.5f;
    if (atk == PKM_TYPE_WATER && def == PKM_TYPE_FIRE) return 1.5f;
    if (atk == PKM_TYPE_GRASS && def == PKM_TYPE_WATER) return 1.5f;
    if (atk == PKM_TYPE_GHOST && def == PKM_TYPE_GHOST) return 1.5f;

    if (atk == PKM_TYPE_FIRE && (def == PKM_TYPE_WATER || def == PKM_TYPE_FIRE)) return 0.65f;
    if (atk == PKM_TYPE_WATER && (def == PKM_TYPE_GRASS || def == PKM_TYPE_WATER)) return 0.65f;
    if (atk == PKM_TYPE_GRASS && (def == PKM_TYPE_FIRE || def == PKM_TYPE_GRASS)) return 0.65f;
    if (atk == PKM_TYPE_ELECTRIC && (def == PKM_TYPE_GRASS || def == PKM_TYPE_ELECTRIC)) return 0.65f;
    return 1.0f;
}

std::string normalize_skill_text(const char *raw) {
    if (!raw) return {};
    std::string s(raw);
    const auto pos10 = s.find("10万");
    if (pos10 != std::string::npos) s.replace(pos10, 4, "十万"); // "10" + "万"(3B) -> "十万"
    return s;
}

int match_move_index(const pkm_species_t &sp, const char *input) {
    if (!input || !input[0]) return -1;
    std::string norm = normalize_skill_text(input);

    // 1. 精确匹配或输入中包含完整技能名（如“皮卡丘使用十万伏特”）
    for (int i = 0; i < PKM_MOVE_COUNT; ++i) {
        if (norm == sp.moves[i].name) return i;
    }
    int best_idx = -1;
    size_t best_len = 0;
    for (int i = 0; i < PKM_MOVE_COUNT; ++i) {
        const std::string mv(sp.moves[i].name);
        if (norm.find(mv) != std::string::npos && mv.size() > best_len) {
            best_idx = i;
            best_len = mv.size();
        }
    }
    if (best_idx >= 0) return best_idx;

    // 2. 序号匹配（“1”~“4”或“第一个”等）
    if (norm.find("1") != std::string::npos || norm.find("一") != std::string::npos) {
        // 避免把“电光一闪”之类已匹配的漏掉，只在无技能名命中时用
        if (norm.size() <= 12) return 0;
    }
    if (norm.find("2") != std::string::npos || norm.find("二") != std::string::npos) {
        if (norm.size() <= 12) return 1;
    }
    if (norm.find("3") != std::string::npos || norm.find("三") != std::string::npos) {
        if (norm.size() <= 12) return 2;
    }
    if (norm.find("4") != std::string::npos || norm.find("四") != std::string::npos) {
        if (norm.size() <= 12) return 3;
    }

    // 3. 技能名包含输入片段（如只喊出“伏特”“火焰”“种子”“头锤”“星星”）
    for (int i = 0; i < PKM_MOVE_COUNT; ++i) {
        const std::string mv(sp.moves[i].name);
        if (norm.size() >= 3 && mv.find(norm) != std::string::npos) return i;
    }
    return -1;
}

int pick_ai_move(const pkm_species_t &ai_sp, const pkm_species_t &pl_sp,
                 int ai_hp, int ai_max_hp, int pl_hp) {
    // 残血时优先考虑回复/吸血/防御技
    if (ai_hp * 100 <= ai_max_hp * 45) {
        for (int i = 0; i < PKM_MOVE_COUNT; ++i) {
            if (ai_sp.moves[i].effect == PKM_EFFECT_SHIELD ||
                ai_sp.moves[i].effect == PKM_EFFECT_DRAIN) {
                if ((esp_random() % 10) < 7) return i;
            }
        }
    }
    // 玩家低血量且有先制技时优先收割
    if (pl_hp <= 24) {
        for (int i = 0; i < PKM_MOVE_COUNT; ++i) {
            if (ai_sp.moves[i].effect == PKM_EFFECT_PRIORITY) return i;
        }
    }
    // 按克制倍率加权挑选
    int best = 0;
    float best_score = -1.0f;
    for (int i = 0; i < PKM_MOVE_COUNT; ++i) {
        const auto &m = ai_sp.moves[i];
        float eff = m.power > 0 ? type_effectiveness(m.type, pl_sp.type) : 1.0f;
        float score = (m.power > 0 ? (float)m.power * eff : 18.0f) + (float)(esp_random() % 14);
        if (score > best_score) {
            best_score = score;
            best = i;
        }
    }
    return best;
}

struct HitStats {
    int damage;
    int heal;
    float eff;
    bool crit;
};

HitStats apply_move(const pkm_species_t &atk_sp, const pkm_species_t &def_sp,
                    const pkm_move_t &mv,
                    int &atk_hp, int atk_max_hp,
                    int &def_hp,
                    bool &atk_shield, bool &def_shield,
                    bool &atk_drowsy, bool &def_drowsy) {
    HitStats res{0, 0, 1.0f, false};

    if (mv.effect == PKM_EFFECT_SHIELD) {
        atk_shield = true;
        int before = atk_hp;
        atk_hp += 18;
        if (atk_hp > atk_max_hp) atk_hp = atk_max_hp;
        res.heal = atk_hp - before;
        atk_drowsy = false;
        return res;
    }

    res.eff = type_effectiveness(mv.type, def_sp.type);
    res.crit = (esp_random() % 10) == 0;
    float stab = (mv.type == atk_sp.type) ? 1.15f : 1.0f;
    float dmg = (float)mv.power * ((float)atk_sp.atk / (float)def_sp.def) * 0.58f * res.eff * stab;
    if (res.crit) dmg *= 1.4f;
    if (def_shield) {
        dmg *= 0.55f;
        def_shield = false;
    }
    if (atk_drowsy) {
        dmg *= 0.55f;
        atk_drowsy = false;
    }
    int final_dmg = (int)(dmg + 0.5f);
    if (final_dmg < 4) final_dmg = 4;
    if (final_dmg > def_hp) final_dmg = def_hp;
    def_hp -= final_dmg;
    res.damage = final_dmg;

    if (mv.effect == PKM_EFFECT_DRAIN && final_dmg > 0) {
        int before = atk_hp;
        atk_hp += 12;
        if (atk_hp > atk_max_hp) atk_hp = atk_max_hp;
        res.heal = atk_hp - before;
    }
    if (mv.effect == PKM_EFFECT_DROWSY && def_hp > 0) {
        def_drowsy = true;
    }
    return res;
}

} // namespace

const pkm_species_t *pokemon_get_species(int index) {
    if (index < 0 || index >= PKM_SPECIES_COUNT) return nullptr;
    return &kSpecies[index];
}

const char *pokemon_type_name(pkm_type_t type) {
    switch (type) {
        case PKM_TYPE_ELECTRIC: return "电";
        case PKM_TYPE_FIRE: return "火";
        case PKM_TYPE_WATER: return "水";
        case PKM_TYPE_GRASS: return "草";
        case PKM_TYPE_NORMAL: return "一般";
        case PKM_TYPE_GHOST: return "幽灵";
        default: return "未知";
    }
}

uint32_t pokemon_type_color(pkm_type_t type) {
    switch (type) {
        case PKM_TYPE_ELECTRIC: return 0xEAB308;
        case PKM_TYPE_FIRE: return 0xEA580C;
        case PKM_TYPE_WATER: return 0x0284C7;
        case PKM_TYPE_GRASS: return 0x16A34A;
        case PKM_TYPE_NORMAL: return 0x64748B;
        case PKM_TYPE_GHOST: return 0x7C3AED;
        default: return 0x64748B;
    }
}

void pokemon_start_battle(int player_idx) {
    if (player_idx < 0 || player_idx >= PKM_SPECIES_COUNT) player_idx = 0;
    int ai_idx = (player_idx + 1 + (int)(esp_random() % (PKM_SPECIES_COUNT - 1))) % PKM_SPECIES_COUNT;

    taskENTER_CRITICAL(&s_lock);
    uint32_t rev = s_state.revision + 1;
    std::memset(&s_state, 0, sizeof(s_state));
    s_state.active = true;
    s_state.player_idx = player_idx;
    s_state.ai_idx = ai_idx;
    s_state.player_max_hp = kSpecies[player_idx].max_hp;
    s_state.player_hp = s_state.player_max_hp;
    s_state.ai_max_hp = kSpecies[ai_idx].max_hp;
    s_state.ai_hp = s_state.ai_max_hp;
    s_state.revision = rev;
    std::snprintf(s_state.last_summary, sizeof(s_state.last_summary),
                  "对手派出%s！按确定喊出技能", kSpecies[ai_idx].name);
    taskEXIT_CRITICAL(&s_lock);
}

void pokemon_stop_battle(void) {
    taskENTER_CRITICAL(&s_lock);
    s_state.active = false;
    s_state.revision++;
    taskEXIT_CRITICAL(&s_lock);
}

void pokemon_get_state(pkm_battle_state_t *out) {
    if (!out) return;
    taskENTER_CRITICAL(&s_lock);
    *out = s_state;
    taskEXIT_CRITICAL(&s_lock);
}

void pokemon_resolve_turn(const char *player_skill_input,
                          const char *ai_skill_input,
                          pkm_turn_result_t *out) {
    if (!out) return;
    std::memset(out, 0, sizeof(*out));

    taskENTER_CRITICAL(&s_lock);
    pkm_battle_state_t st = s_state;
    taskEXIT_CRITICAL(&s_lock);

    if (!st.active) {
        std::snprintf(out->error, sizeof(out->error), "当前未进入宝可梦对战界面");
        return;
    }
    if (st.finished) {
        std::snprintf(out->error, sizeof(out->error), "本局对战已结束，请按确定键再来一局");
        return;
    }

    const pkm_species_t &pl_sp = kSpecies[st.player_idx];
    const pkm_species_t &ai_sp = kSpecies[st.ai_idx];

    const int pl_mv_idx = match_move_index(pl_sp, player_skill_input);
    if (pl_mv_idx < 0) {
        std::snprintf(out->error, sizeof(out->error),
                      "未识别技能，%s可用技能：%s、%s、%s、%s",
                      pl_sp.name, pl_sp.moves[0].name, pl_sp.moves[1].name,
                      pl_sp.moves[2].name, pl_sp.moves[3].name);
        return;
    }

    int ai_mv_idx = match_move_index(ai_sp, ai_skill_input);
    if (ai_mv_idx < 0) {
        ai_mv_idx = pick_ai_move(ai_sp, pl_sp, st.ai_hp, st.ai_max_hp, st.player_hp);
    }

    const pkm_move_t &pl_mv = pl_sp.moves[pl_mv_idx];
    const pkm_move_t &ai_mv = ai_sp.moves[ai_mv_idx];

    const bool pl_prio = pl_mv.effect == PKM_EFFECT_PRIORITY;
    const bool ai_prio = ai_mv.effect == PKM_EFFECT_PRIORITY;
    bool player_first = true;
    if (pl_prio != ai_prio) {
        player_first = pl_prio;
    } else if (pl_sp.spd != ai_sp.spd) {
        player_first = pl_sp.spd > ai_sp.spd;
    } else {
        player_first = (esp_random() % 2) == 0;
    }

    HitStats pl_hit{}, ai_hit{};
    if (player_first) {
        pl_hit = apply_move(pl_sp, ai_sp, pl_mv,
                            st.player_hp, st.player_max_hp, st.ai_hp,
                            st.player_shield, st.ai_shield,
                            st.player_drowsy, st.ai_drowsy);
        if (pl_hit.damage > 0) st.ai_hit_seq++;
        if (st.ai_hp > 0) {
            ai_hit = apply_move(ai_sp, pl_sp, ai_mv,
                                st.ai_hp, st.ai_max_hp, st.player_hp,
                                st.ai_shield, st.player_shield,
                                st.ai_drowsy, st.player_drowsy);
            if (ai_hit.damage > 0) st.player_hit_seq++;
        }
    } else {
        ai_hit = apply_move(ai_sp, pl_sp, ai_mv,
                            st.ai_hp, st.ai_max_hp, st.player_hp,
                            st.ai_shield, st.player_shield,
                            st.ai_drowsy, st.player_drowsy);
        if (ai_hit.damage > 0) st.player_hit_seq++;
        if (st.player_hp > 0) {
            pl_hit = apply_move(pl_sp, ai_sp, pl_mv,
                                st.player_hp, st.player_max_hp, st.ai_hp,
                                st.player_shield, st.ai_shield,
                                st.player_drowsy, st.ai_drowsy);
            if (pl_hit.damage > 0) st.ai_hit_seq++;
        }
    }

    st.round++;
    if (st.ai_hp <= 0) {
        st.ai_hp = 0;
        st.finished = true;
        st.winner = 1;
    } else if (st.player_hp <= 0) {
        st.player_hp = 0;
        st.finished = true;
        st.winner = 2;
    }

    if (st.finished && st.winner == 1) {
        std::snprintf(st.last_summary, sizeof(st.last_summary),
                      "我方%s(-%d)！%s倒下，获胜！",
                      pl_mv.name, pl_hit.damage, ai_sp.name);
    } else if (st.finished && st.winner == 2) {
        std::snprintf(st.last_summary, sizeof(st.last_summary),
                      "对手%s(-%d)！%s倒下，惜败",
                      ai_mv.name, ai_hit.damage, pl_sp.name);
    } else {
        std::snprintf(st.last_summary, sizeof(st.last_summary),
                      "我方%s(-%d)  对手%s(-%d)",
                      pl_mv.name, pl_hit.damage, ai_mv.name, ai_hit.damage);
    }

    taskENTER_CRITICAL(&s_lock);
    st.revision = s_state.revision + 1;
    s_state = st;
    taskEXIT_CRITICAL(&s_lock);

    out->ok = true;
    out->round = st.round;
    out->player_first = player_first;
    out->player_move = pl_mv.name;
    out->ai_move = st.winner == 1 && !player_first ? ai_mv.name
                  : (st.winner == 1 && player_first ? "" : ai_mv.name);
    out->player_damage = pl_hit.damage;
    out->ai_damage = ai_hit.damage;
    out->player_heal = pl_hit.heal;
    out->ai_heal = ai_hit.heal;
    out->player_eff = pl_hit.eff;
    out->ai_eff = ai_hit.eff;
    out->player_crit = pl_hit.crit;
    out->ai_crit = ai_hit.crit;
    out->finished = st.finished;
    out->winner = st.winner;
    out->player_hp = st.player_hp;
    out->player_max_hp = st.player_max_hp;
    out->ai_hp = st.ai_hp;
    out->ai_max_hp = st.ai_max_hp;
    std::snprintf(out->summary, sizeof(out->summary), "%s", st.last_summary);
}
