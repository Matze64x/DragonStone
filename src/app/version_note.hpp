#pragma once

namespace app
{
struct MenuContext;

// What this program is, apart from the menus of the original game: its version, and what there is to say about updates. While ImGui's frame is made, in the lower left corner.
// Returns whether the player wants to install the new version now, which is only possible if it may restart.
bool draw_version_note(MenuContext& context, bool may_restart);
} // namespace app
