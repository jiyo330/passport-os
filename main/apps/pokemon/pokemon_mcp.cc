#include "apps/pokemon/pokemon_mcp.h"
#include "apps/pokemon/pokemon_core.h"

#include <cstring>
#include <memory>
#include <string>

namespace pokemon {
namespace {

using Json = std::unique_ptr<cJSON, decltype(&cJSON_Delete)>;

std::string print(cJSON *value) {
    char *s = cJSON_PrintUnformatted(value);
    std::string out = s ? s : "{}";
    cJSON_free(s);
    return out;
}

std::string reply(cJSON *value, bool error = false) {
    Json result(cJSON_CreateObject(), cJSON_Delete);
    cJSON *content = cJSON_AddArrayToObject(result.get(), "content");
    cJSON *item = cJSON_CreateObject();
    cJSON_AddItemToArray(content, item);
    cJSON_AddStringToObject(item, "type", "text");
    const std::string text = print(value);
    cJSON_AddStringToObject(item, "text", text.c_str());
    cJSON_AddBoolToObject(result.get(), "isError", error);
    return print(result.get());
}

std::string fail(const char *message) {
    Json value(cJSON_CreateObject(), cJSON_Delete);
    cJSON_AddBoolToObject(value.get(), "ok", false);
    cJSON_AddStringToObject(value.get(), "error", message);
    return reply(value.get(), true);
}

void add_fighter_info(cJSON *obj, const pkm_fighter_t &f) {
    cJSON_AddStringToObject(obj, "name", f.name);
    cJSON_AddStringToObject(obj, "type", pokemon_type_name(f.type));
    cJSON_AddNumberToObject(obj, "hp", f.hp);
    cJSON_AddNumberToObject(obj, "max_hp", f.max_hp);
    cJSON *moves = cJSON_AddArrayToObject(obj, "moves");
    for (int i = 0; i < PKM_MOVE_COUNT; ++i) {
        cJSON_AddItemToArray(moves, cJSON_CreateString(f.moves[i].name));
    }
}

int parse_move_array(const cJSON *arr, const char *out[PKM_MOVE_COUNT]) {
    if (!cJSON_IsArray(arr)) return 0;
    int count = 0;
    for (const cJSON *item = arr->child; item && count < PKM_MOVE_COUNT; item = item->next) {
        if (cJSON_IsString(item) && item->valuestring[0]) {
            out[count++] = item->valuestring;
        }
    }
    return count;
}

const char *eff_label(float eff) {
    if (eff > 1.2f) return "效果拔群";
    if (eff < 0.4f) return "几乎无效";
    if (eff < 0.8f) return "效果不佳";
    return "普通";
}

const char *const schemas[] = {
    R"({"name":"self.pokemon.status","description":"Get Pokemon app status (selecting or in battle), previewed Pokemon, and current HP/moves for both sides.","inputSchema":{"type":"object","properties":{},"additionalProperties":false}})",
    R"({"name":"self.pokemon.select","description":"Start a Pokemon battle with ANY Pokemon across all generations spoken by the player! MUST call when player picks a Pokemon by voice (e.g. '用超梦', '皮卡丘打烈空坐', '就这只'). Built-in 12 have sprites; for ANY other Pokemon, supply its Chinese player_type (one of 18 types) and 4 Chinese signature moves in player_moves (and optionally ai_pokemon, ai_type, ai_moves).","inputSchema":{"type":"object","properties":{"player_pokemon":{"type":"string","description":"Player Pokemon Chinese name, or '当前' to use previewed"},"player_type":{"type":"string","description":"One of 18 Chinese types"},"player_moves":{"type":"array","items":{"type":"string"},"maxItems":4},"ai_pokemon":{"type":"string","description":"Optional AI opponent Pokemon name"},"ai_type":{"type":"string"},"ai_moves":{"type":"array","items":{"type":"string"},"maxItems":4}},"required":["player_pokemon"],"additionalProperties":false}})",
    R"({"name":"self.pokemon.turn","description":"Execute one Pokemon battle turn locally on the device. MUST be called whenever the player shouts a move in battle; NEVER invent damage or HP. Pass player_skill and optionally ai_skill (one of your Pokemon's 4 moves). Reply briefly like a Pokemon trainer using the exact returned HP and damage.","inputSchema":{"type":"object","properties":{"player_skill":{"type":"string"},"ai_skill":{"type":"string"}},"required":["player_skill"],"additionalProperties":false}})",
};

} // namespace

size_t tool_count() {
    return sizeof(schemas) / sizeof(schemas[0]);
}

const char *tool_schema(size_t index) {
    return index < tool_count() ? schemas[index] : nullptr;
}

std::string call(const char *tool, const cJSON *args) {
    const bool is_status = !std::strcmp(tool, "self.pokemon.status");
    const bool is_select = !std::strcmp(tool, "self.pokemon.select");
    const bool is_turn = !std::strcmp(tool, "self.pokemon.turn");
    if (!is_status && !is_select && !is_turn) return {};
    if (!cJSON_IsObject(args)) return fail("参数格式错误");

    if (is_status) {
        pkm_battle_state_t st{};
        pokemon_get_state(&st);
        Json value(cJSON_CreateObject(), cJSON_Delete);
        cJSON_AddBoolToObject(value.get(), "in_battle", st.active);
        if (!st.active) {
            const pkm_species_t *prev = pokemon_get_species(st.preview_idx);
            cJSON_AddStringToObject(value.get(), "phase", "selecting");
            cJSON_AddStringToObject(value.get(), "preview_pokemon", prev ? prev->name : "皮卡丘");
            cJSON_AddStringToObject(value.get(), "hint", "当前正在选人阶段，请玩家说出任意想出战的宝可梦名字后调用 self.pokemon.select。");
            return reply(value.get());
        }
        cJSON_AddStringToObject(value.get(), "phase", st.finished ? "finished" : "battling");
        cJSON_AddNumberToObject(value.get(), "round", st.round);
        cJSON_AddBoolToObject(value.get(), "finished", st.finished);
        cJSON_AddStringToObject(value.get(), "winner",
                                st.winner == 1 ? "player" : st.winner == 2 ? "ai" : "none");
        cJSON *player = cJSON_AddObjectToObject(value.get(), "player");
        add_fighter_info(player, st.player);
        cJSON *ai = cJSON_AddObjectToObject(value.get(), "ai_opponent");
        add_fighter_info(ai, st.ai);
        return reply(value.get());
    }

    if (is_select) {
        const auto *pl_name = cJSON_GetObjectItemCaseSensitive(args, "player_pokemon");
        if (!cJSON_IsString(pl_name) || !pl_name->valuestring[0]) {
            return fail("请提供玩家选择的宝可梦名字 player_pokemon");
        }
        const auto *pl_type = cJSON_GetObjectItemCaseSensitive(args, "player_type");
        const auto *pl_moves_arr = cJSON_GetObjectItemCaseSensitive(args, "player_moves");
        const char *pl_moves[PKM_MOVE_COUNT] = {};
        const int pl_move_n = parse_move_array(pl_moves_arr, pl_moves);

        const auto *ai_name = cJSON_GetObjectItemCaseSensitive(args, "ai_pokemon");
        const auto *ai_type = cJSON_GetObjectItemCaseSensitive(args, "ai_type");
        const auto *ai_moves_arr = cJSON_GetObjectItemCaseSensitive(args, "ai_moves");
        const char *ai_moves[PKM_MOVE_COUNT] = {};
        const int ai_move_n = parse_move_array(ai_moves_arr, ai_moves);

        pokemon_start_custom_battle(
            pl_name->valuestring,
            cJSON_IsString(pl_type) ? pl_type->valuestring : nullptr,
            pl_moves, pl_move_n,
            cJSON_IsString(ai_name) ? ai_name->valuestring : nullptr,
            cJSON_IsString(ai_type) ? ai_type->valuestring : nullptr,
            ai_moves, ai_move_n);

        pkm_battle_state_t st{};
        pokemon_get_state(&st);
        Json value(cJSON_CreateObject(), cJSON_Delete);
        cJSON_AddBoolToObject(value.get(), "ok", true);
        cJSON_AddStringToObject(value.get(), "summary", st.last_summary);
        cJSON *player = cJSON_AddObjectToObject(value.get(), "player");
        add_fighter_info(player, st.player);
        cJSON *ai = cJSON_AddObjectToObject(value.get(), "ai_opponent");
        add_fighter_info(ai, st.ai);
        return reply(value.get());
    }

    const auto *player_skill = cJSON_GetObjectItemCaseSensitive(args, "player_skill");
    if (!cJSON_IsString(player_skill) || !player_skill->valuestring[0]) {
        return fail("缺少玩家喊出的技能名 player_skill");
    }
    const auto *ai_skill = cJSON_GetObjectItemCaseSensitive(args, "ai_skill");
    const char *ai_skill_str = cJSON_IsString(ai_skill) ? ai_skill->valuestring : nullptr;

    pkm_turn_result_t res{};
    pokemon_resolve_turn(player_skill->valuestring, ai_skill_str, &res);
    if (!res.ok) return fail(res.error);

    pkm_battle_state_t st{};
    pokemon_get_state(&st);

    Json value(cJSON_CreateObject(), cJSON_Delete);
    cJSON_AddBoolToObject(value.get(), "ok", true);
    cJSON_AddNumberToObject(value.get(), "round", res.round);
    cJSON_AddStringToObject(value.get(), "first_attacker", res.player_first ? "player" : "ai");

    cJSON *p = cJSON_AddObjectToObject(value.get(), "player_action");
    cJSON_AddStringToObject(p, "pokemon", st.player.name);
    cJSON_AddStringToObject(p, "move", res.player_move);
    cJSON_AddNumberToObject(p, "damage_dealt", res.player_damage);
    cJSON_AddNumberToObject(p, "healed", res.player_heal);
    cJSON_AddStringToObject(p, "effectiveness", eff_label(res.player_eff));
    cJSON_AddBoolToObject(p, "critical", res.player_crit);
    cJSON_AddNumberToObject(p, "hp_left", res.player_hp);
    cJSON_AddNumberToObject(p, "max_hp", res.player_max_hp);

    cJSON *a = cJSON_AddObjectToObject(value.get(), "ai_action");
    cJSON_AddStringToObject(a, "pokemon", st.ai.name);
    cJSON_AddStringToObject(a, "move", res.ai_move);
    cJSON_AddNumberToObject(a, "damage_dealt", res.ai_damage);
    cJSON_AddNumberToObject(a, "healed", res.ai_heal);
    cJSON_AddStringToObject(a, "effectiveness", eff_label(res.ai_eff));
    cJSON_AddBoolToObject(a, "critical", res.ai_crit);
    cJSON_AddNumberToObject(a, "hp_left", res.ai_hp);
    cJSON_AddNumberToObject(a, "max_hp", res.ai_max_hp);

    cJSON_AddBoolToObject(value.get(), "finished", res.finished);
    cJSON_AddStringToObject(value.get(), "winner",
                            res.winner == 1 ? "player" : res.winner == 2 ? "ai" : "none");
    cJSON_AddStringToObject(value.get(), "summary", res.summary);
    return reply(value.get());
}

} // namespace pokemon
