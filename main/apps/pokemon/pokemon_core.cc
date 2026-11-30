#include "apps/pokemon/pokemon_core.h"

#include "esp_random.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <cctype>
#include <cstdio>
#include <cstring>
#include <string>

namespace {

const pkm_species_t kSpecies[PKM_SPECIES_COUNT] = {
    {
        "皮卡丘", PKM_TYPE_ELECTRIC, 100, 30, 18, 95, 0xFACC15,
        {
            {"电击", PKM_TYPE_ELECTRIC, 22, PKM_EFFECT_NONE},
            {"十万伏特", PKM_TYPE_ELECTRIC, 34, PKM_EFFECT_NONE},
            {"电光一闪", PKM_TYPE_NORMAL, 20, PKM_EFFECT_PRIORITY},
            {"铁尾", PKM_TYPE_STEEL, 30, PKM_EFFECT_NONE},
        },
    },
    {
        "喷火龙", PKM_TYPE_FIRE, 112, 32, 21, 88, 0xF97316,
        {
            {"喷射火焰", PKM_TYPE_FIRE, 32, PKM_EFFECT_NONE},
            {"空气斩", PKM_TYPE_FLYING, 28, PKM_EFFECT_NONE},
            {"龙爪", PKM_TYPE_DRAGON, 30, PKM_EFFECT_NONE},
            {"大字爆炎", PKM_TYPE_FIRE, 36, PKM_EFFECT_NONE},
        },
    },
    {
        "水箭龟", PKM_TYPE_WATER, 118, 27, 26, 72, 0x38BDF8,
        {
            {"水枪", PKM_TYPE_WATER, 22, PKM_EFFECT_NONE},
            {"水炮", PKM_TYPE_WATER, 34, PKM_EFFECT_NONE},
            {"缩入壳中", PKM_TYPE_WATER, 0, PKM_EFFECT_SHIELD},
            {"火箭头锤", PKM_TYPE_NORMAL, 28, PKM_EFFECT_NONE},
        },
    },
    {
        "妙蛙花", PKM_TYPE_GRASS, 118, 28, 25, 70, 0x22C55E,
        {
            {"藤鞭", PKM_TYPE_GRASS, 22, PKM_EFFECT_NONE},
            {"飞叶快刀", PKM_TYPE_GRASS, 30, PKM_EFFECT_NONE},
            {"寄生种子", PKM_TYPE_GRASS, 18, PKM_EFFECT_DRAIN},
            {"日光束", PKM_TYPE_GRASS, 36, PKM_EFFECT_NONE},
        },
    },
    {
        "伊布", PKM_TYPE_NORMAL, 105, 28, 22, 85, 0xD97706,
        {
            {"电光一闪", PKM_TYPE_NORMAL, 20, PKM_EFFECT_PRIORITY},
            {"撞击", PKM_TYPE_NORMAL, 22, PKM_EFFECT_NONE},
            {"咬住", PKM_TYPE_DARK, 28, PKM_EFFECT_NONE},
            {"高速星星", PKM_TYPE_NORMAL, 30, PKM_EFFECT_NONE},
        },
    },
    {
        "耿鬼", PKM_TYPE_GHOST, 100, 34, 18, 92, 0xA855F7,
        {
            {"暗影球", PKM_TYPE_GHOST, 34, PKM_EFFECT_NONE},
            {"污泥炸弹", PKM_TYPE_POISON, 30, PKM_EFFECT_NONE},
            {"暗影拳", PKM_TYPE_GHOST, 26, PKM_EFFECT_NONE},
            {"催眠术", PKM_TYPE_PSYCHIC, 12, PKM_EFFECT_DROWSY},
        },
    },
    {
        "超梦", PKM_TYPE_PSYCHIC, 114, 34, 21, 96, 0xC084FC,
        {
            {"精神强念", PKM_TYPE_PSYCHIC, 34, PKM_EFFECT_NONE},
            {"波导弹", PKM_TYPE_FIGHTING, 30, PKM_EFFECT_NONE},
            {"暗影球", PKM_TYPE_GHOST, 28, PKM_EFFECT_NONE},
            {"自我再生", PKM_TYPE_PSYCHIC, 0, PKM_EFFECT_SHIELD},
        },
    },
    {
        "卡比兽", PKM_TYPE_NORMAL, 130, 29, 24, 40, 0x475569,
        {
            {"泰山压顶", PKM_TYPE_NORMAL, 32, PKM_EFFECT_NONE},
            {"重磅冲撞", PKM_TYPE_STEEL, 30, PKM_EFFECT_NONE},
            {"咬碎", PKM_TYPE_DARK, 28, PKM_EFFECT_NONE},
            {"睡觉", PKM_TYPE_PSYCHIC, 0, PKM_EFFECT_SHIELD},
        },
    },
    {
        "快龙", PKM_TYPE_DRAGON, 116, 33, 23, 82, 0xF59E0B,
        {
            {"龙爪", PKM_TYPE_DRAGON, 32, PKM_EFFECT_NONE},
            {"神速", PKM_TYPE_NORMAL, 24, PKM_EFFECT_PRIORITY},
            {"暴风", PKM_TYPE_FLYING, 32, PKM_EFFECT_NONE},
            {"破坏光线", PKM_TYPE_NORMAL, 36, PKM_EFFECT_NONE},
        },
    },
    {
        "路卡利欧", PKM_TYPE_FIGHTING, 106, 32, 20, 88, 0x2563EB,
        {
            {"波导弹", PKM_TYPE_FIGHTING, 32, PKM_EFFECT_NONE},
            {"子弹拳", PKM_TYPE_STEEL, 22, PKM_EFFECT_PRIORITY},
            {"近身战", PKM_TYPE_FIGHTING, 36, PKM_EFFECT_NONE},
            {"骨棒乱打", PKM_TYPE_GROUND, 28, PKM_EFFECT_NONE},
        },
    },
    {
        "甲贺忍蛙", PKM_TYPE_WATER, 104, 32, 19, 98, 0x0EA5E9,
        {
            {"飞水手里剑", PKM_TYPE_WATER, 22, PKM_EFFECT_PRIORITY},
            {"恶之波动", PKM_TYPE_DARK, 30, PKM_EFFECT_NONE},
            {"冰冻光束", PKM_TYPE_ICE, 30, PKM_EFFECT_NONE},
            {"水炮", PKM_TYPE_WATER, 34, PKM_EFFECT_NONE},
        },
    },
    {
        "可达鸭", PKM_TYPE_WATER, 106, 27, 21, 68, 0xEAB308,
        {
            {"水枪", PKM_TYPE_WATER, 24, PKM_EFFECT_NONE},
            {"念力", PKM_TYPE_PSYCHIC, 26, PKM_EFFECT_NONE},
            {"意念头锤", PKM_TYPE_PSYCHIC, 30, PKM_EFFECT_NONE},
            {"抓狂", PKM_TYPE_NORMAL, 28, PKM_EFFECT_NONE},
        },
    },
};

// 18x18 宝可梦完整属性相克表: 0=微弱(0.25x), 1=不佳(0.65x), 2=普通(1.0x), 3=拔群(1.5x)
// 顺序: 0一般 1火 2水 3电 4草 5冰 6格斗 7毒 8地面 9飞行 10超能 11虫 12岩石 13幽灵 14龙 15恶 16钢 17妖精
const uint8_t kTypeChart[PKM_TYPE_COUNT][PKM_TYPE_COUNT] = {
    {2,2,2,2,2,2,2,2,2,2,2,2,1,0,2,2,1,2}, // 0 一般
    {2,1,1,2,3,3,2,2,2,2,2,3,1,2,1,2,3,2}, // 1 火
    {2,3,1,2,1,2,2,2,3,2,2,2,3,2,1,2,2,2}, // 2 水
    {2,2,3,1,1,2,2,2,0,3,2,2,2,2,1,2,2,2}, // 3 电
    {2,1,3,2,1,2,2,1,3,1,2,1,3,2,1,2,1,2}, // 4 草
    {2,1,1,2,3,1,2,2,3,3,2,2,2,2,3,2,1,2}, // 5 冰
    {3,2,2,2,2,3,2,1,2,1,1,1,3,0,2,3,3,1}, // 6 格斗
    {2,2,2,2,3,2,2,1,1,2,2,2,1,1,2,2,0,3}, // 7 毒
    {2,3,2,3,1,2,2,3,2,0,2,1,3,2,2,2,3,2}, // 8 地面
    {2,2,2,1,3,2,3,2,2,2,2,3,1,2,2,2,1,2}, // 9 飞行
    {2,2,2,2,2,2,3,3,2,2,1,2,2,2,2,0,1,2}, // 10 超能力
    {2,1,2,2,3,2,1,1,2,1,3,2,2,1,2,3,1,1}, // 11 虫
    {2,3,2,2,2,3,1,2,1,3,2,3,2,2,2,2,1,2}, // 12 岩石
    {0,2,2,2,2,2,2,2,2,2,3,2,2,3,2,1,2,2}, // 13 幽灵
    {2,2,2,2,2,2,2,2,2,2,2,2,2,2,3,2,1,0}, // 14 龙
    {2,2,2,2,2,2,1,2,2,2,3,2,2,3,2,1,2,1}, // 15 恶
    {2,1,1,1,2,3,2,2,2,2,2,2,3,2,2,2,1,3}, // 16 钢
    {2,1,2,2,2,2,3,1,2,2,2,2,2,2,3,3,1,2}, // 17 妖精
};

portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
pkm_battle_state_t s_state{};

void utf8_copy(char *dst, size_t cap, const char *src) {
    if (!dst || cap == 0) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    size_t i = 0;
    while (src[i] && i + 1 < cap) {
        const unsigned char c = static_cast<unsigned char>(src[i]);
        size_t len = 1;
        if ((c & 0xE0) == 0xC0) len = 2;
        else if ((c & 0xF0) == 0xE0) len = 3;
        else if ((c & 0xF8) == 0xF0) len = 4;
        if (i + len >= cap) break;
        for (size_t k = 0; k < len && src[i + k]; ++k) {
            dst[i + k] = src[i + k];
        }
        if (std::strlen(src + i) < len) break;
        i += len;
    }
    dst[i] = '\0';
}

float type_effectiveness(pkm_type_t atk, pkm_type_t def) {
    const int a = static_cast<int>(atk);
    const int d = static_cast<int>(def);
    if (a < 0 || a >= PKM_TYPE_COUNT || d < 0 || d >= PKM_TYPE_COUNT) return 1.0f;
    switch (kTypeChart[a][d]) {
        case 0: return 0.25f;
        case 1: return 0.65f;
        case 3: return 1.5f;
        default: return 1.0f;
    }
}

int find_species_by_name(const char *name) {
    if (!name || !name[0]) return -1;
    std::string q(name);
    for (int i = 0; i < PKM_SPECIES_COUNT; ++i) {
        if (q == kSpecies[i].name) return i;
    }
    for (int i = 0; i < PKM_SPECIES_COUNT; ++i) {
        if (q.find(kSpecies[i].name) != std::string::npos) return i;
    }
    return -1;
}

bool is_current_alias(const char *name) {
    if (!name || !name[0]) return true;
    std::string q(name);
    return q.find("当前") != std::string::npos ||
           q.find("这只") != std::string::npos ||
           q == "出战" || q == "开始";
}

void build_species_fighter(int idx, pkm_fighter_t *out) {
    if (idx < 0 || idx >= PKM_SPECIES_COUNT) idx = 0;
    const auto &sp = kSpecies[idx];
    std::memset(out, 0, sizeof(*out));
    utf8_copy(out->name, sizeof(out->name), sp.name);
    out->type = sp.type;
    out->sprite_id = idx;
    out->max_hp = sp.max_hp;
    out->hp = sp.max_hp;
    out->atk = sp.atk;
    out->def = sp.def;
    out->spd = sp.spd;
    for (int i = 0; i < PKM_MOVE_COUNT; ++i) {
        utf8_copy(out->moves[i].name, sizeof(out->moves[i].name), sp.moves[i].name);
        out->moves[i].type = sp.moves[i].type;
        out->moves[i].power = sp.moves[i].power;
        out->moves[i].effect = sp.moves[i].effect;
    }
}

void build_custom_fighter(const char *name,
                          const char *type_str,
                          const char *const *moves,
                          int move_count,
                          pkm_fighter_t *out) {
    const int builtin = find_species_by_name(name);
    if (builtin >= 0) {
        build_species_fighter(builtin, out);
        return;
    }

    pkm_type_t tp = PKM_TYPE_NORMAL;
    (void)pokemon_parse_type(type_str, &tp);

    std::memset(out, 0, sizeof(*out));
    utf8_copy(out->name, sizeof(out->name), (name && name[0]) ? name : "神秘精灵");
    out->type = tp;
    out->sprite_id = -1;
    out->max_hp = 108;
    out->hp = 108;
    out->atk = 29;
    out->def = 21;
    out->spd = 82;

    static const int kPowers[4] = {22, 32, 26, 28};
    static const char *const kFallbackSuffix[4] = {"冲击", "强袭", "先制击", "重击"};
    int filled = 0;
    for (int i = 0; i < move_count && filled < PKM_MOVE_COUNT; ++i) {
        if (!moves || !moves[i] || !moves[i][0]) continue;
        utf8_copy(out->moves[filled].name, sizeof(out->moves[filled].name), moves[i]);
        out->moves[filled].type = (filled == 3) ? PKM_TYPE_NORMAL : tp;
        out->moves[filled].power = kPowers[filled];
        out->moves[filled].effect = (filled == 2) ? PKM_EFFECT_PRIORITY : PKM_EFFECT_NONE;
        filled++;
    }
    for (int i = filled; i < PKM_MOVE_COUNT; ++i) {
        char fallback[32];
        std::snprintf(fallback, sizeof(fallback), "%s%s", pokemon_type_name(tp), kFallbackSuffix[i]);
        utf8_copy(out->moves[i].name, sizeof(out->moves[i].name), fallback);
        out->moves[i].type = (i == 3) ? PKM_TYPE_NORMAL : tp;
        out->moves[i].power = kPowers[i];
        out->moves[i].effect = (i == 2) ? PKM_EFFECT_PRIORITY : PKM_EFFECT_NONE;
    }
}

std::string normalize_skill_text(const char *raw) {
    if (!raw) return {};
    std::string s(raw);
    const auto pos10 = s.find("10万");
    if (pos10 != std::string::npos) s.replace(pos10, 4, "十万");
    return s;
}

int match_move_index(const pkm_fighter_t &fighter, const char *input) {
    if (!input || !input[0]) return -1;
    std::string norm = normalize_skill_text(input);

    for (int i = 0; i < PKM_MOVE_COUNT; ++i) {
        if (norm == fighter.moves[i].name) return i;
    }
    int best_idx = -1;
    size_t best_len = 0;
    for (int i = 0; i < PKM_MOVE_COUNT; ++i) {
        const std::string mv(fighter.moves[i].name);
        if (norm.find(mv) != std::string::npos && mv.size() > best_len) {
            best_idx = i;
            best_len = mv.size();
        }
    }
    if (best_idx >= 0) return best_idx;

    if (norm.size() <= 12) {
        if (norm.find("1") != std::string::npos || norm.find("一") != std::string::npos) return 0;
        if (norm.find("2") != std::string::npos || norm.find("二") != std::string::npos) return 1;
        if (norm.find("3") != std::string::npos || norm.find("三") != std::string::npos) return 2;
        if (norm.find("4") != std::string::npos || norm.find("四") != std::string::npos) return 3;
    }

    for (int i = 0; i < PKM_MOVE_COUNT; ++i) {
        const std::string mv(fighter.moves[i].name);
        if (norm.size() >= 3 && mv.find(norm) != std::string::npos) return i;
    }
    return -1;
}

int pick_ai_move(const pkm_fighter_t &ai, const pkm_fighter_t &pl) {
    if (ai.hp * 100 <= ai.max_hp * 45) {
        for (int i = 0; i < PKM_MOVE_COUNT; ++i) {
            if (ai.moves[i].effect == PKM_EFFECT_SHIELD ||
                ai.moves[i].effect == PKM_EFFECT_DRAIN) {
                if ((esp_random() % 10) < 7) return i;
            }
        }
    }
    if (pl.hp <= 24) {
        for (int i = 0; i < PKM_MOVE_COUNT; ++i) {
            if (ai.moves[i].effect == PKM_EFFECT_PRIORITY) return i;
        }
    }
    int best = 0;
    float best_score = -1.0f;
    for (int i = 0; i < PKM_MOVE_COUNT; ++i) {
        const auto &m = ai.moves[i];
        float eff = m.power > 0 ? type_effectiveness(m.type, pl.type) : 1.0f;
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

HitStats apply_move(const pkm_fighter_t &atk, const pkm_fighter_t &def,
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

    res.eff = type_effectiveness(mv.type, def.type);
    res.crit = (esp_random() % 10) == 0;
    float stab = (mv.type == atk.type) ? 1.15f : 1.0f;
    float dmg = (float)mv.power * ((float)atk.atk / (float)def.def) * 0.58f * res.eff * stab;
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

void begin_battle_locked(const pkm_fighter_t &pl, const pkm_fighter_t &ai) {
    taskENTER_CRITICAL(&s_lock);
    const uint32_t rev = s_state.revision + 1;
    const int preview = s_state.preview_idx;
    std::memset(&s_state, 0, sizeof(s_state));
    s_state.active = true;
    s_state.preview_idx = preview;
    s_state.player = pl;
    s_state.ai = ai;
    s_state.revision = rev;
    std::snprintf(s_state.last_summary, sizeof(s_state.last_summary),
                  "对手派出%s！喊出技能名", ai.name);
    taskEXIT_CRITICAL(&s_lock);
}

} // namespace

const pkm_species_t *pokemon_get_species(int index) {
    if (index < 0 || index >= PKM_SPECIES_COUNT) return nullptr;
    return &kSpecies[index];
}

const char *pokemon_type_name(pkm_type_t type) {
    switch (type) {
        case PKM_TYPE_NORMAL: return "一般";
        case PKM_TYPE_FIRE: return "火";
        case PKM_TYPE_WATER: return "水";
        case PKM_TYPE_ELECTRIC: return "电";
        case PKM_TYPE_GRASS: return "草";
        case PKM_TYPE_ICE: return "冰";
        case PKM_TYPE_FIGHTING: return "格斗";
        case PKM_TYPE_POISON: return "毒";
        case PKM_TYPE_GROUND: return "地面";
        case PKM_TYPE_FLYING: return "飞行";
        case PKM_TYPE_PSYCHIC: return "超能力";
        case PKM_TYPE_BUG: return "虫";
        case PKM_TYPE_ROCK: return "岩石";
        case PKM_TYPE_GHOST: return "幽灵";
        case PKM_TYPE_DRAGON: return "龙";
        case PKM_TYPE_DARK: return "恶";
        case PKM_TYPE_STEEL: return "钢";
        case PKM_TYPE_FAIRY: return "妖精";
        default: return "一般";
    }
}

uint32_t pokemon_type_color(pkm_type_t type) {
    switch (type) {
        case PKM_TYPE_NORMAL: return 0x64748B;
        case PKM_TYPE_FIRE: return 0xEA580C;
        case PKM_TYPE_WATER: return 0x0284C7;
        case PKM_TYPE_ELECTRIC: return 0xEAB308;
        case PKM_TYPE_GRASS: return 0x16A34A;
        case PKM_TYPE_ICE: return 0x06B6D4;
        case PKM_TYPE_FIGHTING: return 0xDC2626;
        case PKM_TYPE_POISON: return 0x9333EA;
        case PKM_TYPE_GROUND: return 0xB45309;
        case PKM_TYPE_FLYING: return 0x6366F1;
        case PKM_TYPE_PSYCHIC: return 0xEC4899;
        case PKM_TYPE_BUG: return 0x65A30D;
        case PKM_TYPE_ROCK: return 0x78716C;
        case PKM_TYPE_GHOST: return 0x6D28D9;
        case PKM_TYPE_DRAGON: return 0x4F46E5;
        case PKM_TYPE_DARK: return 0x334155;
        case PKM_TYPE_STEEL: return 0x475569;
        case PKM_TYPE_FAIRY: return 0xF472B6;
        default: return 0x64748B;
    }
}

bool pokemon_parse_type(const char *name, pkm_type_t *out) {
    if (!out) return false;
    *out = PKM_TYPE_NORMAL;
    if (!name || !name[0]) return false;

    static const struct {
        const char *zh;
        const char *en;
        pkm_type_t type;
    } kMap[PKM_TYPE_COUNT] = {
        {"超能力", "psychic", PKM_TYPE_PSYCHIC}, // 优先于单字匹配
        {"一般", "normal", PKM_TYPE_NORMAL},
        {"火", "fire", PKM_TYPE_FIRE},
        {"水", "water", PKM_TYPE_WATER},
        {"电", "electric", PKM_TYPE_ELECTRIC},
        {"草", "grass", PKM_TYPE_GRASS},
        {"冰", "ice", PKM_TYPE_ICE},
        {"格斗", "fighting", PKM_TYPE_FIGHTING},
        {"毒", "poison", PKM_TYPE_POISON},
        {"地面", "ground", PKM_TYPE_GROUND},
        {"飞行", "flying", PKM_TYPE_FLYING},
        {"虫", "bug", PKM_TYPE_BUG},
        {"岩石", "rock", PKM_TYPE_ROCK},
        {"幽灵", "ghost", PKM_TYPE_GHOST},
        {"龙", "dragon", PKM_TYPE_DRAGON},
        {"恶", "dark", PKM_TYPE_DARK},
        {"钢", "steel", PKM_TYPE_STEEL},
        {"妖精", "fairy", PKM_TYPE_FAIRY},
    };
    std::string lower;
    for (const char *p = name; *p; ++p) {
        lower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(*p))));
    }
    for (const auto &entry : kMap) {
        if (lower.find(entry.zh) != std::string::npos ||
            lower.find(entry.en) != std::string::npos) {
            *out = entry.type;
            return true;
        }
    }
    if (lower.find("超能") != std::string::npos) {
        *out = PKM_TYPE_PSYCHIC;
        return true;
    }
    if (lower.find("普通") != std::string::npos) {
        *out = PKM_TYPE_NORMAL;
        return true;
    }
    return false;
}

void pokemon_set_preview(int idx) {
    if (idx < 0 || idx >= PKM_SPECIES_COUNT) idx = 0;
    taskENTER_CRITICAL(&s_lock);
    s_state.preview_idx = idx;
    taskEXIT_CRITICAL(&s_lock);
}

void pokemon_start_battle(int player_idx) {
    if (player_idx < 0 || player_idx >= PKM_SPECIES_COUNT) player_idx = 0;
    int ai_idx = (player_idx + 1 + (int)(esp_random() % (PKM_SPECIES_COUNT - 1))) % PKM_SPECIES_COUNT;
    pkm_fighter_t pl{}, ai{};
    build_species_fighter(player_idx, &pl);
    build_species_fighter(ai_idx, &ai);
    begin_battle_locked(pl, ai);
}

void pokemon_start_custom_battle(const char *player_name,
                                 const char *player_type,
                                 const char *const *player_moves,
                                 int player_move_count,
                                 const char *ai_name,
                                 const char *ai_type,
                                 const char *const *ai_moves,
                                 int ai_move_count) {
    pkm_fighter_t pl{}, ai{};
    if (is_current_alias(player_name)) {
        taskENTER_CRITICAL(&s_lock);
        int idx = s_state.preview_idx;
        taskEXIT_CRITICAL(&s_lock);
        build_species_fighter(idx, &pl);
    } else {
        build_custom_fighter(player_name, player_type, player_moves, player_move_count, &pl);
    }

    if (!ai_name || !ai_name[0]) {
        int base = pl.sprite_id >= 0 ? pl.sprite_id : (int)(esp_random() % PKM_SPECIES_COUNT);
        int ai_idx = (base + 1 + (int)(esp_random() % (PKM_SPECIES_COUNT - 1))) % PKM_SPECIES_COUNT;
        build_species_fighter(ai_idx, &ai);
    } else {
        build_custom_fighter(ai_name, ai_type, ai_moves, ai_move_count, &ai);
    }
    begin_battle_locked(pl, ai);
}

void pokemon_stop_battle(void) {
    taskENTER_CRITICAL(&s_lock);
    s_state.active = false;
    s_state.finished = false;
    s_state.winner = 0;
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
        std::snprintf(out->error, sizeof(out->error), "当前还在选人阶段，请先调用 self.pokemon.select 选择宝可梦开战");
        return;
    }
    if (st.finished) {
        std::snprintf(out->error, sizeof(out->error), "本局对战已结束，短按确定键或用 self.pokemon.select 开始新对局");
        return;
    }

    const int pl_mv_idx = match_move_index(st.player, player_skill_input);
    if (pl_mv_idx < 0) {
        std::snprintf(out->error, sizeof(out->error),
                      "未识别技能，%s可用：%s、%s、%s、%s",
                      st.player.name, st.player.moves[0].name, st.player.moves[1].name,
                      st.player.moves[2].name, st.player.moves[3].name);
        return;
    }

    int ai_mv_idx = match_move_index(st.ai, ai_skill_input);
    if (ai_mv_idx < 0) {
        ai_mv_idx = pick_ai_move(st.ai, st.player);
    }

    const pkm_move_t &pl_mv = st.player.moves[pl_mv_idx];
    const pkm_move_t &ai_mv = st.ai.moves[ai_mv_idx];

    const bool pl_prio = pl_mv.effect == PKM_EFFECT_PRIORITY;
    const bool ai_prio = ai_mv.effect == PKM_EFFECT_PRIORITY;
    bool player_first = true;
    if (pl_prio != ai_prio) {
        player_first = pl_prio;
    } else if (st.player.spd != st.ai.spd) {
        player_first = st.player.spd > st.ai.spd;
    } else {
        player_first = (esp_random() % 2) == 0;
    }

    HitStats pl_hit{}, ai_hit{};
    if (player_first) {
        pl_hit = apply_move(st.player, st.ai, pl_mv,
                            st.player.hp, st.player.max_hp, st.ai.hp,
                            st.player_shield, st.ai_shield,
                            st.player_drowsy, st.ai_drowsy);
        if (pl_hit.damage > 0) st.ai_hit_seq++;
        if (st.ai.hp > 0) {
            ai_hit = apply_move(st.ai, st.player, ai_mv,
                                st.ai.hp, st.ai.max_hp, st.player.hp,
                                st.ai_shield, st.player_shield,
                                st.ai_drowsy, st.player_drowsy);
            if (ai_hit.damage > 0) st.player_hit_seq++;
        }
    } else {
        ai_hit = apply_move(st.ai, st.player, ai_mv,
                            st.ai.hp, st.ai.max_hp, st.player.hp,
                            st.ai_shield, st.player_shield,
                            st.ai_drowsy, st.player_drowsy);
        if (ai_hit.damage > 0) st.player_hit_seq++;
        if (st.player.hp > 0) {
            pl_hit = apply_move(st.player, st.ai, pl_mv,
                                st.player.hp, st.player.max_hp, st.ai.hp,
                                st.player_shield, st.ai_shield,
                                st.player_drowsy, st.ai_drowsy);
            if (pl_hit.damage > 0) st.ai_hit_seq++;
        }
    }

    st.round++;
    if (st.ai.hp <= 0) {
        st.ai.hp = 0;
        st.finished = true;
        st.winner = 1;
    } else if (st.player.hp <= 0) {
        st.player.hp = 0;
        st.finished = true;
        st.winner = 2;
    }

    if (st.finished && st.winner == 1) {
        std::snprintf(st.last_summary, sizeof(st.last_summary),
                      "我方%s(-%d)！%s倒下，获胜！",
                      pl_mv.name, pl_hit.damage, st.ai.name);
    } else if (st.finished && st.winner == 2) {
        std::snprintf(st.last_summary, sizeof(st.last_summary),
                      "对手%s(-%d)！%s倒下，惜败",
                      ai_mv.name, ai_hit.damage, st.player.name);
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
    utf8_copy(out->player_move, sizeof(out->player_move), pl_mv.name);
    if (st.winner == 1 && player_first) {
        out->ai_move[0] = '\0';
    } else {
        utf8_copy(out->ai_move, sizeof(out->ai_move), ai_mv.name);
    }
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
    out->player_hp = st.player.hp;
    out->player_max_hp = st.player.max_hp;
    out->ai_hp = st.ai.hp;
    out->ai_max_hp = st.ai.max_hp;
    std::snprintf(out->summary, sizeof(out->summary), "%s", st.last_summary);
}
