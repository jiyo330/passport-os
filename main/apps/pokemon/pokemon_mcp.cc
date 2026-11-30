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

void add_pokemon_info(cJSON *obj, const pkm_species_t *sp, int hp, int max_hp) {
    cJSON_AddStringToObject(obj, "name", sp->name);
    cJSON_AddStringToObject(obj, "type", pokemon_type_name(sp->type));
    cJSON_AddNumberToObject(obj, "hp", hp);
    cJSON_AddNumberToObject(obj, "max_hp", max_hp);
    cJSON *moves = cJSON_AddArrayToObject(obj, "moves");
    for (int i = 0; i < PKM_MOVE_COUNT; ++i) {
        cJSON_AddItemToArray(moves, cJSON_CreateString(sp->moves[i].name));
    }
}

const char *eff_label(float eff) {
    if (eff > 1.2f) return "效果拔群";
    if (eff < 0.8f) return "效果不佳";
    return "普通";
}

const char *const schemas[] = {
    R"({"name":"self.pokemon.status","description":"Get current Pokemon battle status on the device (active state, round, player Pokemon HP & 4 moves, AI opponent Pokemon HP & 4 moves, winner). Call when user asks about the Pokemon battle or before replying if unsure of current moves.","inputSchema":{"type":"object","properties":{},"additionalProperties":false}})",
    R"({"name":"self.pokemon.turn","description":"Execute one Pokemon battle turn locally on the device. MUST be called whenever the player shouts or picks a Pokemon skill in battle; NEVER invent damage or HP yourself. Pass player_skill (the move name spoken by the player) and optionally ai_skill (one of your own Pokemon's 4 moves to counterattack). Reply in an energetic Pokemon trainer voice based strictly on the returned damage, effectiveness, remaining HP, and winner.","inputSchema":{"type":"object","properties":{"player_skill":{"type":"string","description":"Move name or 1-4 spoken by the player"},"ai_skill":{"type":"string","description":"Optional counterattack move name from your Pokemon's 4 moves"}},"required":["player_skill"],"additionalProperties":false}})",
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
    const bool is_turn = !std::strcmp(tool, "self.pokemon.turn");
    if (!is_status && !is_turn) return {};
    if (!cJSON_IsObject(args)) return fail("参数格式错误");

    if (is_status) {
        pkm_battle_state_t st{};
        pokemon_get_state(&st);
        Json value(cJSON_CreateObject(), cJSON_Delete);
        cJSON_AddBoolToObject(value.get(), "active", st.active);
        if (!st.active) {
            cJSON_AddStringToObject(value.get(), "hint", "设备当前未打开宝可梦对战，请先在应用列表打开「精灵对战」并选择宝可梦。");
            return reply(value.get());
        }
        cJSON_AddNumberToObject(value.get(), "round", st.round);
        cJSON_AddBoolToObject(value.get(), "finished", st.finished);
        cJSON_AddStringToObject(value.get(), "winner",
                                st.winner == 1 ? "player" : st.winner == 2 ? "ai" : "none");
        cJSON *player = cJSON_AddObjectToObject(value.get(), "player");
        add_pokemon_info(player, pokemon_get_species(st.player_idx), st.player_hp, st.player_max_hp);
        cJSON *ai = cJSON_AddObjectToObject(value.get(), "ai_opponent");
        add_pokemon_info(ai, pokemon_get_species(st.ai_idx), st.ai_hp, st.ai_max_hp);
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
    const pkm_species_t *pl_sp = pokemon_get_species(st.player_idx);
    const pkm_species_t *ai_sp = pokemon_get_species(st.ai_idx);

    Json value(cJSON_CreateObject(), cJSON_Delete);
    cJSON_AddBoolToObject(value.get(), "ok", true);
    cJSON_AddNumberToObject(value.get(), "round", res.round);
    cJSON_AddStringToObject(value.get(), "first_attacker", res.player_first ? "player" : "ai");

    cJSON *p = cJSON_AddObjectToObject(value.get(), "player_action");
    cJSON_AddStringToObject(p, "pokemon", pl_sp->name);
    cJSON_AddStringToObject(p, "move", res.player_move);
    cJSON_AddNumberToObject(p, "damage_dealt", res.player_damage);
    cJSON_AddNumberToObject(p, "healed", res.player_heal);
    cJSON_AddStringToObject(p, "effectiveness", eff_label(res.player_eff));
    cJSON_AddBoolToObject(p, "critical", res.player_crit);
    cJSON_AddNumberToObject(p, "hp_left", res.player_hp);
    cJSON_AddNumberToObject(p, "max_hp", res.player_max_hp);

    cJSON *a = cJSON_AddObjectToObject(value.get(), "ai_action");
    cJSON_AddStringToObject(a, "pokemon", ai_sp->name);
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
