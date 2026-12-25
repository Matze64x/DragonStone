#include "app/key_bindings.hpp"

#include <algorithm>
#include <format>
#include <utility>

#include <imgui.h>

namespace app
{
const std::array<KeyActionInfo, key_action_count> key_actions{{
	{"menu", "Menu, or close a window", "Game", {SDLK_ESCAPE}},
	{"forward", "Forward", "Movement", {place_bit | SDL_SCANCODE_W, SDLK_UP}, Playing},
	{"backward", "Backward", nullptr, {place_bit | SDL_SCANCODE_S, SDLK_DOWN}, Playing},
	{"left", "Left", nullptr, {place_bit | SDL_SCANCODE_A, SDLK_LEFT}, Playing},
	{"right", "Right", nullptr, {place_bit | SDL_SCANCODE_D, SDLK_RIGHT}, Playing},
	{"jump", "Jump", nullptr, {SDLK_SPACE}, Playing},
	{"walk", "Walk or run", nullptr, {SDLK_TAB}, Playing},
	{"dragon", "Become a dragon, or human", nullptr, {SDLK_X}, Playing},
	{"creature", "Call your creature, or let it go", nullptr, {SDLK_U}, Playing},
	{"descend", "Descend as a dragon", nullptr, {SDLK_LCTRL}, Playing},
	{"interact", "Talk, open and use", nullptr, {SDLK_E}, Playing},
	{"attack", "Attack", "Fight", {mouse_button_bit | SDL_BUTTON_LEFT}, Playing},
	{"switch_weapons", "Take your other weapons", nullptr, {SDLK_Q}, Playing},
	{"health", "Restore health", nullptr, {SDLK_H}, Playing},
	{"mana", "Restore mana", nullptr, {SDLK_J}, Playing},
	{"skill_1", "Skill or answer 1", nullptr, {SDLK_1}},
	{"skill_2", "Skill or answer 2", nullptr, {SDLK_2}},
	{"skill_3", "Skill or answer 3", nullptr, {SDLK_3}},
	{"skill_4", "Skill or answer 4", nullptr, {SDLK_4}},
	{"skill_5", "Skill or answer 5", nullptr, {SDLK_5}},
	{"skill_6", "Skill or answer 6", nullptr, {SDLK_6}},
	{"skill_7", "Skill or answer 7", nullptr, {SDLK_7}},
	{"skill_8", "Skill or answer 8", nullptr, {SDLK_8}},
	{"inventory", "Inventory", "Windows", {SDLK_I}, Playing | WithContainer},
	{"skills", "Skills", nullptr, {SDLK_K}, Playing | WithContainer},
	{"map", "Map", nullptr, {SDLK_M}, Playing | WithContainer},
	{"quests", "Quests", nullptr, {SDLK_L}, Playing | WithContainer},
	{"take_all", "Take everything out of a chest", nullptr, {SDLK_R}, WithContainer},
	{"continue", "Go on in a dialog, skip a video", nullptr, {SDLK_SPACE}, Talking},
	{"chat", "Say something to the others", nullptr, {SDLK_RETURN}},
	{"agree", "Come along when another player leaves", nullptr, {SDLK_Y}, Playing},
	{"decline", "Stay here instead", nullptr, {SDLK_N}, Playing},
	{"quick_save", "Quick save", "Program", {SDLK_F5}},
	{"quick_load", "Load the last game", nullptr, {SDLK_F9}},
	{"fullscreen", "Full screen or window", nullptr, {SDLK_F11}},
	{"debug_window", "Technical details", nullptr, {SDLK_F1}},
	{"cheats", "Cheats", nullptr, {SDLK_F2}}
}};

namespace
{
// none for what isn't a key
KeyCode get_key(const SDL_Event& event)
{
	if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_BUTTON_UP) return mouse_button_bit | event.button.button;
	if (event.type != SDL_EVENT_KEY_DOWN && event.type != SDL_EVENT_KEY_UP) return 0;
	switch (event.key.key)
	{
	// both are the same
	case SDLK_RSHIFT: return SDLK_LSHIFT;
	case SDLK_RCTRL: return SDLK_LCTRL;
	case SDLK_RALT: return SDLK_LALT;
	// the equals key has the plus with shift on some layouts
	case SDLK_PLUS:
	case SDLK_EQUALS: return SDLK_KP_PLUS;
	case SDLK_MINUS: return SDLK_KP_MINUS;
	default: return event.key.key;
	}
}
} // namespace

namespace
{
// what the key at this place is on the current keyboard, as get_key() would tell
KeyCode resolve(KeyCode key)
{
	return (key & mouse_button_bit) == 0 && (key & place_bit) != 0 ? KeyCode(SDL_GetKeyFromScancode(SDL_Scancode(key & ~place_bit), SDL_KMOD_NONE, false)) : key;
}
} // namespace

KeyMap get_usual_keys()
{
	KeyMap map;
	std::ranges::transform(key_actions, map.begin(), &KeyActionInfo::usual_keys);
	return map;
}

std::string get_key_name(KeyCode key)
{
	key = resolve(key);
	switch (key)
	{
	case 0: return "";
	case SDLK_LSHIFT: return "Shift";
	case SDLK_LCTRL: return "Ctrl";
	case SDLK_LALT: return "Alt";
	case SDLK_KP_PLUS: return "+";
	case SDLK_KP_MINUS: return "-";
	case mouse_button_bit | SDL_BUTTON_LEFT: return "Left mouse button";
	case mouse_button_bit | SDL_BUTTON_MIDDLE: return "Middle mouse button";
	case mouse_button_bit | SDL_BUTTON_RIGHT: return "Right mouse button";
	default: break;
	}
	if ((key & mouse_button_bit) != 0) return std::format("Mouse button {}", key & ~mouse_button_bit);
	const std::string name = SDL_GetKeyName(key);
	return name.empty() ? std::format("Key {}", key) : name;
}

bool KeyBindings::dispatch_event(const SDL_Event& event)
{
	// the window gets no releases while another one has the focus
	if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST) down_keys.clear();
	const KeyCode key = get_key(event);
	if (key == 0) return false;
	const bool is_mouse = (key & mouse_button_bit) != 0;
	if (event.type == SDL_EVENT_KEY_UP || event.type == SDL_EVENT_MOUSE_BUTTON_UP)
	{
		std::erase(down_keys, key);
		return false;
	}
	if (!is_mouse && event.key.repeat) return is_choosing;
	if (is_choosing)
	{
		is_choosing = false;
		chosen_key = key;
		return true;
	}
	// a window that has just been clicked takes all keys, but only needs them while somebody types
	if (is_mouse ? ImGui::GetIO().WantCaptureMouse : ImGui::GetIO().WantTextInput) return false;
	if (!std::ranges::contains(down_keys, key)) down_keys.push_back(key);
	pressed_keys.push_back(key);
	return false;
}

bool KeyBindings::contains(const std::vector<KeyCode>& keys, KeyAction action) const
{
	return std::ranges::any_of(map[std::size_t(action)], [&](KeyCode key) { return key != 0 && std::ranges::contains(keys, resolve(key)); });
}

bool KeyBindings::is_down(KeyAction action) const
{
	return contains(down_keys, action);
}

bool KeyBindings::was_pressed(KeyAction action) const
{
	return contains(pressed_keys, action);
}

std::string KeyBindings::get_name(KeyAction action) const
{
	const std::array<KeyCode, 2>& keys = map[std::size_t(action)];
	return get_key_name(keys[0] != 0 ? keys[0] : keys[1]);
}

bool KeyBindings::can_bind(KeyAction action, std::size_t index, KeyCode key) const
{
	// nobody could get back here without it
	const std::array<KeyCode, 2>& menu_keys = map[std::size_t(KeyAction::Menu)];
	if (action == KeyAction::Menu) return key != 0 || menu_keys[1 - index] != 0;
	return key == 0 || !std::ranges::contains(menu_keys, resolve(key)) || std::ranges::count(menu_keys, 0u) == 0;
}

std::optional<KeyAction> KeyBindings::bind(KeyAction action, std::size_t index, KeyCode key)
{
	if (!can_bind(action, index, key)) return std::nullopt;
	std::optional<KeyAction> old_action;
	for (std::size_t i = 0; i < map.size() && key != 0; i++)
	{
		if ((key_actions[i].situations & key_actions[std::size_t(action)].situations) == 0) continue;
		for (KeyCode& other : map[i])
		{
			if (resolve(other) != resolve(key)) continue;
			other = 0;
			if (KeyAction(i) != action) old_action = KeyAction(i);
		}
	}
	map[std::size_t(action)][index] = key;
	return old_action;
}

void KeyBindings::start_choosing()
{
	is_choosing = true;
	chosen_key.reset();
}

std::optional<KeyCode> KeyBindings::take_chosen_key()
{
	return std::exchange(chosen_key, std::nullopt);
}
} // namespace app
