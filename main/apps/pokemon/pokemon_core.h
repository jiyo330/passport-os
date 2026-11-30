#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    PKM_TYPE_NORMAL = 0,
    PKM_TYPE_FIRE,
    PKM_TYPE_WATER,
    PKM_TYPE_ELECTRIC,
    PKM_TYPE_GRASS,
    PKM_TYPE_ICE,
    PKM_TYPE_FIGHTING,
    PKM_TYPE_POISON,
    PKM_TYPE_GROUND,
    PKM_TYPE_FLYING,
    PKM_TYPE_PSYCHIC,
    PKM_TYPE_BUG,
    PKM_TYPE_ROCK,
    PKM_TYPE_GHOST,
    PKM_TYPE_DRAGON,
    PKM_TYPE_DARK,
    PKM_TYPE_STEEL,
    PKM_TYPE_FAIRY,
    PKM_TYPE_COUNT,
} pkm_type_t;

typedef enum {
    PKM_EFFECT_NONE = 0,
    PKM_EFFECT_PRIORITY, // 先制攻击
    PKM_EFFECT_SHIELD,   // 防御并回血
    PKM_EFFECT_DRAIN,    // 攻击并吸血
    PKM_EFFECT_DROWSY,   // 攻击并使对手下回合伤害减半
} pkm_effect_t;

typedef struct {
    char name[32];
    pkm_type_t type;
    int power;
    pkm_effect_t effect;
} pkm_move_t;

typedef struct {
    char name[32];
    pkm_type_t type;
    int sprite_id; // 0..11 使用专属像素精灵，-1 使用属性像素徽章
    int max_hp;
    int hp;
    int atk;
    int def;
    int spd;
    pkm_move_t moves[4];
} pkm_fighter_t;

typedef struct {
    const char *name;
    pkm_type_t type;
    int max_hp;
    int atk;
    int def;
    int spd;
    uint32_t color;
    struct {
        const char *name;
        pkm_type_t type;
        int power;
        pkm_effect_t effect;
    } moves[4];
} pkm_species_t;

enum {
    PKM_SPECIES_COUNT = 12,
    PKM_MOVE_COUNT = 4,
};

typedef struct {
    bool active;
    bool finished;
    int winner; // 0=未结束, 1=玩家胜, 2=小智胜
    int round;
    int preview_idx; // 选人页当前预览的内置精灵索引
    pkm_fighter_t player;
    pkm_fighter_t ai;
    bool player_shield;
    bool ai_shield;
    bool player_drowsy;
    bool ai_drowsy;
    uint32_t player_hit_seq;
    uint32_t ai_hit_seq;
    uint32_t revision;
    char last_summary[128];
} pkm_battle_state_t;

typedef struct {
    bool ok;
    char error[128];
    int round;
    bool player_first;
    char player_move[32];
    char ai_move[32];
    int player_damage;
    int ai_damage;
    int player_heal;
    int ai_heal;
    float player_eff;
    float ai_eff;
    bool player_crit;
    bool ai_crit;
    bool finished;
    int winner; // 0=未结束, 1=玩家胜, 2=小智胜
    int player_hp;
    int player_max_hp;
    int ai_hp;
    int ai_max_hp;
    char summary[128];
} pkm_turn_result_t;

const pkm_species_t *pokemon_get_species(int index);
const char *pokemon_type_name(pkm_type_t type);
uint32_t pokemon_type_color(pkm_type_t type);
bool pokemon_parse_type(const char *name, pkm_type_t *out);

void pokemon_set_preview(int idx);
void pokemon_start_battle(int player_idx);
void pokemon_start_custom_battle(const char *player_name,
                                 const char *player_type,
                                 const char *const *player_moves,
                                 int player_move_count,
                                 const char *ai_name,
                                 const char *ai_type,
                                 const char *const *ai_moves,
                                 int ai_move_count);
void pokemon_stop_battle(void);
void pokemon_get_state(pkm_battle_state_t *out);
void pokemon_resolve_turn(const char *player_skill_input,
                          const char *ai_skill_input,
                          pkm_turn_result_t *out);

#ifdef __cplusplus
}
#endif
