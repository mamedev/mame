// license:BSD-3-Clause
// copyright-holders:Nicola Salmoria, Aaron Giles, Nathan Woods
/***************************************************************************

    ui/widgets.h

    Internal MAME widgets for the user interface.

***************************************************************************/

#ifndef MAME_FRONTEND_UI_WIDGETS_H
#define MAME_FRONTEND_UI_WIDGETS_H

#pragma once

#include "bitmap.h"
#include "render.h"

#include <array>
#include <functional>
#include <memory>
#include <utility>


namespace ui {

/***************************************************************************
TYPE DEFINITIONS
***************************************************************************/

class widgets_manager
{
public:
	widgets_manager(render_manager &render);

	render_texture *arrow_texture() { return m_arrow_texture.get(); }

	class texture_destroyer
	{
	public:
		texture_destroyer(render_manager &manager) : m_manager(manager) { }
		void operator()(render_texture *texture) const { m_manager.get().texture_free(texture); }
	private:
		std::reference_wrapper<render_manager> m_manager;
	};

	using bitmap_ptr = std::unique_ptr<bitmap_argb32>;
	using texture_ptr = std::unique_ptr<render_texture, texture_destroyer>;

private:
	static void render_triangle(bitmap_argb32 &dest, bitmap_argb32 &source, const rectangle &sbounds, void *param);

	texture_ptr m_arrow_texture;
};

// boxes are laid on the pixels of the target, edges and corners on the boundaries of pixels, so that a border a pixel
// wide is a pixel wide all round at any size of the target

// the corners of a box that are round; the others are square, as on a side where a box lies on another
enum class box_corners : uint8_t
{
	NONE         = 0,
	BOTTOM_LEFT  = 1U << 0,
	BOTTOM_RIGHT = 1U << 1,
	BOTTOM       = BOTTOM_LEFT | BOTTOM_RIGHT,
	TOP_RIGHT    = 1U << 2,
	TOP_LEFT     = 1U << 3,
	TOP          = TOP_LEFT | TOP_RIGHT,
	ALL          = TOP | BOTTOM,
	// for a box lying in the bottom left corner of another: round where the other is, and across from it
	DIAGONAL     = BOTTOM_LEFT | TOP_RIGHT
};

enum class box_sides : uint8_t
{
	NONE   = 0,
	TOP    = 1U << 0,
	BOTTOM = 1U << 1,
	LEFT   = 1U << 2,
	RIGHT  = 1U << 3,
	ALL    = TOP | BOTTOM | LEFT | RIGHT
};

class panel_painter
{
public:
	panel_painter(render_manager &render);

	void shadow(render_container &container, float x0, float y0, float x1, float y1, float radius);
	void fill(render_container &container, float x0, float y0, float x1, float y1, float radius, rgb_t color, box_corners round = box_corners::ALL);
	// the border of a box, a pixel of the target wide; a box that lies on another is open on the side where they meet
	void border(render_container &container, float x0, float y0, float x1, float y1, float radius, rgb_t color, box_corners round = box_corners::ALL, box_sides sides = box_sides::ALL);
	// the outline of the tabs along the top of a box; the tab shown is open at the bottom, the others stand on the line
	// under them
	void tabs(render_container &container, float x0, float x1, float top, float bottom, int count, int shown, float radius, rgb_t color);
	void focus_ring(render_container &container, float x0, float y0, float x1, float y1, float radius, rgb_t color, box_corners round = box_corners::ALL);

private:
	struct box
	{
		float x0, y0;    // top left corner
		float x1, y1;    // bottom right corner
		float rx, ry;    // the size of a rounded corner
	};

	box lay_out(render_container &container, float x0, float y0, float x1, float y1, float radius) const;
	std::pair<float, float> pixel_size(render_container &container) const;
	std::pair<float, float> corner_size(render_container &container, box const &bounds, float radius) const;
	struct corners { bool top_left, top_right, bottom_left, bottom_right; };
	static corners round_corners(box_corners round);
	void ring(render_container &container, box const &bounds, rgb_t color, render_texture &corner, float thickness, box_corners round, box_sides sides);

	static void render_corner(bitmap_argb32 &dest, bitmap_argb32 &source, const rectangle &sbounds, void *param);
	template <unsigned Thickness>
	static void render_ring(bitmap_argb32 &dest, bitmap_argb32 &source, const rectangle &sbounds, void *param);
	static void render_shadow_corner(bitmap_argb32 &dest, bitmap_argb32 &source, const rectangle &sbounds, void *param);
	static void render_shadow_side(bitmap_argb32 &dest, bitmap_argb32 &source, const rectangle &sbounds, void *param);
	static void render_shadow_cap(bitmap_argb32 &dest, bitmap_argb32 &source, const rectangle &sbounds, void *param);

	render_manager &m_render;
	widgets_manager::texture_ptr m_corner;
	widgets_manager::texture_ptr m_border_ring;
	widgets_manager::texture_ptr m_focus_ring;
	widgets_manager::texture_ptr m_shadow_corner;
	widgets_manager::texture_ptr m_shadow_side;     // fades towards the left edge
	widgets_manager::texture_ptr m_shadow_cap;      // fades towards the top edge
};


// the icons the interface draws itself, each in a square: white where the drawing is, so that the palette gives it its
// colour
enum class icon : unsigned
{
	// the buttons of the toolbar of the launcher, then the filled star of a favourite
	FAVORITE,
	SAVE,
	AUDIT,
	INFO,
	PREVMENU,
	EXIT,
	FAVORITE_SET,
	SEARCH,
	// the buttons that show and hide the panels of the launcher: left, bottom, right, each as shown and as hidden
	LEFT_PANEL,
	LEFT_PANEL_HIDDEN,
	BOTTOM_PANEL,
	BOTTOM_PANEL_HIDDEN,
	RIGHT_PANEL,
	RIGHT_PANEL_HIDDEN,
	NO_IMAGE,
	COUNT
};

// keeps the icons as textures, drawn again when the size in pixels asked for changes
class icon_store
{
public:
	icon_store(render_manager &render);
	~icon_store();

	render_texture &texture(icon which, s32 pixel_size);

private:
	struct entry
	{
		bitmap_argb32           mask;
		render_texture *        texture;
		s32                     size;
	};

	render_manager &m_render;
	std::array<entry, unsigned(icon::COUNT)> m_entries;
};

} // namespace ui

#endif  // MAME_FRONTEND_UI_WIDGETS_H
