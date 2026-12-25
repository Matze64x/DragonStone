#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <SDL3/SDL.h>

namespace app
{
// everything that a player can do with a key
enum class KeyAction : uint8_t
{
	Menu,
	Forward,
	Backward,
	Left,
	Right,
	Jump,
	Walk,
	Dragon,
	Creature,
	Descend,
	Interact,
	Attack,
	SwitchWeapons,
	Health,
	Mana,
	Skill1,
	Skill2,
	Skill3,
	Skill4,
	Skill5,
	Skill6,
	Skill7,
	Skill8,
	Inventory,
	Skills,
	Map,
	Quests,
	TakeAll,
	Continue,
	Chat,
	Agree,
	Decline,
	QuickSave,
	QuickLoad,
	Fullscreen,
	DebugWindow,
	Cheats,
	Count
};
constexpr std::size_t key_action_count = std::size_t(KeyAction::Count);
constexpr std::size_t skill_key_count = 8;

// An SDL_Keycode, or a mouse button with this bit; 0 for none.
using KeyCode = uint32_t;
constexpr KeyCode mouse_button_bit = 0x80000000u;
// An SDL_Scancode with this bit is a place on the keyboard, whatever the layout has there.
constexpr KeyCode place_bit = 0x10000000u;

// by KeyAction; an action can have two
using KeyMap = std::array<std::array<KeyCode, 2>, key_action_count>;

// When a key does something, as bits. The same key can do several things if they never apply at the same time.
enum KeySituation : uint8_t
{
	Playing = 1,
	Talking = 2,
	WithContainer = 4,
	Always = 7
};

struct KeyActionInfo
{
	// in the settings file
	const char* id;
	const char* name;
	// only for the first one of a group
	const char* group;
	std::array<KeyCode, 2> usual_keys;
	uint8_t situations = Always;
};
extern const std::array<KeyActionInfo, key_action_count> key_actions;
KeyMap get_usual_keys();
// such as "Tab"
std::string get_key_name(KeyCode key);

// Which keys do what, and which of them are down. What ImGui wants doesn't count, except releasing a key whose press counted.
class KeyBindings
{
public:
	explicit KeyBindings(const KeyMap& map) : map(map) {}

	void begin_frame() { pressed_keys.clear(); }
	// after ImGui has got it; returns whether nobody else should, as the player chooses a key with it
	bool dispatch_event(const SDL_Event& event);
	bool is_down(KeyAction action) const;
	// during the frame
	bool was_pressed(KeyAction action) const;
	// of the first key; empty without one
	std::string get_name(KeyAction action) const;

	const KeyMap& get_map() const { return map; }
	void reset() { map = get_usual_keys(); }
	// Takes the key from the action that had it, which is returned. The menu always keeps a key; std::nullopt if nothing else changes.
	std::optional<KeyAction> bind(KeyAction action, std::size_t index, KeyCode key);
	bool can_bind(KeyAction action, std::size_t index, KeyCode key) const;

	// the next key that is pressed isn't used, but can be taken once
	void start_choosing();
	void stop_choosing() { is_choosing = false; }
	std::optional<KeyCode> take_chosen_key();

private:
	KeyMap map;
	std::vector<KeyCode> down_keys;
	std::vector<KeyCode> pressed_keys;
	bool is_choosing = false;
	std::optional<KeyCode> chosen_key;

	bool contains(const std::vector<KeyCode>& keys, KeyAction action) const;
};
} // namespace app
