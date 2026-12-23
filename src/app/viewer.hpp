#pragma once

#include "render/renderer.hpp"
#include "vkte_window/event_handler.hpp"

namespace app
{
// Something to look at in the window.
class Viewer
{
public:
	virtual ~Viewer() = default;
	virtual void update(const vkte::EventHandler& event_handler, float seconds) = 0;
	// valid until the next call of update()
	virtual render::View get_view(vk::Extent2D resolution) const = 0;
	virtual void draw_debug_ui() = 0;
	// whether the mouse only turns the view
	virtual bool captures_mouse() const { return false; }
};
} // namespace app
