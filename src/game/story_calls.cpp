// what the story tells the game to do, and what it asks
#include <algorithm>
#include <cmath>
#include <format>
#include <map>
#include <utility>
#include <numbers>

#include "formats/text.hpp"
#include "game/game.hpp"
#include "rpg/treasure.hpp"
#include "world/buildings.hpp"
#include "world/lighting.hpp"

namespace game
{
namespace
{
constexpr const char* player_name = "player";
constexpr const char* player_object = "CHARACTER_Player";
constexpr const char* engine_object = "ENGINE_Divinity";

const std::string& get_text(std::span<const story::Value> parameters, std::size_t index)
{
	static const std::string none;
	const std::string* const text = index < parameters.size() ? std::get_if<std::string>(&parameters[index]) : nullptr;
	return text ? *text : none;
}

// The name of something in the game: without the kind before it, and in lower case.
std::string get_name(std::span<const story::Value> parameters, std::size_t index)
{
	const std::string& object = get_text(parameters, index);
	const std::size_t start = object.find('_');
	return formats::to_lower(start == std::string::npos ? object : object.substr(start + 1));
}

float get_number(std::span<const story::Value> parameters, std::size_t index)
{
	if (index >= parameters.size()) return 0.0f;
	if (const int32_t* const integer = std::get_if<int32_t>(&parameters[index])) return float(*integer);
	if (const float* const real = std::get_if<float>(&parameters[index])) return *real;
	return 0.0f;
}

int32_t get_integer(std::span<const story::Value> parameters, std::size_t index)
{
	const int32_t* const integer = index < parameters.size() ? std::get_if<int32_t>(&parameters[index]) : nullptr;
	return integer ? *integer : int32_t(get_number(parameters, index));
}

// some rules leave out that the engine is meant
std::span<const story::Value> skip_engine(std::span<const story::Value> parameters)
{
	return get_text(parameters, 0) == engine_object ? parameters.subspan(1) : parameters;
}

constexpr uint64_t shake_ticks = 48;
} // namespace

void Game::add_story_calls()
{
	story_calls = {
		{"SetGlobalEvent", &Game::call_set_global_event},
		{"ClearGlobalEvent", &Game::call_clear_global_event},
		{"LaunchTimer", &Game::call_launch_timer},
		{"StartDialog", &Game::call_start_dialog},
		{"CloseDialog", &Game::call_close_dialog},
		{"CharacterStartDialog", &Game::call_character_start_dialog},
		{"CharacterSetDialog", &Game::call_character_set_dialog},
		{"CharacterSetScript", &Game::call_character_set_script},
		{"CharacterSetOnStage", &Game::call_character_set_on_stage},
		{"CharacterTeleport", &Game::call_character_teleport},
		{"CharacterTeleportNoLoadingScreen", &Game::call_character_teleport},
		{"CharacterTeleportOutOfSightRunTo", &Game::call_character_come_unseen},
		{"CharacterStopFollow", &Game::call_character_cancel_orders},
		{"CharacterTrackTargetBysight", &Game::call_watch_for},
		{"CharacterStopTrackTargetBysight", &Game::call_stop_watching},
		{"CharacterLookAtTrigger", &Game::call_character_look_at_point},
		{"CharacterUseItemInWorld", &Game::call_use_item_in_world},
		{"CharacterUnequipFromSlot", &Game::call_take_off},
		{"CharacterSetEnd", &Game::call_set_mana},
		{"LaunchCountDownTimer", &Game::call_launch_countdown},
		{"EngineStopCountDownTimer", &Game::call_stop_countdown},
		{"BuildingMoveToTrigger", &Game::call_building_move},
		{"BuildingLinkCharacter", &Game::call_building_link},
		{"BuildingUnlinkCharacter", &Game::call_building_unlink},
		{"BuildingRegisterAsSummon", &Game::call_building_join},
		{"BuildingUnregisterAsSummon", &Game::call_building_leave},
		{"EngineShowPath", &Game::call_show_path},
		{"EngineGameOver", &Game::call_game_over},
		{"EngineShutDown", &Game::call_shut_down},
		{"BuildingSetOnStage", &Game::call_show_building},
		{"BuildingSetOffStage", &Game::call_hide_building},
		{"EngineChangeRegionAndMorph", &Game::call_teleport_and_change_form},
		{"CharacterMoveToTrigger", &Game::call_character_walk_to_trigger},
		{"CharacterRunToTrigger", &Game::call_character_run_to_trigger},
		{"CharacterMoveToAndTalk", &Game::call_character_move_to_and_talk},
		{"CharacterPlayAnimation", &Game::call_character_play_animation},
		{"CharacterLookAtCharacter", &Game::call_character_look_at_character},
		{"CharacterCancelOsirisControl", &Game::call_character_cancel_orders},
		{"CharacterSetWalkingSpeed", &Game::call_character_set_walking_speed},
		{"CharacterSetRunningSpeed", &Game::call_character_set_running_speed},
		{"CharacterIsQuestNPC", &Game::call_character_set_quest_mark},
		{"CharacterDies", &Game::call_character_dies},
		{"CharacterDiesWithLoot", &Game::call_character_dies},
		{"CharacterSetCanAttack", &Game::call_character_set_can_attack},
		{"CharacterSetCanReceiveDamage", &Game::call_character_set_can_be_hurt},
		{"CharacterSetVitality", &Game::call_character_set_health},
		{"CharacterSetCanDie", &Game::call_character_set_can_die},
		{"EngineCreateCharacterPrototypeOnTrigger", &Game::call_create_character},
		{"CharacterCreateOutOfSight", &Game::call_create_character_unseen},
		{"CharacterSetCombatModePeace", &Game::call_character_make_peace},
		{"CharacterEquipItemPrototype", &Game::call_character_equip},
		{"TriggerKillCharactersOfPrototype", &Game::call_kill_prototype_in_area},
		{"CharacterSetCanBeAttacked", &Game::call_character_set_can_be_attacked},
		{"SetCharacterAlignmentToFaction", &Game::call_align_character_to_faction},
		{"SetCharacterAlignmentToCharacter", &Game::call_align_character_to_character},
		{"SetFactionAlignmentToFaction", &Game::call_align_faction_to_faction},
		{"SetFactionAlignmentToCharacter", &Game::call_align_faction_to_character},
		{"CharacterAddQuest", &Game::call_add_quest},
		{"CharacterSetQuestStatus", &Game::call_set_quest_status},
		{"CharacterAddGold", &Game::call_add_gold},
		{"CharacterAddItemsFromPrototype", &Game::call_add_items},
		{"CharacterOpenTradeWindow", &Game::call_open_trade},
		{"EngineOpenInterfaceSkillTrainers", &Game::call_open_training},
		{"EngineOpenInterfaceAlchemy", &Game::call_open_alchemy},
		{"EngineOpenInterfaceEnchantments", &Game::call_open_enchanting},
		{"EngineAddEnchantmentFormula", &Game::call_add_formula},
		{"EngineFadeOut", &Game::call_fade_out},
		{"EngineFadeIn", &Game::call_fade_in},
		{"EngineOpenInterfaceNecromancer", &Game::call_open_necromancy},
		{"CharacterSetTrainerSkillLimit", &Game::call_set_lesson_limit},
		{"CharacterGenerateTreasure", &Game::call_generate_treasure},
		{"CharacterClearGeneratedInventory", &Game::call_clear_inventory},
		{"CharacterAddCharacterOpinion", &Game::call_add_opinion},
		{"CharacterRemoveItemsOfPrototype", &Game::call_remove_items},
		{"CharacterAddExperience", &Game::call_add_experience},
		{"CharacterSetSkillLevel", &Game::call_set_skill_level},
		{"CharacterAddStatPoints", &Game::call_add_stat_points},
		{"CharacterAddSkillPoints", &Game::call_add_skill_points},
		{"CharacterSetStatVitality", &Game::call_set_vitality},
		{"CharacterSetStatStrength", &Game::call_set_strength},
		{"CharacterSetStatDexterity", &Game::call_set_dexterity},
		{"CharacterSetStatIntelligence", &Game::call_set_intelligence},
		{"CharacterSetStatFatigue", &Game::call_set_spirit},
		{"TriggerRegisterForCharacter", &Game::call_register_trigger},
		{"TriggerUnregisterForCharacter", &Game::call_unregister_trigger},
		{"ItemSetOnStage", &Game::call_item_set_on_stage},
		{"ItemLock", &Game::call_item_lock},
		{"ItemUnlock", &Game::call_item_unlock},
		{"ItemSetLock", &Game::call_item_set_lock},
		{"ItemSetOpen", &Game::call_item_set_open},
		{"ItemSetCanInteract", &Game::call_item_set_can_interact},
		{"ItemMoveToCharacter", &Game::call_item_move_to},
		{"ItemMoveToContainer", &Game::call_item_move_to},
		{"ItemMoveToWorld", &Game::call_item_move_to_world},
		{"EngineScenerySetOnStage", &Game::call_scenery_set_on_stage},
		{"EngineScenerySetOffStage", &Game::call_scenery_set_off_stage},
		{"EngineShowMessageBox", &Game::call_show_message},
		{"EngineCloseMessageBox", &Game::call_close_message},
		{"SetSubtitle", &Game::call_set_subtitle},
		{"EnginePlayVideo", &Game::call_play_video},
		{"EngineOpenInterfaceIllusionist", &Game::call_open_illusionist},
		{"EngineOpenInterfaceCharacterCreation", &Game::call_create_hero},
		{"CharacterAddInitialExperience", &Game::call_add_first_experience},
		{"CharacterAddInitialSkillpoints", &Game::call_add_first_skill_points},
		{"EngineCameraSnapToTrigger", &Game::call_camera_shot},
		{"EngineCameraSnapToTriggerNoLoading", &Game::call_camera_shot},
		{"EngineCameraSnapStop", &Game::call_camera_shot_stop},
		{"PlatFormMoveToTrigger", &Game::call_platform_move},
		{"PlatFormMoveSinToTrigger", &Game::call_platform_move_smoothly},
		{"ItemPlayAnimation", &Game::call_item_play_animation},
		{"ItemLinkToItem", &Game::call_item_link},
		{"ItemLinkToCharacter", &Game::call_item_link_to_character},
		{"ItemFade", &Game::call_item_vanish},
		{"TriggerPreventSpawning", &Game::call_prevent_encounter},
		{"TriggerForceRespawn", &Game::call_repeat_encounter},
		{"CharacterMoveTo", &Game::call_character_move_to},
		{"CharacterFollowCharacter", &Game::call_character_follow},
		{"CharacterLookAtTriggerDirection", &Game::call_character_look_along},
		{"CharacterSetFreezePhysics", &Game::call_character_set_fixed},
		{"CharacterApplyDamage", &Game::call_character_apply_damage},
		{"CharacterAddDragonSkillPoints", &Game::call_add_dragon_points},
		{"CharacterSetSkillCap", &Game::call_set_skill_cap},
		{"TriggerDamageEffectUseRegistered", &Game::call_area_set_choosy},
		{"EngineCameraShake", &Game::call_camera_shake},
		{"EngineSetLightOnStage", &Game::call_switch_lamp},
		{"EngineUpgradeBattletowerPlatform", &Game::call_upgrade_platform},
		{"EngineEnableDragonStone", &Game::call_enable_dragon_stone},
		{"CharacterUseItemInInventory", &Game::call_use_own_item},
		{"SetLightSettings", &Game::call_set_lighting},
		{"EngineCutsceneStart", &Game::call_cutscene_start},
		{"EngineCutsceneStop", &Game::call_cutscene_stop},
		{"EngineAutosave", &Game::call_autosave},
		{"EngineSoundEvent", &Game::call_sound},
		{"CharacterSoundEvent", &Game::call_character_sound},
		{"ItemSoundEvent", &Game::call_item_sound},
		{"EngineLoadSoundBank", &Game::call_load_sound_bank},
		{"ShowMarker", &Game::call_show_marker},
		{"CharacterEnableMorphToDragon", &Game::call_allow_dragon},
		{"EngineMorphToDragon", &Game::call_change_form},
		{"TriggerSetEnableAntiDragon", &Game::call_set_dragon_zone},
		{"ItemSetWaypointActive", &Game::call_set_shrine_active},
		{"ItemSetWaypointDiscovered", &Game::call_set_shrine_known},
		{"CharacterPlayEffect", &Game::call_character_effect},
		{"CharacterStopEffect", &Game::call_character_stop_effect},
		{"TriggerPlayEffect", &Game::call_trigger_effect},
		{"TriggerStopEffect", &Game::call_trigger_stop_effect},
		{"ItemPlayEffect", &Game::call_item_effect},
		{"ItemStopEffect", &Game::call_item_stop_effect},
		{"HideMarker", &Game::call_hide_marker},
		{"ItemActivateDoorMarker", &Game::call_show_door_marker},
		{"RemoveDiscoveredMarkers", &Game::call_forget_markers},
		{"RemoveMainRegionDiscoveredMarkers", &Game::call_forget_markers},
		{"EngineUnloadSoundBank", &Game::call_unload_sound_bank},
		{"TriggerSoundPointDeactivate", &Game::call_stop_sound_point},
		{"TriggerSoundPointActivate", &Game::call_start_sound_point},
		{"EnginePainEffectStart", &Game::call_pain_start},
		{"EnginePainEffectStop", &Game::call_pain_stop},
		{"EngineDragonSlowMode", &Game::call_dragon_slow},
		{"EngineSetCreatureBonusType", &Game::call_creature_bonus},
		{"CharacterSetLight", &Game::call_character_light},
		{"TriggerSpawnLight", &Game::call_light_add},
		{"TriggerRemoveLight", &Game::call_light_remove},
		{"EngineTrapActivate", &Game::call_trap_run},
		{"EngineTrapSetToFrame", &Game::call_trap_set},
		// doors that nobody may touch for a while
		{"ItemAllowPlayerReaction", &Game::call_item_set_can_interact},
		// what only makes sense for the original
		{"EngineSetFallOffSystem", &Game::call_nothing},
		{"EngineMapItemToButton", &Game::call_nothing},
		{"EngineFlushNotifications", &Game::call_clear_notice},
		{"EngineEnableHintCategory", &Game::call_nothing},
		// players may choose what is in their hands whenever they want
		{"EngineMapWeaponSetToButton", &Game::call_nothing},
		{"EngineAllowSkillScreen", &Game::call_nothing},
		{"EngineCheckCrc", &Game::call_nothing},
		{"EnginePreloadDialog", &Game::call_nothing},
		{"EngineUnloadDialog", &Game::call_nothing},
		{"EnginePreloadEffect", &Game::call_nothing},
		{"CharacterLoadCustomAnimation", &Game::call_nothing},
		{"CharacterClearCustomAnimation", &Game::call_nothing},
		{"EngineSetGarbageMultiplier", &Game::call_nothing},
		{"EngineClearGarbage", &Game::call_nothing},
		{"ItemSetForceLoaded", &Game::call_nothing},
		// it only hides what is loaded in advance and isn't there yet
		{"ItemSetVisible", &Game::call_nothing},
		{"EnginePlatformForceLoad", &Game::call_nothing},
		{"EnginePlatformForceUnload", &Game::call_nothing},
		{"CharacterSetMorphInMem", &Game::call_nothing},
		// comes with the event that the player is a Dragon Knight, which decides it
		{"CharacterSetLowJump", &Game::call_nothing},
		// the dialogs decide it anyway
		{"CharacterSetCanTrade", &Game::call_nothing},
		{"CharacterDisableCulling", &Game::call_nothing},
		{"CharacterEnableCulling", &Game::call_nothing},
		{"BuildingDisableCulling", &Game::call_nothing},
		{"TriggerSetCharacterCulling", &Game::call_nothing},
		{"TriggerSetSceneryCulled", &Game::call_nothing},
		{"TriggerSetFFCulled", &Game::call_nothing},
		{"EngineStopRecording", &Game::call_nothing},
		{"EngineCompletedAchievement", &Game::call_nothing},
	};
}

void Game::call(const std::string& name, Values parameters)
{
	const auto function = story_calls.find(name);
	if (function != story_calls.end()) (this->*function->second)(parameters);
	// once is enough
	else if (unknown_calls.insert(name).second) problems.push_back(std::format("{} doesn't do anything yet", name));
}

int Game::count_items(const std::string& prototype) const
{
	int count = 0;
	for (const rpg::Hero& hero : heroes) count += hero.inventory.count(prototype);
	return count;
}

bool Game::query(const std::string& name, std::span<story::Value> parameters)
{
	const rpg::Hero& hero = own_hero();
	if (name == "IsPlayerFemale") parameters.back() = int32_t(hero.is_female ? 1 : 0);
	else if (name == "IsXBox") parameters.back() = int32_t(0);
	// whether the players come from the first game
	else if (name == "ContinuedFromED") parameters.back() = int32_t(0);
	else if (name == "CharacterGetGold") parameters.back() = int32_t(hero.gold);
	else if (name == "CharacterGetItemPrototypeAmount") parameters.back() = int32_t(count_items(get_name(parameters, 1)));
	else if (name == "CharacterCheckTriggerForEnemies")
	{
		if (!simulation) return false;
		const sim::Characters& characters = *simulation->get_characters();
		const std::string character = get_name(parameters, 0);
		const std::optional<std::size_t> index = find_character(character);
		if (!index && character != player_name) return false;
		const sim::CharacterId id = index ? sim::Characters::to_id(*index) : sim::CharacterId(acting);
		const std::string area = get_name(parameters, 1);
		for (std::size_t i = 0; i < characters.get_count(); i++)
		{
			const sim::CharacterId other = sim::Characters::to_id(i);
			if (characters.is_alive(other) && characters.are_enemies(id, other) && is_in_area(area, characters.get_state(i).position)) return true;
		}
		return false;
	}
	else if (name == "CharacterGetVitality" || name == "BuildingGetVitality" || name == "CharacterGetMaxHitPoints")
	{
		// the first ones are parts of it, from 0 to 1
		const bool is_part = name != "CharacterGetMaxHitPoints";
		const std::string character = get_name(parameters, 0);
		if (character == player_name) parameters.back() = is_part ? std::clamp(hero.health / float(rpg::get_max_health(hero)), 0.0f, 1.0f) : float(rpg::get_max_health(hero));
		else
		{
			const std::optional<std::size_t> index = find_character(name == "BuildingGetVitality" ? std::string(world::building_start) + character : character);
			if (!index) return false;
			const sim::CharacterState& state = simulation->get_characters()->get_state(*index);
			parameters.back() = is_part ? state.health / std::max(state.max_health, 1.0f) : state.max_health;
		}
	}
	// what somebody owes is just a negative experience with us
	else if (name == "CharacterGetXPDebt") parameters.back() = int32_t(0);
	else if (name == "CharacterGetStatVitality") parameters.back() = int32_t(hero.stats.vitality);
	else if (name == "CharacterGetStatStrength") parameters.back() = int32_t(hero.stats.strength);
	else if (name == "CharacterGetStatDexterity") parameters.back() = int32_t(hero.stats.dexterity);
	else if (name == "CharacterGetStatIntelligence") parameters.back() = int32_t(hero.stats.intelligence);
	else if (name == "CharacterGetStatFatigue") parameters.back() = int32_t(hero.stats.spirit);
	else if (name == "CharacterGetLevel") parameters.back() = int32_t(hero.level);
	else if (name == "CharacterGetXP") parameters.back() = int32_t(hero.experience);
	else if (name == "CharacterGetSkillCap") parameters.back() = int32_t(rpg::get_skill_cap(hero, get_text(parameters, 1)));
	else if (name == "CharacterGetSkillLevel") parameters.back() = int32_t(rpg::get_skill_level(hero, get_text(parameters, 1)));
	else if (name == "IsDragon") return is_dragon(acting);
	else if (name.starts_with("CharacterGet")) parameters.back() = int32_t(0);
	else
	{
		if (unknown_calls.insert(name).second) problems.push_back(std::format("Nobody can answer {} yet", name));
		return false;
	}
	return true;
}

void Game::call_set_global_event(Values parameters)
{
	set_event(get_name(parameters, 0), true);
}

void Game::call_clear_global_event(Values parameters)
{
	set_event(get_name(parameters, 0), false);
}

void Game::call_launch_timer(Values parameters)
{
	const std::string& name = get_text(parameters, 2);
	const std::string lower_name = formats::to_lower(name);
	// it begins again
	std::erase_if(timers, [&](const Timer& timer) { return formats::to_lower(timer.name) == lower_name; });
	timers.push_back({.name = name, .end_tick = tick_count + uint64_t(std::max(get_number(parameters, 1), 0.0f) * float(sim::ticks_per_second)) + 1});
}

void Game::call_start_dialog(Values parameters)
{
	begin_dialog(get_text(parameters, 1));
}

void Game::call_close_dialog(Values)
{
	end_dialog(true);
}

void Game::call_character_start_dialog(Values parameters)
{
	const std::optional<std::size_t> character = find_character(get_name(parameters, 0));
	if (character && !get_dialog_name(*character).empty()) begin_dialog(get_dialog_name(*character));
}

void Game::call_character_set_dialog(Values parameters)
{
	character_records[get_name(parameters, 0)].dialog = get_text(parameters, 1);
}

void Game::call_character_set_script(Values parameters)
{
	const std::string name = get_name(parameters, 0);
	character_records[name].script = get_text(parameters, 1);
	if (!simulation) return;
	if (const std::optional<std::size_t> character = simulation->get_characters()->find_index(name)) simulation->get_characters()->set_script(*character, get_text(parameters, 1));
}

void Game::call_character_set_on_stage(Values parameters)
{
	set_character_on_stage(get_name(parameters, 0), get_integer(parameters, 1) != 0);
}

void Game::set_character_on_stage(const std::string& name, bool is_on_stage)
{
	CharacterRecord& record = character_records[name];
	record.is_on_stage = is_on_stage;
	const std::optional<std::size_t> character = simulation ? simulation->get_characters()->find_index(name) : std::nullopt;
	if (character) simulation->get_characters()->set_on_stage(*character, *record.is_on_stage && (!record.place || is_here(record.place->level_directory)));
}

void Game::call_character_teleport(Values parameters)
{
	move_character(get_name(parameters, 0), get_name(parameters, 1));
}

void Game::call_show_building(Values parameters)
{
	set_building_on_stage(get_name(parameters, 0), true);
}

void Game::call_hide_building(Values parameters)
{
	set_building_on_stage(get_name(parameters, 0), false);
}

void Game::call_teleport_and_change_form(Values parameters)
{
	const bool becomes_dragon = !is_dragon(acting);
	move_character(player_name, get_name(parameters, 1));
	if (level_request) arrives_as_dragon = becomes_dragon;
	else change_form();
}

void Game::call_character_walk_to_trigger(Values parameters)
{
	order_character(get_name(parameters, 0), get_name(parameters, 1), false, get_text(parameters, 2));
}

void Game::call_character_run_to_trigger(Values parameters)
{
	order_character(get_name(parameters, 0), get_name(parameters, 1), true, get_text(parameters, 2));
}

void Game::order_character(const std::string& name, const std::string& point_name, bool runs, const std::string& text)
{
	const world::Point* const point = find_point(point_name);
	if (!point || name == player_name) return;
	character_records[name].leader.clear();
	const std::optional<std::size_t> character = find_character(name);
	const bool can_walk = character && is_here(point->level_directory);
	// whoever comes back later finds it there
	character_records[name].place = LevelRequest{.level_directory = point->level_directory, .position = point->position, .yaw = std::atan2(point->direction.x, point->direction.y)};
	if (can_walk) simulation->get_characters()->order_walk(*character, point->position, runs, text);
	else if (!text.empty()) raise("CharacterTextEvent", {"CHARACTER_" + name, text});
}

void Game::call_character_move_to_and_talk(Values parameters)
{
	// it would have to get there first, but the story only goes on after the dialog
	begin_dialog(get_text(parameters, 2));
}

void Game::call_character_play_animation(Values parameters)
{
	const std::string name = get_name(parameters, 0);
	const std::string& text = get_text(parameters, 2);
	if (const std::optional<std::size_t> character = find_character(name)) simulation->get_characters()->order_animation(*character, get_text(parameters, 1), text);
	else if (!text.empty()) raise("CharacterTextEvent", {"CHARACTER_" + name, text});
}

void Game::call_character_look_at_character(Values parameters)
{
	const std::optional<std::size_t> character = find_character(get_name(parameters, 0));
	const std::optional<std::size_t> other = find_character(get_name(parameters, 1));
	if (character && (other || get_name(parameters, 1) == player_name)) simulation->get_characters()->look_at(*character, other ? simulation->get_characters()->get_state(*other).position : own_state().position);
}

void Game::call_character_move_to(Values parameters)
{
	const std::string name = get_name(parameters, 0);
	const std::string target = get_name(parameters, 1);
	const std::string& text = get_text(parameters, 2);
	if (get_text(parameters, 1).starts_with("TRIGGER_")) return order_character(name, target, false, text);
	character_records[name].leader.clear();
	const std::optional<std::size_t> character = find_character(name);
	const std::optional<std::size_t> other = find_character(target);
	if (character && (other || target == player_name)) simulation->get_characters()->order_approach(*character, other ? sim::Characters::to_id(*other) : sim::CharacterId(acting), text);
	// the story waits for it
	else if (!text.empty()) raise("CharacterTextEvent", {"CHARACTER_" + name, text});
}

void Game::follow_leader(std::size_t character, const std::string& leader)
{
	constexpr float min_distance = 2.0f;
	constexpr float max_distance = 4.0f;
	constexpr float abandon_distance = 1000.0f;
	const std::optional<std::size_t> other = find_character(leader);
	if (other || leader == player_name) simulation->get_characters()->order_follow(character, other ? sim::Characters::to_id(*other) : sim::CharacterId(acting), min_distance, max_distance, abandon_distance);
}

void Game::call_character_follow(Values parameters)
{
	const std::string name = get_name(parameters, 0);
	std::string& leader = character_records[name].leader;
	leader = get_name(parameters, 1);
	if (const std::optional<std::size_t> character = find_character(name)) follow_leader(*character, leader);
}

void Game::call_character_look_along(Values parameters)
{
	const std::string name = get_name(parameters, 0);
	const world::Point* const point = find_point(get_name(parameters, 1));
	if (!point || !simulation) return;
	const float yaw = std::atan2(point->direction.x, point->direction.y);
	if (name == player_name) simulation->move_player(acting, own_state().position, yaw);
	else if (const std::optional<std::size_t> character = find_character(name)) simulation->get_characters()->order_turn(*character, yaw);
}

void Game::call_character_set_fixed(Values parameters)
{
	const std::string name = get_name(parameters, 0);
	const bool is_fixed = get_integer(parameters, 1) != 0;
	if (name == player_name) return;
	character_records[name].is_fixed = is_fixed;
	if (const std::optional<std::size_t> character = find_character(name)) simulation->get_characters()->set_fixed(*character, is_fixed);
}

void Game::call_character_apply_damage(Values parameters)
{
	if (get_name(parameters, 0) == player_name && simulation) hurt_player(acting, std::max(get_number(parameters, 1), 0.0f));
}

void Game::call_add_dragon_points(Values parameters)
{
	for_everyone([&] { own_hero().dragon_points += std::max(get_integer(parameters, 1), 0); });
}

void Game::call_set_skill_cap(Values parameters)
{
	for_everyone([&]
	{
		int& cap = own_hero().skill_caps[formats::to_lower(get_text(parameters, 1))];
		cap = std::max(cap, get_integer(parameters, 2));
	});
}

void Game::call_area_set_choosy(Values parameters)
{
	const std::string area = get_name(parameters, 0);
	if (get_integer(parameters, 1) != 0) choosy_areas.insert(area);
	else choosy_areas.erase(area);
}

void Game::call_launch_countdown(Values parameters)
{
	countdown = Timer{.name = get_text(parameters, 2), .end_tick = tick_count + uint64_t(std::max(get_number(parameters, 1), 0.0f) * float(sim::ticks_per_second)) + 1};
}

void Game::call_stop_countdown(Values)
{
	countdown.reset();
}

std::optional<float> Game::get_countdown() const
{
	return countdown ? std::optional(float(countdown->end_tick - std::min(tick_count, countdown->end_tick)) * sim::seconds_per_tick) : std::nullopt;
}

void Game::call_building_move(Values parameters)
{
	const std::string name = get_name(parameters, 0);
	const world::Point* const point = find_point(get_name(parameters, 1));
	const std::string id = std::string(world::building_start) + name;
	const auto item = level ? std::ranges::find(level->items, id, &world::Item::id) : std::vector<world::Item>::const_iterator();
	float seconds = 0.0f;
	std::erase_if(item_moves, [&](const ItemMove& move) { return move.item == id; });
	if (point && level && item != level->items.end())
	{
		const glm::vec3 start(get_item_transform(*item)[3]);
		seconds = glm::distance(start, point->position) / std::max(get_number(parameters, 2), 0.1f);
		item_moves.push_back({.item = id, .start = start, .end = point->position, .tick = tick_count, .seconds = seconds});
	}
	later_events.push_back({.tick = tick_count + uint64_t(seconds * float(sim::ticks_per_second)) + 1, .name = "BuildingArrived", .parameters = {get_text(parameters, 0), get_text(parameters, 3)}});
}

void Game::call_building_link(Values parameters)
{
	crews[get_name(parameters, 0)] = get_name(parameters, 1);
}

void Game::call_building_unlink(Values parameters)
{
	crews.erase(get_name(parameters, 0));
}

void Game::call_building_join(Values parameters)
{
	escorts.insert(get_name(parameters, 0));
	update_escorts();
}

void Game::call_building_leave(Values parameters)
{
	escorts.erase(get_name(parameters, 0));
	update_escorts();
}

void Game::call_show_path(Values parameters)
{
	const world::Point* const start = find_point(get_name(parameters, 1));
	const world::Point* const end = find_point(get_name(parameters, 2));
	constexpr float min_spacing = 1.0f;
	if (start && end) shown_paths.push_back({.level_directory = start->level_directory, .start = start->position, .end = end->position, .spacing = std::max(get_number(parameters, 3), min_spacing), .scenery = get_text(parameters, 4)});
}

void Game::call_game_over(Values parameters)
{
	if (!simulation) return;
	for_everyone([&]
	{
		if (is_dead(acting)) return;
		show_notice(get_text(parameters, 1));
		own_hero().health = 0.0f;
		simulation->kill_player(acting);
		own().open_container.reset();
	});
}

void Game::call_shut_down(Values)
{
	has_ended = true;
}

void Game::call_watch_for(Values parameters)
{
	std::pair watcher(get_name(parameters, 0), get_name(parameters, 1));
	if (std::ranges::find(watchers, watcher) == watchers.end()) watchers.push_back(std::move(watcher));
}

void Game::call_stop_watching(Values parameters)
{
	std::erase(watchers, std::pair(get_name(parameters, 0), get_name(parameters, 1)));
}

void Game::tick_watchers()
{
	constexpr uint64_t interval = 15;
	if (watchers.empty() || tick_count % interval != 0) return;
	// the rules may change them
	for (const auto& [name, target] : std::vector(watchers))
	{
		const std::optional<std::size_t> character = find_character(name);
		const std::optional<std::size_t> other = find_character(target);
		if (!character || (!other && target != player_name)) continue;
		if (simulation->get_characters()->can_see(*character, other ? sim::Characters::to_id(*other) : sim::CharacterId(acting))) raise("CharacterSeesCharacter", {"CHARACTER_" + name, "CHARACTER_" + target});
	}
}

void Game::steal_from(const std::string& owner)
{
	if (!owner.empty()) raise("CharacterStealsItemFromCharacter", {std::string(player_object), owner});
}

void Game::tell_equipment(const std::map<std::string, rpg::ItemStack>& before)
{
	const std::map<std::string, rpg::ItemStack> now = own_hero().inventory.get_worn();
	const auto tell_new = [&](const std::map<std::string, rpg::ItemStack>& from, const std::map<std::string, rpg::ItemStack>& to, const char* event)
	{
		for (const auto& [slot, stack] : to)
		{
			const auto old = from.find(slot);
			if (old == from.end() || old->second.prototype != stack.prototype) raise(event, {"ITEMPROTOTYPE_" + stack.prototype});
		}
	};
	tell_new(now, before, "ItemPrototypeUnequiped");
	tell_new(before, now, "ItemPrototypeEquiped");
}

void Game::call_use_item_in_world(Values parameters)
{
	if (!level || !simulation) return;
	const auto item = std::ranges::find(level->items, get_name(parameters, 1), &world::Item::id);
	if (item != level->items.end()) use_item(*item);
}

void Game::call_character_come_unseen(Values parameters)
{
	const std::string name = get_name(parameters, 0);
	const std::optional<std::size_t> character = find_character(name);
	if (!character) return;
	constexpr float distance = 12.0f;
	simulation->get_characters()->teleport(*character, find_unseen_place(distance, simulation->get_characters()->get_source(*character).radius), std::nullopt);
	const std::optional<std::size_t> other = find_character(get_name(parameters, 1));
	simulation->get_characters()->order_approach(*character, other ? sim::Characters::to_id(*other) : sim::CharacterId(acting), get_text(parameters, 2));
}

void Game::call_character_look_at_point(Values parameters)
{
	const std::optional<std::size_t> character = find_character(get_name(parameters, 0));
	const world::Point* const point = find_point(get_name(parameters, 1));
	if (!character || !point) return;
	const glm::vec3 way = point->position - simulation->get_characters()->get_state(*character).position;
	simulation->get_characters()->order_turn(*character, std::atan2(way.x, way.y));
}

void Game::call_take_off(Values parameters)
{
	if (get_name(parameters, 0) != player_name) return;
	const std::map<std::string, rpg::ItemStack> before = own_hero().inventory.get_worn();
	own_hero().inventory.take_off(formats::to_lower(get_text(parameters, 1)), item_data);
	own().outfit_version++;
	tell_equipment(before);
}

void Game::call_set_mana(Values parameters)
{
	if (get_name(parameters, 0) == player_name) for_everyone([&] { own_hero().mana = float(rpg::get_max_mana(own_hero())) * std::clamp(get_number(parameters, 1), 0.0f, 1.0f); });
}

void Game::call_prevent_encounter(Values parameters)
{
	encounters[get_name(parameters, 0)].is_prevented = get_integer(parameters, 1) != 0;
}

void Game::call_repeat_encounter(Values parameters)
{
	const std::string point = get_name(parameters, 0);
	const auto source = triggers.encounter_points.find(point);
	if (source == triggers.encounter_points.end()) return;
	repeat_encounter(point);
	if (!simulation || !is_here(source->second.level_directory)) return;
	begin_encounter(point);
	// the players may see it
	add_effect({.name = "Summon_Cast_A", .position = source->second.position});
}

void Game::call_camera_shake(Values)
{
	shake_end_tick = tick_count + shake_ticks;
}

float Game::get_shaking() const
{
	return shake_end_tick > tick_count ? std::min(float(shake_end_tick - tick_count) / float(shake_ticks), 1.0f) : 0.0f;
}

void Game::call_set_lighting(Values parameters)
{
	lighting = get_text(parameters, 1);
}

void Game::call_character_cancel_orders(Values parameters)
{
	character_records[get_name(parameters, 0)].leader.clear();
	if (const std::optional<std::size_t> character = find_character(get_name(parameters, 0))) simulation->get_characters()->cancel_orders(*character);
}

void Game::call_character_set_walking_speed(Values parameters)
{
	const std::string name = get_name(parameters, 0);
	character_records[name].walking_speed = get_number(parameters, 1);
	if (const std::optional<std::size_t> character = find_character(name)) simulation->get_characters()->set_speeds(*character, get_number(parameters, 1), std::nullopt);
}

void Game::call_character_set_running_speed(Values parameters)
{
	const std::string name = get_name(parameters, 0);
	character_records[name].running_speed = get_number(parameters, 1);
	if (const std::optional<std::size_t> character = find_character(name)) simulation->get_characters()->set_speeds(*character, std::nullopt, get_number(parameters, 1));
}

void Game::call_character_set_quest_mark(Values parameters)
{
	character_records[get_name(parameters, 0)].quest_mark = get_integer(parameters, 1);
}

void Game::call_character_dies(Values parameters)
{
	const std::string name = get_name(parameters, 0);
	if (name == player_name) return;
	CharacterRecord& record = character_records[name];
	if (record.is_dead || !record.is_on_stage.value_or(true)) return;
	// the story is told as soon as it is reported
	if (const std::optional<std::size_t> character = find_character(name)) return simulation->get_characters()->kill(*character, sim::no_character);
	record.is_dead = true;
	leave_belongings(name);
	raise("CharacterIsKilled", {"CHARACTER_" + name});
}

void Game::change_character(const std::string& name, bool CharacterRecord::* what, bool value)
{
	if (name == player_name) return;
	character_records[name].*what = value;
	const std::optional<std::size_t> character = find_character(name);
	if (!character) return;
	const CharacterRecord& record = character_records[name];
	sim::Characters& characters = *simulation->get_characters();
	characters.set_can_attack(*character, record.can_attack);
	characters.set_can_be_attacked(*character, record.can_be_attacked);
	characters.set_can_be_hurt(*character, record.can_be_hurt);
	characters.set_can_die(*character, record.can_die);
}

void Game::call_character_set_can_attack(Values parameters)
{
	change_character(get_name(parameters, 0), &CharacterRecord::can_attack, get_integer(parameters, 1) != 0);
}

void Game::call_character_set_can_be_attacked(Values parameters)
{
	change_character(get_name(parameters, 0), &CharacterRecord::can_be_attacked, get_integer(parameters, 1) != 0);
}

void Game::call_character_set_can_be_hurt(Values parameters)
{
	change_character(get_name(parameters, 0), &CharacterRecord::can_be_hurt, get_integer(parameters, 1) != 0);
}

void Game::call_character_set_can_die(Values parameters)
{
	change_character(get_name(parameters, 0), &CharacterRecord::can_die, get_integer(parameters, 1) != 0);
}

void Game::call_character_set_health(Values parameters)
{
	const std::string name = get_name(parameters, 0);
	const float part = std::clamp(get_number(parameters, 1), 0.0f, 1.0f);
	if (name == player_name) for_everyone([&] { if (!is_dead(acting)) own_hero().health = std::max(float(rpg::get_max_health(own_hero())) * part, 1.0f); });
	else if (const std::optional<std::size_t> character = find_character(name)) simulation->get_characters()->set_health(*character, part);
}

void Game::call_create_character(Values parameters)
{
	const auto prototype = character_prototypes.find(get_name(parameters, 1));
	const world::Point* const point = find_point(get_name(parameters, 2));
	if (!simulation || prototype == character_prototypes.end() || !point || !is_here(point->level_directory)) return;
	world::Character character = prototype->second;
	character.name = std::format("{}_created_{}", character.prototype, ++created_count);
	character.level_directory = point->level_directory;
	character.position = point->position;
	character.direction = point->direction;
	created_characters.insert(formats::to_lower(character.name));
	simulation->get_characters()->add(std::move(character));
}

glm::vec3 Game::find_unseen_place(float distance, float radius) const
{
	const sim::PlayerState& player = own_state();
	const glm::vec3 middle = player.position + glm::vec3(0.0f, 0.0f, 1.0f);
	for (const float turn : {0.0f, 0.4f, -0.4f, 0.8f, -0.8f, 1.2f, -1.2f})
	{
		const float yaw = player.yaw + std::numbers::pi_v<float> + turn;
		const glm::vec3 direction(std::sin(yaw), std::cos(yaw), 0.0f);
		const glm::vec3 place = middle + direction * distance;
		if (!collision->cast_ray(middle, direction, distance + radius) && collision->cast_ray(place, glm::vec3(0.0f, 0.0f, -1.0f), 3.0f)) return place - glm::vec3(0.0f, 0.0f, 0.8f);
	}
	return player.position;
}

void Game::call_create_character_unseen(Values parameters)
{
	const auto prototype = character_prototypes.find(get_name(parameters, 1));
	if (!simulation || prototype == character_prototypes.end()) return;
	world::Character character = prototype->second;
	character.position = find_unseen_place(std::clamp(get_number(parameters, 2), 1.0f, 20.0f), character.radius);
	const glm::vec2 way(own_state().position - character.position);
	if (glm::length(way) > 0.1f) character.direction = glm::vec3(glm::normalize(way), 0.0f);
	character.name = std::format("{}_created_{}", character.prototype, ++created_count);
	character.level_directory = level_name;
	equip(character);
	created_characters.insert(formats::to_lower(character.name));
	simulation->get_characters()->add(std::move(character));
}

void Game::call_character_make_peace(Values parameters)
{
	// players decide for themselves
	if (const std::optional<std::size_t> character = find_character(get_name(parameters, 0))) simulation->get_characters()->stop_fight(*character);
}

void Game::call_character_equip(Values parameters)
{
	const std::string item = get_name(parameters, 1);
	if (const std::string character = get_name(parameters, 0); character != player_name)
	{
		// it is seen the next time that the players come
		std::vector<std::string>& outfit = character_records[character].outfit;
		if (std::ranges::find(outfit, item) == outfit.end()) outfit.push_back(item);
		return;
	}
	rpg::Inventory& inventory = own_hero().inventory;
	const auto is_same = [&](const rpg::ItemStack& stack) { return formats::to_lower(stack.prototype) == item; };
	// it asks for it each time that the players come into the level
	if (std::ranges::any_of(inventory.get_worn(), [&](const auto& worn) { return is_same(worn.second); })) return;
	if (std::ranges::none_of(inventory.get_bag(), is_same)) receive({.prototype = item, .name = {}, .amount = 1});
	const std::vector<rpg::ItemStack>& bag = inventory.get_bag();
	const auto found = std::ranges::find_if(bag, is_same);
	if (found != bag.end() && inventory.wear(std::size_t(found - bag.begin()), item_data)) own().outfit_version++;
}

void Game::call_kill_prototype_in_area(Values parameters)
{
	if (!simulation) return;
	const std::string area = get_name(parameters, 0);
	const std::string prototype = get_name(parameters, 1);
	sim::Characters& characters = *simulation->get_characters();
	for (std::size_t i = 0; i < characters.get_count(); i++)
	{
		if (characters.get_state(i).is_on_stage && formats::to_lower(characters.get_source(i).prototype) == prototype && is_in_area(area, characters.get_state(i).position)) characters.kill(i, sim::no_character);
	}
}

bool Game::is_in_area(const std::string& name, glm::vec3 position) const
{
	const auto area = triggers.areas.find(name);
	return area != triggers.areas.end() && is_here(area->second.level_directory) && area->second.contains(position + glm::vec3(0.0f, 0.0f, 0.1f));
}

void Game::call_align_character_to_faction(Values parameters)
{
	parameters = skip_engine(parameters);
	const std::string name = get_name(parameters, 0);
	const std::string faction = formats::to_lower(get_text(parameters, 1));
	if (name == player_name)
	{
		return align_factions(player_name, faction, get_integer(parameters, 2));
	}
	character_records[name].faction_attitudes[faction] = get_integer(parameters, 2);
	if (const std::optional<std::size_t> character = find_character(name)) apply_attitudes(*character, character_records[name]);
}

void Game::call_align_character_to_character(Values parameters)
{
	parameters = skip_engine(parameters);
	const std::string name = get_name(parameters, 0);
	// that of the players themselves is what the others think of them
	if (name == player_name) return;
	character_records[name].character_attitudes[get_name(parameters, 1)] = get_integer(parameters, 2);
	if (const std::optional<std::size_t> character = find_character(name)) apply_attitudes(*character, character_records[name]);
}

void Game::call_align_faction_to_faction(Values parameters)
{
	parameters = skip_engine(parameters);
	align_factions(get_text(parameters, 0), get_text(parameters, 1), get_integer(parameters, 2));
}

void Game::call_align_faction_to_character(Values parameters)
{
	parameters = skip_engine(parameters);
	const std::string name = get_name(parameters, 1);
	if (name == player_name) return align_factions(get_text(parameters, 0), player_name, get_integer(parameters, 2));
	CharacterRecord& record = character_records[name];
	record.faction_opinions[formats::to_lower(get_text(parameters, 0))] = get_integer(parameters, 2);
	if (const std::optional<std::size_t> character = find_character(name)) apply_attitudes(*character, record);
}

void Game::call_add_quest(Values parameters)
{
	const std::string quest = formats::to_lower(get_text(parameters, 1));
	if (std::ranges::none_of(quest_log, [&](const auto& entry) { return entry.first == quest; })) quest_log.emplace_back(quest, "accepted");
}

void Game::call_set_quest_status(Values parameters)
{
	const std::string quest = formats::to_lower(get_text(parameters, 1));
	std::erase_if(quest_log, [&](const auto& entry) { return entry.first == quest; });
	quest_log.emplace_back(quest, formats::to_lower(get_text(parameters, 2)));
	const auto source = quests.find(quest);
	const world::Quest::Status* const status = source == quests.end() ? nullptr : source->second.find_status(get_text(parameters, 2));
	if (!status) return;
	for (const std::string& reward : status->rewards) for_everyone([&] { give_reward(reward, source->second.name); });
}

void Game::call_add_gold(Values parameters)
{
	if (get_name(parameters, 0) != player_name) return;
	const int amount = get_integer(parameters, 1);
	const auto change = [&] { own_hero().gold = std::max(own_hero().gold + amount, 0); };
	// everybody gets it, but only one pays
	if (amount > 0) for_everyone(change);
	else change();
}

void Game::call_add_items(Values parameters)
{
	// what others have isn't kept yet
	if (get_name(parameters, 0) != player_name) return;
	const rpg::ItemStack stack{.prototype = get_name(parameters, 1), .name = {}, .amount = std::max(get_integer(parameters, 2), 1)};
	const world::ItemPrototype* const prototype = item_data.find(stack.prototype);
	// the group needs each thing for a quest once
	if (prototype && (prototype->type == "QuestItem" || prototype->type == "Key")) receive(stack);
	else for_everyone([&] { receive(stack); });
}

void Game::call_open_training(Values parameters)
{
	own().workshop = Workshop{.kind = Workshop::Kind::Training, .trainer = get_name(parameters, 1)};
}

void Game::call_open_alchemy(Values)
{
	own().workshop = Workshop{.kind = Workshop::Kind::Alchemy, .trainer = {}};
}

void Game::call_open_enchanting(Values)
{
	own().workshop = Workshop{.kind = Workshop::Kind::Enchanting, .trainer = {}};
}

float Game::get_darkness() const
{
	// If something goes wrong in the story, nobody should have to sit in the dark.
	constexpr float max_seconds = 15.0f;
	const float seconds = float(tick_count - std::min(fade.tick, tick_count)) * sim::seconds_per_tick;
	const float part = fade.seconds > 0.0f ? std::min(seconds / fade.seconds, 1.0f) : 1.0f;
	return seconds > max_seconds ? 0.0f : fade.start + (fade.end - fade.start) * part;
}

void Game::call_fade_out(Values parameters)
{
	fade = {.start = get_darkness(), .end = 1.0f, .tick = tick_count, .seconds = std::clamp(get_number(parameters, 1), 0.0f, 10.0f)};
}

void Game::call_fade_in(Values parameters)
{
	fade = {.start = get_darkness(), .end = 0.0f, .tick = tick_count, .seconds = std::clamp(get_number(parameters, 1), 0.0f, 10.0f)};
}

void Game::call_add_formula(Values parameters)
{
	known_formulas.insert(formats::to_lower(get_text(parameters, 1)));
}

void Game::call_set_lesson_limit(Values parameters)
{
	character_records[get_name(parameters, 0)].lesson_limit = get_integer(parameters, 1);
}

void Game::call_open_trade(Values parameters)
{
	const std::string name = get_name(parameters, 0);
	stock_trader(name);
	own().trader = name;
}

void Game::call_generate_treasure(Values parameters)
{
	CharacterRecord& record = stock_trader(get_name(parameters, 0));
	for (rpg::ItemStack& stack : rpg::roll_treasure(item_data, get_text(parameters, 1), get_integer(parameters, 2), random)) record.goods.push_back(std::move(stack));
}

void Game::call_clear_inventory(Values parameters)
{
	CharacterRecord& record = character_records[get_name(parameters, 0)];
	// what the story knows stays
	std::erase_if(record.goods, [](const rpg::ItemStack& stack) { return stack.name.empty(); });
	record.has_inventory = false;
}

void Game::call_add_opinion(Values parameters)
{
	constexpr int max_opinion = 100;
	if (get_name(parameters, 1) != player_name) return;
	int& opinion = character_records[get_name(parameters, 0)].opinion;
	opinion = std::clamp(opinion + get_integer(parameters, 2), -max_opinion, max_opinion);
}

void Game::call_remove_items(Values parameters)
{
	if (get_name(parameters, 0) == player_name) lose(get_name(parameters, 1), get_integer(parameters, 2));
}

void Game::call_add_experience(Values parameters)
{
	if (get_name(parameters, 0) == player_name) for_everyone([&] { give_experience(get_integer(parameters, 1)); });
}

void Game::call_set_skill_level(Values parameters)
{
	if (get_name(parameters, 0) != player_name) return;
	const std::string name = get_text(parameters, 1);
	if (is_intro() && is_gift_of_path(name)) return;
	const int new_level = get_integer(parameters, 2);
	const int change = new_level - rpg::get_learned_level(own_hero(), name);
	// others may know more about it already
	for_everyone([&]
	{
		const int known = rpg::get_learned_level(own_hero(), name);
		rpg::give_skill_level(own_hero(), skill_data, name, change > 0 ? std::max(known, new_level) : std::max(known + change, 0));
	});
}

void Game::call_add_stat_points(Values parameters)
{
	for_everyone([&] { own_hero().stat_points += std::max(get_integer(parameters, 1), 0); });
}

void Game::call_add_skill_points(Values parameters)
{
	for_everyone([&] { own_hero().skill_points += std::max(get_integer(parameters, 1), 0); });
}

void Game::change_stat(int rpg::Stats::* stat, int value)
{
	// There, the story makes the hero an experienced one who then loses everything, and gives the only one that it knows what belongs to the chosen way. We begin with nothing, and see to the ways ourselves.
	if (is_intro()) return;
	// what it is for the others as well, who may have other stats
	const int change = std::max(value, 0) - own_hero().stats.*stat;
	for_everyone([&] { own_hero().stats.*stat = std::max(own_hero().stats.*stat + change, 0); });
}

void Game::call_set_vitality(Values parameters)
{
	change_stat(&rpg::Stats::vitality, get_integer(parameters, 1));
}

void Game::call_set_strength(Values parameters)
{
	change_stat(&rpg::Stats::strength, get_integer(parameters, 1));
}

void Game::call_set_dexterity(Values parameters)
{
	change_stat(&rpg::Stats::dexterity, get_integer(parameters, 1));
}

void Game::call_set_intelligence(Values parameters)
{
	change_stat(&rpg::Stats::intelligence, get_integer(parameters, 1));
}

void Game::call_set_spirit(Values parameters)
{
	change_stat(&rpg::Stats::spirit, get_integer(parameters, 1));
}

void Game::call_register_trigger(Values parameters)
{
	const std::string area = get_name(parameters, 0);
	const std::string character = get_name(parameters, 1);
	if (std::ranges::none_of(registrations, [&](const Registration& known) { return known.area == area && known.character == character; })) registrations.push_back({.area = area, .character = character});
}

void Game::call_unregister_trigger(Values parameters)
{
	const std::string area = get_name(parameters, 0);
	const std::string character = get_name(parameters, 1);
	std::erase_if(registrations, [&](const Registration& known) { return known.area == area && known.character == character; });
}

void Game::call_item_set_on_stage(Values parameters)
{
	const std::string name = get_name(parameters, 0);
	const bool is_on_stage = get_integer(parameters, 1) != 0;
	item_records[name].is_on_stage = is_on_stage;
	visibility_version++;
	if (collision) collision->set_solid("item/" + name, is_on_stage);
}

void Game::call_item_lock(Values parameters)
{
	item_records[get_name(parameters, 0)].is_locked = true;
}

void Game::call_item_unlock(Values parameters)
{
	item_records[get_name(parameters, 0)].is_locked = false;
}

void Game::call_item_set_lock(Values parameters)
{
	item_records[get_name(parameters, 0)].is_locked = get_integer(parameters, 1) != 0;
}

void Game::call_item_set_open(Values parameters)
{
	set_door_open(get_name(parameters, 0), get_integer(parameters, 1) != 0);
}

void Game::call_item_set_can_interact(Values parameters)
{
	item_records[get_name(parameters, 0)].can_be_used = get_integer(parameters, 1) != 0;
}

void Game::call_item_move_to(Values parameters)
{
	if (is_intro() && get_name(parameters, 1) == player_name && is_gift_of_path(get_name(parameters, 0))) return;
	give_item(get_name(parameters, 0), get_name(parameters, 1));
}

void Game::call_item_move_to_world(Values parameters)
{
	give_item(get_name(parameters, 0), {});
}

void Game::call_scenery_set_on_stage(Values parameters)
{
	set_scenery_visible(formats::to_lower(get_text(parameters, 1)), true);
}

void Game::call_scenery_set_off_stage(Values parameters)
{
	set_scenery_visible(formats::to_lower(get_text(parameters, 1)), false);
}

void Game::set_scenery_visible(const std::string& name, bool is_visible)
{
	if (is_visible) hidden_scenery.erase(name);
	else hidden_scenery.insert(name);
	visibility_version++;
	if (collision) collision->set_solid("scenery/" + name, is_visible);
}

void Game::call_upgrade_platform(Values parameters)
{
	// The others only have what the story shows by itself.
	const char* const platform = get_integer(parameters, 1) == 4 ? "weapon" : get_integer(parameters, 1) == 5 ? "armor" : get_integer(parameters, 1) == 6 ? "jewel" : nullptr;
	if (!platform) return;
	for (int32_t i = 1; i <= 3; i++) set_scenery_visible(std::format("bt_{}_upgrade_{}", platform, i), i == get_integer(parameters, 2));
}

void Game::call_enable_dragon_stone(Values parameters)
{
	can_use_dragon_stone = get_integer(parameters, 1) != 0;
}

void Game::call_use_own_item(Values parameters)
{
	if (get_name(parameters, 0) == player_name && get_name(parameters, 1) == "dragonstone") use_dragon_stone();
}

void Game::use_dragon_stone()
{
	constexpr const char* tower = "world/001_battletower_beach/";
	const world::Point* const point = find_point("btt_waypoint");
	if (!point || !simulation || level_request) return;
	if (!can_use_dragon_stone) return show_notice("The Dragon Stone has no power here.");
	if (simulation->is_fighting(acting)) return show_notice("The Dragon Stone doesn't work in a fight.");
	if (own_state().is_dragon) return show_notice("The Dragon Stone doesn't work for a dragon.");
	if (formats::to_lower(level_name).starts_with(tower))
	{
		if (dragon_stone_return) ask_to_leave({.place = *dragon_stone_return, .uses_dragon_stone = true});
		else show_notice("The Dragon Stone leads back to where you have used it last.");
		return;
	}
	const sim::PlayerState& player = own_state();
	const float yaw = std::atan2(point->direction.x, point->direction.y);
	ask_to_leave({.place = {.level_directory = point->level_directory, .position = point->position, .yaw = yaw}, .uses_dragon_stone = true, .stone_return = LevelRequest{.level_directory = level_name, .position = player.position, .yaw = player.yaw}});
}

void Game::call_switch_lamp(Values parameters)
{
	const std::string directory = world::make_level_directory(get_text(parameters, 3), get_text(parameters, 4));
	lamps[formats::to_lower(directory + "/" + get_text(parameters, 1))] = get_integer(parameters, 2) != 0;
	lamp_version++;
}

std::optional<bool> Game::is_lamp_on(const std::string& name) const
{
	const auto lamp = lamps.empty() ? lamps.end() : lamps.find(formats::to_lower(level_name) + "/" + name);
	return lamp == lamps.end() ? std::nullopt : std::optional(lamp->second);
}

void Game::call_show_message(Values parameters)
{
	Message next{.text = get_text(parameters, 1), .buttons = {}, .name = get_text(parameters, 4)};
	for (const std::size_t button : {std::size_t(2), std::size_t(3)})
	{
		if (!get_text(parameters, button).empty()) next.buttons.push_back(get_text(parameters, button));
	}
	if (next.buttons.empty()) next.buttons.push_back("OK");
	show_message(std::move(next));
}

void Game::call_close_message(Values)
{
	message.reset();
	next_messages.clear();
}

void Game::call_set_subtitle(Values parameters)
{
	constexpr float characters_per_second = 16.0f;
	constexpr float min_seconds = 3.0f;
	hint_name = get_text(parameters, 1);
	const std::string key = formats::to_lower(hint_name);
	// some are different for a keyboard and a gamepad
	auto text = hints.find(key + "_pc");
	if (text == hints.end()) text = hints.find(key);
	hint = text == hints.end() ? std::string() : text->second;
	hint_end_tick = tick_count + uint64_t(std::max(float(hint.size()) / characters_per_second, min_seconds) * float(sim::ticks_per_second));
}

void Game::add_sound(Sound sound)
{
	// nobody may listen
	constexpr std::size_t max_count = 200;
	if (sounds.size() < max_count) sounds.push_back(std::move(sound));
}

void Game::call_sound(Values parameters)
{
	add_sound({.kind = Sound::Kind::Event, .name = get_text(skip_engine(parameters), 0), .other_name = {}, .object = {}});
}

void Game::call_character_sound(Values parameters)
{
	add_sound({.kind = Sound::Kind::Event, .name = get_text(parameters, 1), .other_name = {}, .object = get_name(parameters, 0)});
}

void Game::call_item_sound(Values parameters)
{
	add_sound({.kind = Sound::Kind::Event, .name = get_text(parameters, 1), .other_name = {}, .object = get_name(parameters, 0), .is_item = true});
}

void Game::call_character_effect(Values parameters)
{
	// what is shown at the beginning, until it is stopped, and at the end
	Effect effect{.name = get_text(parameters, 1), .carrier = Effect::Carrier::Character, .object = get_name(parameters, 0), .height = get_number(parameters, 4)};
	add_effect(effect);
	effect.name = get_text(parameters, 2);
	const world::EffectData::Kind* const kind = effect_data.find(effect.name);
	if (kind && kind->is_lasting) return add_lasting_effect(std::move(effect), get_text(parameters, 3));
	add_effect(std::move(effect));
}

void Game::call_character_stop_effect(Values parameters)
{
	stop_effects(Effect::Carrier::Character, get_name(parameters, 0));
}

void Game::call_trigger_effect(Values parameters)
{
	Effect effect{.name = get_text(parameters, 1), .carrier = Effect::Carrier::Trigger, .object = get_name(parameters, 0), .height = get_number(parameters, 2)};
	if (get_integer(parameters, 3) != 0) add_lasting_effect(std::move(effect), {});
	else add_effect(std::move(effect));
}

void Game::call_trigger_stop_effect(Values parameters)
{
	stop_effects(Effect::Carrier::Trigger, get_name(parameters, 0));
}

void Game::call_item_effect(Values parameters)
{
	Effect effect{.name = get_text(parameters, 1), .carrier = Effect::Carrier::Item, .object = get_name(parameters, 0), .height = get_number(parameters, 2)};
	if (get_integer(parameters, 3) != 0) add_lasting_effect(std::move(effect), {});
	else add_effect(std::move(effect));
}

void Game::call_item_stop_effect(Values parameters)
{
	stop_effects(Effect::Carrier::Item, get_name(parameters, 0));
}

void Game::call_set_shrine_active(Values parameters)
{
	const std::string item = get_name(parameters, 0);
	if (get_integer(parameters, 1) != 0) closed_shrines.erase(item);
	else closed_shrines.insert(item);
}

void Game::call_set_shrine_known(Values parameters)
{
	const auto shrine = std::ranges::find(map_data.shrines, get_name(parameters, 0), &world::Shrine::item);
	if (shrine == map_data.shrines.end()) return;
	if (get_integer(parameters, 1) != 0) known_markers.insert(shrine->marker);
	else known_markers.erase(shrine->marker);
}

void Game::call_allow_dragon(Values parameters)
{
	can_be_dragon = get_integer(parameters, 1) != 0;
}

void Game::call_change_form(Values)
{
	// all the same as the one whom it is about
	const bool was_dragon = is_dragon(acting);
	for_everyone([&] { if (is_dragon(acting) == was_dragon) change_form(); });
}

void Game::call_set_dragon_zone(Values parameters)
{
	const std::string zone = get_name(parameters, 0);
	if (get_integer(parameters, 1) != 0) disabled_dragon_zones.erase(zone);
	else disabled_dragon_zones.insert(zone);
}

void Game::call_show_marker(Values parameters)
{
	const world::Marker* const marker = map_data.find_marker(get_text(skip_engine(parameters), 0));
	if (marker) known_markers.insert(marker->name);
}

void Game::call_show_door_marker(Values parameters)
{
	show_door_marker(get_name(parameters, 0));
}

void Game::call_hide_marker(Values parameters)
{
	known_markers.erase(formats::to_lower(get_text(skip_engine(parameters), 0)));
}

void Game::call_forget_markers(Values parameters)
{
	// a region that isn't as it was before
	const Values names = skip_engine(parameters);
	if (names.empty()) return;
	const std::string region = formats::to_lower(get_text(names, 0));
	for (const world::Marker& marker : map_data.markers)
	{
		if (!marker.belongs_to_story && formats::to_lower(world::split_level(marker.level_directory).region) == region) known_markers.erase(marker.name);
	}
}

void Game::call_load_sound_bank(Values parameters)
{
	const std::string& bank = get_text(skip_engine(parameters), 0);
	add_sound({.kind = Sound::Kind::LoadBank, .name = bank, .other_name = {}, .object = {}});
	// what is played before it is there waits for it, so the story doesn't have to
	later_events.push_back({.tick = tick_count + 1, .name = "EngineSoundbankLoaded", .parameters = {std::string(engine_object), bank}});
}

void Game::call_unload_sound_bank(Values parameters)
{
	add_sound({.kind = Sound::Kind::UnloadBank, .name = get_text(skip_engine(parameters), 0), .other_name = {}, .object = {}});
}

void Game::call_stop_sound_point(Values parameters)
{
	staging.sound_points[get_name(parameters, 0)] = false;
	add_sound({.kind = Sound::Kind::StopPoint, .name = get_name(parameters, 0), .other_name = {}, .object = {}});
}

void Game::call_start_sound_point(Values parameters)
{
	staging.sound_points[get_name(parameters, 0)] = true;
	add_sound({.kind = Sound::Kind::StartPoint, .name = get_name(parameters, 0), .other_name = {}, .object = {}});
}

std::optional<bool> Game::is_sound_point_on(const std::string& name) const
{
	const auto point = staging.sound_points.find(name);
	return point == staging.sound_points.end() ? std::nullopt : std::optional(point->second);
}

void Game::call_pain_start(Values parameters)
{
	// Some numbers for how it moves, then two colors. The others aren't always there.
	constexpr std::size_t first_color = 7;
	const auto read = [&](std::size_t index) { return glm::clamp(glm::vec3(get_number(parameters, index), get_number(parameters, index + 1), get_number(parameters, index + 2)), glm::vec3(0.0f), glm::vec3(2.0f)); };
	staging.tint = ScreenTint{.middle = read(first_color), .edge = read(first_color + 3)};
}

void Game::call_pain_stop(Values)
{
	staging.tint.reset();
}

void Game::call_dragon_slow(Values parameters)
{
	staging.is_dragon_slow = get_integer(parameters, 1) != 0;
}

void Game::call_creature_bonus(Values parameters)
{
	staging.creature_bonus = get_integer(parameters, 1);
}

void Game::call_character_light(Values parameters)
{
	const std::string character = get_name(parameters, 0);
	if (get_integer(parameters, 1) == 0) staging.carried_lights.erase(character);
	else staging.carried_lights[character] = world::make_lamp_color({get_number(parameters, 3), get_number(parameters, 4), get_number(parameters, 5)}, get_number(parameters, 2));
}

void Game::call_light_add(Values parameters)
{
	const world::Point* const point = find_point(get_name(parameters, 0));
	if (!point) return;
	const float outer_radius = std::max(get_number(parameters, 7), 0.0f);
	const bool changes = get_integer(parameters, 8) != 0;
	const float min_part = changes ? std::clamp(get_number(parameters, 9), 0.0f, 1.0f) : 1.0f;
	staging.lights[formats::to_lower(get_text(parameters, 1))] = {.level_directory = point->level_directory, .position = point->position, .color = world::make_lamp_color({get_number(parameters, 2), get_number(parameters, 3), get_number(parameters, 4)}, get_number(parameters, 5)), .inner_radius = std::clamp(get_number(parameters, 6), 0.0f, outer_radius), .outer_radius = outer_radius, .min_part = min_part, .max_part = changes ? std::clamp(get_number(parameters, 10), min_part, 1.0f) : 1.0f};
}

void Game::call_light_remove(Values parameters)
{
	staging.lights.erase(formats::to_lower(get_text(parameters, 1)));
}

std::vector<Game::Light> Game::list_lights() const
{
	constexpr float inner_radius = 2.0f;
	constexpr float outer_radius = 9.0f;
	constexpr float height = 2.2f;
	// in a second
	constexpr float pulse = 3.0f;
	std::vector<Light> lights;
	for (const auto& [name, light] : staging.lights)
	{
		if (!is_here(light.level_directory)) continue;
		const float part = 0.5f + 0.5f * std::sin(float(tick_count) * sim::seconds_per_tick * pulse);
		lights.push_back({.position = light.position, .color = light.color * glm::mix(light.min_part, light.max_part, part), .inner_radius = light.inner_radius, .outer_radius = light.outer_radius});
	}
	for (const auto& [name, color] : staging.carried_lights)
	{
		std::optional<glm::vec3> position;
		if (name == player_name) position = own_state().position;
		else if (const std::optional<std::size_t> character = find_character(name); character && simulation->get_characters()->get_state(*character).is_on_stage) position = simulation->get_characters()->get_state(*character).position;
		if (position) lights.push_back({.position = *position + glm::vec3(0.0f, 0.0f, height), .color = color, .inner_radius = inner_radius, .outer_radius = outer_radius});
	}
	return lights;
}

void Game::call_trap_run(Values parameters)
{
	const std::string trap = formats::to_lower(get_text(parameters, 1));
	staging.broken_traps.erase(trap);
	trigger_trap(trap);
}

void Game::call_trap_set(Values parameters)
{
	const std::string trap = formats::to_lower(get_text(parameters, 1));
	staging.broken_traps.erase(trap);
	std::erase_if(staging.trap_runs, [&](const TrapRun& run) { return run.trap == trap; });
	begin_trap(trap, get_integer(parameters, 2));
}

void Game::call_play_video(Values parameters)
{
	videos.push_back(get_text(parameters, 1));
	if (!setup.has_interface) end_video();
}

void Game::end_video()
{
	if (videos.empty()) return;
	const std::string name = std::move(videos.front());
	videos.pop_front();
	raise("EngineVideoEnds", {std::string(engine_object), name});
}

void Game::call_open_illusionist(Values parameters)
{
	// the first story uses it at its beginning as well
	request_creation(get_integer(parameters, 1) != 0 ? Creation::New : Creation::Look);
}

void Game::call_create_hero(Values)
{
	request_creation(Creation::New);
}

void Game::request_creation(Creation kind)
{
	creation = kind;
	if (!setup.has_interface) end_creation();
}

void Game::end_creation()
{
	const std::optional<Creation> kind = std::exchange(creation, std::nullopt);
	if (!kind) return;
	raise("EngineInterfaceCustomizationClosed", {std::string(engine_object)});
	if (*kind == Creation::New) raise("EngineInterfaceInitialCustomizationClosed", {std::string(engine_object)});
}

void Game::call_add_first_experience(Values)
{
	// The number is one of the original's own scale; the points of its classes tell which level it is.
	if (own_hero().level < experienced_level) set_hero_level(experienced_level);
}

void Game::call_add_first_skill_points(Values parameters)
{
	add_to_hero(0, get_integer(parameters, 1), 0);
}

void Game::call_camera_shot(Values parameters)
{
	end_camera_shot();
	const world::Point* const point = find_point(get_name(parameters, 1));
	const float seconds = std::max(get_number(parameters, 3), 0.0f);
	camera_shot_text = get_text(parameters, 4);
	camera_shot_end_tick = tick_count + uint64_t(seconds * float(sim::ticks_per_second));
	if (point && is_here(point->level_directory)) camera_shot = CameraShot{.position = point->position, .direction = point->view, .field_of_view = get_number(parameters, 2)};
}

void Game::call_camera_shot_stop(Values)
{
	end_camera_shot();
}

void Game::call_platform_move(Values parameters)
{
	move_platform(parameters, false);
}

void Game::call_platform_move_smoothly(Values parameters)
{
	move_platform(parameters, true);
}

void Game::move_platform(Values parameters, bool is_smooth)
{
	const std::string name = get_name(parameters, 0);
	const world::Point* const point = find_point(get_name(parameters, 1));
	const auto item = level ? std::ranges::find(level->items, name, &world::Item::id) : std::vector<world::Item>::const_iterator();
	float seconds = 0.0f;
	std::erase_if(item_moves, [&](const ItemMove& move) { return move.item == name; });
	if (point && level && item != level->items.end())
	{
		const glm::vec3 start(get_item_transform(*item)[3]);
		seconds = glm::distance(start, point->position) / std::max(get_number(parameters, 2), 0.1f);
		item_moves.push_back({.item = name, .start = start, .end = point->position, .tick = tick_count, .seconds = seconds, .is_smooth = is_smooth});
	}
	else if (point) item_records[name].position = point->position;
	const std::string& text = get_text(parameters, 3);
	if (!text.empty()) later_events.push_back({.tick = tick_count + uint64_t(seconds * float(sim::ticks_per_second)) + 1, .name = "ItemTextEvent", .parameters = {"ITEM_" + name, text}});
}

void Game::call_item_play_animation(Values parameters)
{
	play_animation(get_name(parameters, 0), get_text(parameters, 1));
}

void Game::call_item_vanish(Values parameters)
{
	vanish_item(get_name(parameters, 0), get_number(parameters, 1));
}

void Game::call_item_link(Values parameters)
{
	// the first one takes the second one along
	item_links[get_name(parameters, 1)] = get_name(parameters, 0);
}

void Game::call_item_link_to_character(Values parameters)
{
	passengers[get_name(parameters, 0)] = get_name(parameters, 1);
}

void Game::call_cutscene_start(Values)
{
	cutscene = true;
	cutscene_tick = tick_count;
}

void Game::call_cutscene_stop(Values)
{
	cutscene = false;
}
} // namespace game
