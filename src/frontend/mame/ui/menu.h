// license:BSD-3-Clause
// copyright-holders:Nicola Salmoria, Aaron Giles, Nathan Woods
/***************************************************************************

    ui/menu.h

    Internal MAME menus for the user interface.

***************************************************************************/
#ifndef MAME_FRONTEND_UI_MENU_H
#define MAME_FRONTEND_UI_MENU_H

#pragma once

#include "ui/ui.h"
#include "ui/menuitem.h"
#include "ui/widgets.h"

#include "language.h"
#include "render.h"

#include "interface/uievents.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>


/***************************************************************************
    FORWARD DECLARATIONS
***************************************************************************/

struct ui_event;

namespace ui {

// what a menu makes of a pointer event: the key it stands for, whether the menu took the event for its own (and
// the base class leaves it be), and whether the menu is to be drawn again
using pointer_result = std::tuple<int, bool, bool>;

// context in which a menu presents its items, used for resolving item colors
enum class menu_color_context : uint8_t
{
	CONFIGURATION,
	SELECTION
};

/***************************************************************************
    TYPE DEFINITIONS
***************************************************************************/

class menu
{
public:
	// flags for menu items
	enum : uint32_t
	{
		FLAG_LEFT_ARROW     = 1U << 0,
		FLAG_RIGHT_ARROW    = 1U << 1,
		FLAG_DEEMPHASIZE    = 1U << 2,
		FLAG_DISABLE        = 1U << 4,
		FLAG_UI_HEADING     = 1U << 5,
		FLAG_COLOR_BOX      = 1U << 6
	};

	virtual ~menu();

	// setting menu heading
	template <typename... T>
	void set_heading(T &&... args)
	{
		if (!m_heading)
			m_heading.emplace(std::forward<T>(args)...);
		else
			m_heading->assign(std::forward<T>(args)...);
	}

	std::optional<std::string> const &heading() const { return m_heading; }

	// append a new item to the end of the menu
	int item_append(const std::string &text, uint32_t flags, void *ref, menu_item_type type = menu_item_type::UNKNOWN, menu_item_color_state color_state = menu_item_color_state::NORMAL) { return item_append(std::string(text), std::string(), flags, ref, type, color_state); }
	int item_append(const std::string &text, const std::string &subtext, uint32_t flags, void *ref, menu_item_type type = menu_item_type::UNKNOWN, menu_item_color_state color_state = menu_item_color_state::NORMAL) { return item_append(std::string(text), std::string(subtext), flags, ref, type, color_state); }
	int item_append(std::string &&text, uint32_t flags, void *ref, menu_item_type type = menu_item_type::UNKNOWN, menu_item_color_state color_state = menu_item_color_state::NORMAL) { return item_append(text, std::string(), flags, ref, type, color_state); }
	int item_append(std::string &&text, std::string &&subtext, uint32_t flags, void *ref, menu_item_type type = menu_item_type::UNKNOWN, menu_item_color_state color_state = menu_item_color_state::NORMAL);
	int item_append(menu_item item) { return item_append(item.text(), item.subtext(), item.flags(), item.ref(), item.type(), item.color_state()); }
	int item_append(menu_item_type type, uint32_t flags = 0);
	int item_append_on_off(const std::string &text, bool state, uint32_t flags, void *ref, menu_item_type type = menu_item_type::UNKNOWN);

	// room for what the menu draws itself above and below its items, in lines of text and in box borders, a fifth of a
	// row each; top_on_box: what it draws above lies on the box of the menu, as the title does
	void set_custom_space(float top_lines, float top_borders, float bottom_lines, float bottom_borders, bool top_on_box = false);
	// the same, with lines as high as the rows of the items
	void set_custom_rows(float top_rows, float top_borders, float bottom_rows, float bottom_borders);
	// the same for a hint box with the given number of lines below the items
	void set_hint_space(uint32_t lines) { set_custom_space(0.0F, 0.0F, float(lines), HINT_BOX_BORDERS); }

	// reset the menus, clearing everything
	static void stack_reset(mame_ui_manager &ui) { get_global_state(ui).stack_reset(); }

	// push a new menu onto the stack
	template <typename T, typename... Params>
	static void stack_push(Params &&... args)
	{
		stack_push(std::make_unique<T>(std::forward<Params>(args)...));
	}
	template <typename T, typename... Params>
	static void stack_push_special_main(Params &&... args)
	{
		std::unique_ptr<menu> ptr(std::make_unique<T>(std::forward<Params>(args)...));
		ptr->set_special_main_menu(true);
		stack_push(std::move(ptr));
	}

	// pop a menu from the stack
	static void stack_pop(mame_ui_manager &ui) { get_global_state(ui).stack_pop(); }

	// test whether there are any menus in the stack
	static bool stack_empty(mame_ui_manager &ui) { return !get_global_state(ui).topmost_menu<menu>(); }

	// test if one of the menus in the stack requires hide disable
	static bool stack_has_special_main_menu(mame_ui_manager &ui) { return get_global_state(ui).stack_has_special_main_menu(); }

	// master handler
	static delegate<uint32_t ()> get_ui_handler(mame_ui_manager &mui, render_target &target);

	// Used by sliders
	void validate_selection(int scandir);

	bool do_handle();

protected:
	using bitmap_ptr = widgets_manager::bitmap_ptr;
	using texture_ptr = widgets_manager::texture_ptr;

	// flags to pass to set_process_flags
	enum
	{
		PROCESS_NOKEYS      = 1 << 0,
		PROCESS_LR_ALWAYS   = 1 << 1,
		PROCESS_LR_REPEAT   = 1 << 2,
		PROCESS_CUSTOM_NAV  = 1 << 3,
		PROCESS_CUSTOM_ONLY = 1 << 4,
		PROCESS_ONLYCHAR    = 1 << 5,
		PROCESS_NOINPUT     = 1 << 6,
		PROCESS_IGNOREPAUSE = 1 << 7
	};

	// options for reset
	enum class reset_options
	{
		SELECT_FIRST,
		REMEMBER_POSITION,
		REMEMBER_REF
	};

	// menu-related events
	struct event
	{
		void        *itemref;   // reference for the selected item or nullptr
		menu_item   *item;      // selected item or nullptr
		int         iptkey;     // one of the IPT_* values from inpttype.h
		char32_t    unichar;    // Unicode character if iptkey == IPT_SPECIAL
	};

	menu(mame_ui_manager &mui, render_target &target);

	mame_ui_manager &ui() const { return m_ui; }
	running_machine &machine() const { return m_ui.machine(); }
	render_target &target() const { return *m_target; }
	render_container &container() const { return *m_target->ui_container(); }

	bool is_special_main_menu() const { return m_special_main_menu; }
	bool is_one_shot() const { return m_one_shot; }
	bool is_active() const { return m_active; }

	void set_one_shot(bool oneshot) { m_one_shot = oneshot; }
	void set_needs_prev_menu_item(bool needs) { m_needs_prev_menu_item = needs; }
	void reset(reset_options options);
	void reset_parent(reset_options options) { m_parent->reset(options); }

	template <typename T> T *topmost_menu() const { return m_global_state.topmost_menu<T>(); }
	template <typename T> static T *topmost_menu(mame_ui_manager &ui) { return get_global_state(ui).topmost_menu<T>(); }
	void stack_pop() { m_global_state.stack_pop(); }
	void stack_reset() { m_global_state.stack_reset(); }
	bool stack_has_special_main_menu() const { return m_global_state.stack_has_special_main_menu(); }

	menu_item &item(int index) { return m_items[index]; }
	menu_item const &item(int index) const { return m_items[index]; }
	int item_count() const { return m_items.size(); }

	// retrieves the ref of the currently selected menu item or nullptr
	void *get_selection_ref() const { return selection_valid() ? m_items[m_selected].ref() : nullptr; }

	menu_item &selected_item() { return m_items[m_selected]; }
	menu_item const &selected_item() const { return m_items[m_selected]; }
	int selected_index() const { return m_selected; }
	bool selection_valid() const { return (0 <= m_selected) && (m_items.size() > m_selected); }
	bool is_selected(int index) const { return selection_valid() && (m_selected == index); }
	bool is_first_selected() const { return 0 == m_selected; }
	bool is_last_selected() const { return (m_items.size() - 1) == m_selected; }

	// changes the index of the currently selected menu item
	void set_selection(void *selected_itemref);
	void set_selected_index(int index) { m_selected = index; }
	void select_first_item();
	void select_last_item();

	// lines count the rows of the list, the empty rows over the headings among them
	void set_top_line(int index) { top_line = (0 < index) ? (item_rows(index) - 1) : 0; }
	void centre_selection() { top_line = std::max(item_rows(m_selected + 1) - 1 - (m_visible_lines / 2), 0); }

	// test if the given key is pressed and we haven't already reported a key
	bool exclusive_input_pressed(int &iptkey, int key, int repeat);

	// the custom room in whole pixels; its lines are rows or lines of text
	float custom_line_height() const { return m_custom_rows ? m_row_height : m_line_height; }
	float get_customtop() const { return (m_customtop_lines * custom_line_height()) + (m_customtop_borders * m_tb_border); }
	bool customtop_on_box() const { return m_customtop_on_box; }
	float get_custombottom() const { return (m_custombottom_lines * custom_line_height()) + (m_custombottom_borders * m_tb_border); }
	float exact_customtop() const { return (m_customtop_lines * (m_custom_rows ? ui().target_row_height() : ui().target_font_height())) + (m_customtop_borders * ui().box_tb_border()); }
	float exact_custombottom() const { return (m_custombottom_lines * (m_custom_rows ? ui().target_row_height() : ui().target_font_height())) + (m_custombottom_borders * ui().box_tb_border()); }

	std::pair<uint32_t, uint32_t> target_size() const { return m_last_size; }
	float x_aspect() const { return m_last_aspect; }
	float line_height() const { return m_line_height; }
	float line_width() const { return m_line_width; }
	float row_height() const { return m_row_height; }
	float text_offset() const { return m_text_offset; }
	float gutter_width() const { return m_gutter_width; }
	float tb_border() const { return m_tb_border; }
	float lr_border() const { return m_lr_border; }
	float lr_arrow_width() const { return m_lr_arrow_width; }
	float ud_arrow_width() const { return m_ud_arrow_width; }

	void set_row_height(float row_height);

	float get_string_width(std::string_view s) const { return ui().get_string_width(target(), s, line_height()); }
	text_layout create_layout(float width = 1.0, text_layout::text_justify justify = text_layout::text_justify::LEFT, text_layout::word_wrapping wrap = text_layout::word_wrapping::WORD);

	void draw_text_normal(
			std::string_view text,
			float x, float y, float width,
			text_layout::text_justify justify, text_layout::word_wrapping wrap,
			rgb_t color)
	{
		ui().draw_text_full(
				target(),
				text,
				x, y, width, justify, wrap,
				mame_ui_manager::NORMAL, color, ui().colors().text_bg_color(),
				nullptr, nullptr,
				line_height());
	}

	float get_text_width(
			std::string_view text,
			float x, float y, float width,
			text_layout::text_justify justify, text_layout::word_wrapping wrap)
	{
		float result;
		ui().draw_text_full(
				target(),
				text,
				x, y, width, justify, wrap,
				mame_ui_manager::NONE, rgb_t::white(), rgb_t::black(),
				&result, nullptr,
				line_height());
		return result;
	}

	std::pair<float, float> get_text_dimensions(
			std::string_view text,
			float x, float y, float width,
			text_layout::text_justify justify, text_layout::word_wrapping wrap)
	{
		std::pair<float, float> result;
		ui().draw_text_full(
				target(),
				text,
				x, y, width, justify, wrap,
				mame_ui_manager::NONE, rgb_t::white(), rgb_t::black(),
				&result.first, &result.second,
				line_height());
		return result;
	}

	// highlight
	void highlight(float x0, float y0, float x1, float y1, rgb_t bgcolor, box_corners round = box_corners::ALL);
	void focus_ring(float x0, float y0, float x1, float y1, box_corners round = box_corners::ALL);
	void draw_heading_rules(float x1, float x2, float mid, float heading_width, rgb_t text_color);
	// the header of a panel of the launcher: a line of text with the padding of the box above and below it, ended by a
	// rule
	float panel_header_top(float y1) const { return y1 + tb_border(); }
	float panel_header_rule(float y1) const { return panel_header_top(y1) + line_height() + tb_border(); }
	// the title of a menu: a box as wide as what it titles, lying on the box of the menu
	void draw_title_box(float x1, float y1, float x2, float text_height, rgb_t fill, box_corners round = box_corners::ALL);
	// the sign of missing content, centred in a rectangle: a picture, a line saying what is missing and one saying why
	// there is none
	void draw_missing_content(float left, float top, float right, float bottom, ui::icon which, std::string_view what, std::string_view why = std::string_view());
	float missing_content_height(float width, float height, std::string_view why) const;

	// the search typed while a list is shown, in a box over the list in the corner of its box; it takes no room from
	// the list
	void draw_search_box(std::string_view search, float left, float right, float bottom);
	void draw_search_box(std::string_view search);
	// a heading stands over an empty row, which ends the group of rows over it; the first item and an item under a
	// divider need none, and item_rows counts rows with them
	bool is_heading(int itemnum) const;
	bool has_heading_gap(int itemnum) const;
	int item_rows(int items) const;
	int row_item(int row) const;
	// the empty row over a heading is the one before its text
	bool is_heading_gap(int itemnum, int row) const { return has_heading_gap(itemnum) && ((item_rows(itemnum + 1) - 1) > row); }
	float title_height() const { return line_height() + (2.0f * tb_border()); }
	float level_title_top(float origy1) const { return origy1 - get_customtop() - line_height() - (2.0f * tb_border()); }

	// draw arrow
	void draw_arrow(float x0, float y0, float x1, float y1, rgb_t fgcolor, uint32_t orientation);

	// draw header and footer text
	void extra_text_render(float top, float bottom, float origx1, float origy1, float origx2, float origy2, std::string_view header, std::string_view footer);
	void extra_text_position(float origx1, float origx2, float origy, float yspan, text_layout &layout,
		int direction, float &x1, float &y1, float &x2, float &y2);

	// a shadow is not drawn with its box, which is drawn after the box of the menu: it would lie on that. it is drawn
	// first on the frame after, which differs from this one only as a menu opens or closes or the target is resized
	void draw_shadow(float x0, float y0, float x1, float y1)
	{
		m_box_shadows.push_back({ x0, y0, x1, y1, ui().box_radius() });
	}
	void draw_box_shadows()
	{
		for (auto const &box : m_box_shadows)
			ui().painter().shadow(container(), box[0], box[1], box[2], box[3], box[4]);
		m_box_shadows.clear();
	}

	// a box of lines of text for the custom room above or below a menu; given a pitch taller than the text, every line
	// takes that much room with the text centred in it. the box is as wide as the wider of its text and the room from
	// origx1 to origx2, or from box_x1 to box_x2 where they are given
	template <typename Iter>
	float draw_text_box(
			Iter begin, Iter end,
			float origx1, float origx2, float y1, float y2,
			ui::text_layout::text_justify justify, ui::text_layout::word_wrapping wrap, bool scale,
			rgb_t fgcolor, rgb_t bgcolor, float text_size, bool hint = false, float pitch = 0.0f,
			float box_x1 = 0.0f, float box_x2 = 0.0f, bool shadow = true, box_corners round = box_corners::ALL)
	{
		// size up the text
		float const origwidth(origx2 - origx1 - (2.0f * lr_border()));
		float maxwidth(origwidth);
		for (Iter it = begin; it != end; ++it)
		{
			std::string_view const &line(*it);
			if (!line.empty())
			{
				text_layout layout(*ui().get_font(), text_size * x_aspect(), text_size, 1.0, justify, wrap);
				layout.add_text(line, rgb_t::white(), rgb_t::black());
				maxwidth = (std::max)(layout.actual_width(), maxwidth);
			}
		}
		if (scale && (origwidth < maxwidth))
		{
			text_size *= origwidth / maxwidth;
			maxwidth = origwidth;
		}

		// draw containing box
		float const pad(hint ? (2.0f * lr_border()) : lr_border());
		float boxleft(0.5f - (maxwidth * 0.5f) - pad);
		float boxright(0.5f + (maxwidth * 0.5f) + pad);
		if (box_x1 < box_x2)
		{
			boxleft = box_x1;
			boxright = box_x2;
		}
		if (hint)
			ui().draw_hint_box(container(), boxleft, y1, boxright, y2, bgcolor);
		else
		{
			if (shadow)
				draw_shadow(boxleft, y1, boxright, y2);
			ui().draw_outlined_box(container(), boxleft, y1, boxright, y2, bgcolor, false, round);
		}

		// inset box and draw content
		float const textleft(0.5f - (maxwidth * 0.5f));
		float const lead((std::max)(pitch, text_size) - text_size);
		y1 += (hint ? (2.0f * tb_border()) : tb_border()) + (0.5f * lead);
		for (Iter it = begin; it != end; ++it)
		{
			ui().draw_text_full(
					target(), std::string_view(*it),
					textleft, y1, maxwidth, justify, wrap,
					mame_ui_manager::NORMAL, fgcolor, ui().colors().text_bg_color(),
					nullptr, nullptr, text_size);
			y1 += lead + text_size;
		}

		// in case you want another box of similar width
		return maxwidth;
	}

	template <typename Iter>
	float draw_text_box(
			Iter begin, Iter end,
			float origx1, float origx2, float y1, float y2,
			ui::text_layout::text_justify justify, ui::text_layout::word_wrapping wrap, bool scale,
			rgb_t fgcolor, rgb_t bgcolor)
	{
		return draw_text_box(begin, end, origx1, origx2, y1, y2, justify, wrap, scale, fgcolor, bgcolor, line_height());
	}

	// the same for a box lying on the box of the menu: no shadow of its own and square corners where it joins it
	template <typename Iter>
	float draw_text_box(
			Iter begin, Iter end,
			float origx1, float origx2, float y1, float y2,
			ui::text_layout::text_justify justify, ui::text_layout::word_wrapping wrap, bool scale,
			rgb_t fgcolor, rgb_t bgcolor, box_corners round)
	{
		return draw_text_box(begin, end, origx1, origx2, y1, y2, justify, wrap, scale, fgcolor, bgcolor, line_height(), false, 0.0f, 0.0f, 0.0f, false, round);
	}

	// box borders above the lines of a hint box, as many as below them with the gap to the menu
	static constexpr float const HINT_BOX_BORDERS = 6.0f;
	float hint_box_height(uint32_t lines) const
	{
		return (float(lines) * line_height()) + (HINT_BOX_BORDERS * tb_border());
	}

	// draw a hint below the menu
	template <typename Iter>
	void draw_hint_box(
			Iter begin, Iter end,
			float origx1, float origx2, float origy2, float bottom,
			ui::text_layout::word_wrapping wrap)
	{
		draw_hint_box(begin, end, origx1, origx2, origy2, bottom, wrap, ui().colors().hint_bg_color());
	}

	template <typename Iter>
	void draw_hint_box(
			Iter begin, Iter end,
			float origx1, float origx2, float origy2, float bottom,
			ui::text_layout::word_wrapping wrap, rgb_t bgcolor)
	{
		draw_hint_box(begin, end, origx1, origx2, origy2, bottom, wrap, ui().colors().hint_text_color(), bgcolor);
	}

	// the same in given colours, for a menu that previews them
	template <typename Iter>
	void draw_hint_box(
			Iter begin, Iter end,
			float origx1, float origx2, float origy2, float bottom,
			ui::text_layout::word_wrapping wrap, rgb_t fgcolor, rgb_t bgcolor)
	{
		draw_text_box(
				begin, end, origx1, origx2, origy2 + (2.0f * tb_border()), origy2 + bottom,
				ui::text_layout::text_justify::CENTER, wrap, false, fgcolor, bgcolor, line_height(), true);
	}

	void draw_background();

	// draw additional menu content
	virtual void recompute_metrics(uint32_t width, uint32_t height, float aspect);
	virtual void custom_render(uint32_t flags, void *selectedref, float top, float bottom, float origx1, float origy1, float origx2, float origy2);

	// context for resolving item colors (selection menus vs. configuration menus)
	virtual menu_color_context color_context() const noexcept { return menu_color_context::CONFIGURATION; }

	// access to pointer state
	bool have_pointer() const noexcept { return m_global_state.have_pointer(); }
	bool pointer_idle() const noexcept { return (track_pointer::IDLE == m_pointer_state) && have_pointer(); }
	bool pointer_in_rect(float x0, float y0, float x1, float y1) const noexcept { return m_global_state.pointer_in_rect(x0, y0, x1, y1); }
	std::pair<float, float> pointer_location() const noexcept { return m_global_state.pointer_location(); }
	osd::ui_event_handler::pointer pointer_type() const noexcept { return m_global_state.pointer_type(); }

	// derived classes that override handle_events need to call these for pointer events
	std::pair<int, bool> handle_pointer_update(uint32_t flags, ui_event const &uievt);
	std::pair<int, bool> handle_pointer_leave(uint32_t flags, ui_event const &uievt);
	std::pair<int, bool> handle_pointer_abort(uint32_t flags, ui_event const &uievt);

	// overridable event handling
	void set_process_flags(uint32_t flags) { m_process_flags = flags; }
	virtual bool handle_events(uint32_t flags, event &ev);
	virtual bool handle_keys(uint32_t flags, int &iptkey);
	virtual bool custom_ui_back();
	virtual pointer_result custom_pointer_updated(bool changed, ui_event const &uievt);
	virtual bool custom_mouse_scroll(int lines);

	// a list the menu shows with a scrollbar; the menu handles the pointer on it and asks the list to show from the
	// given line. the menu's own items come first
	void add_scrollbar(mame_ui_manager::scrollbar &bar) { m_scrollbars.push_back(&bar); }
	virtual void scroll_list(mame_ui_manager::scrollbar const &bar, int top);
	// whether the pointer is on the bar or dragging its thumb; ask it once the bars are laid out and before anything is
	// drawn over them
	bool scrollbar_active(mame_ui_manager::scrollbar const &bar) const;
	// keeps paging towards the pointer held on the track of a bar; call it every time events are handled
	bool repeat_scrollbar_click() { return (track_pointer::SCROLLBAR == m_pointer_state) && update_scrollbar_click(); }
	// whether the click before the one being made was taken by a scrollbar, so that it does not count towards a
	// multi-click on what the bar scrolls
	bool scrollbar_clicked_first() const noexcept { return nullptr != m_scrollbar_hit; }

	// event notifications
	virtual void menu_activated();
	virtual void menu_deactivated();
	virtual void menu_dismissed();

	static bool is_selectable(menu_item const &item)
	{
		return (!(item.flags() & menu::FLAG_DISABLE) && (item.type() != menu_item_type::SEPARATOR));
	}

	// get arrows status
	template <typename T>
	static uint32_t get_arrow_flags(T min, T max, T actual)
	{
		return ((actual > min) ? FLAG_LEFT_ARROW : 0) | ((actual < max) ? FLAG_RIGHT_ARROW : 0);
	}

	static bool reentered_rect(float x0, float y0, float x1, float y1, float l, float t, float r, float b)
	{
		return
				((x0 < l) || (x0 >= r) || (y0 < t) || (y0 >= b)) &&
				((x1 >= l) && (x1 < r) && (y1 >= t) && (y1 < b));
	}

	std::pair<bool, bool> check_drag_conversion(float x, float y, float x_base, float y_base, float threshold) const
	{
		float const dx(std::abs((x - x_base) / x_aspect()));
		float const dy(std::abs(y - y_base));
		if ((dx > dy) && (dx >= threshold))
			return std::make_pair(true, false);
		else if ((dy >= dx) && (dy > threshold))
			return std::make_pair(false, true);
		else
			return std::make_pair(false, false);
	}

	template <typename T>
	static T drag_scroll(float location, float base, float &last, float unit, T start, T min, T max)
	{
		// set thresholds depending on the direction for hysteresis and clamp to valid range
		T const targetdelta((location - (std::abs(unit) * ((location > last) ? 0.3F : -0.3F)) - base) / unit);
		last = base + (float(targetdelta) * unit);
		return std::clamp(start + targetdelta, min, max);
	}

private:
	// pointer tracking state
	enum class track_pointer
	{
		IDLE,
		IGNORED,
		COMPLETED,
		CUSTOM,
		TRACK_LINE,
		SCROLL,
		ADJUST,
		SCROLLBAR
	};

	class global_state : public widgets_manager
	{
	public:
		global_state(mame_ui_manager &ui);
		global_state(global_state const &) = delete;
		global_state(global_state &&) = delete;
		~global_state();

		bitmap_argb32 *bgrnd_bitmap() { return m_bgrnd_bitmap.get(); }
		render_texture *bgrnd_texture() { return m_bgrnd_texture.get(); }

		template <typename T>
		T *topmost_menu() const { return dynamic_cast<T *>(m_stack.get()); }

		void stack_push(std::unique_ptr<menu> &&menu);
		void stack_pop();
		void stack_reset();
		void clear_free_list();
		bool stack_has_special_main_menu() const;

		void hide_menu() { m_hide = true; }

		void set_target(render_target &target)
		{
			m_target = &target;
		}
		uint32_t ui_handler();

		bool have_pointer() const noexcept
		{
			return 0 <= m_current_pointer;
		}
		bool pointer_in_rect(float x0, float y0, float x1, float y1) const noexcept
		{
			return (m_pointer_x >= x0) && (m_pointer_x < x1) && (m_pointer_y >= y0) && (m_pointer_y < y1);
		}
		std::pair<float, float> pointer_location() const noexcept
		{
			return std::make_pair(m_pointer_x, m_pointer_y);
		}
		osd::ui_event_handler::pointer pointer_type() const noexcept
		{
			return m_pointer_type;
		}

		std::pair<bool, bool> use_pointer(render_target &target, render_container &container, ui_event const &event);

	protected:
		mame_ui_manager                 &m_ui;

	private:
		bitmap_ptr                      m_bgrnd_bitmap;
		texture_ptr                     m_bgrnd_texture;

		std::unique_ptr<menu>           m_stack;
		std::unique_ptr<menu>           m_free;

		bool                            m_hide;

		render_target                   *m_target;
		s32                             m_current_pointer;      // current active pointer ID or -1 if none
		osd::ui_event_handler::pointer  m_pointer_type;         // current pointer type
		u32                             m_pointer_buttons;      // depressed buttons for current pointer
		float                           m_pointer_x;
		float                           m_pointer_y;
		bool                            m_pointer_hit;
	};

	// this is to satisfy the std::any requirement that objects be copyable
	class global_state_wrapper : public global_state
	{
	public:
		global_state_wrapper(mame_ui_manager &ui) : global_state(ui) { }
		global_state_wrapper(global_state_wrapper const &that) : global_state(that.m_ui) { }
	};

	// process a menu, returning any interesting events
	std::pair<int, bool> handle_primary_down(uint32_t flags, ui_event const &uievt);
	std::pair<int, bool> update_line_click(ui_event const &uievt);
	bool update_drag_scroll(ui_event const &uievt);
	std::pair<int, bool> update_drag_adjust(ui_event const &uievt);
	std::pair<int, bool> check_touch_drag(ui_event const &uievt);
	bool press_scrollbar(std::pair<float, float> location);
	bool update_scrollbar_click();

	// drawing the menu
	void do_draw_menu();
	virtual void draw(uint32_t flags);

	// resolve the color for deemphasized item text in the current color context
	rgb_t deemphasis_color(uint32_t flags) const;

	// request the specific handling of the game selection main menu
	void set_special_main_menu(bool disable);

	// to be implemented in derived classes
	virtual void populate() = 0;

	// to be implemented in derived classes
	virtual bool handle(event const *ev) = 0;

	void extra_text_draw_box(float origx1, float origx2, float origy, float yspan, std::string_view text, int direction);

	void activate_menu(render_target &target);
	bool check_metrics();
	bool do_rebuild();
	void force_visible_selection();
	// keep the selection in view after it moved, a row clear of the end of the list where it goes on
	void follow_selection();

	// push a new menu onto the stack
	static void stack_push(std::unique_ptr<menu> &&menu) { menu->m_global_state.stack_push(std::move(menu)); }

	static global_state &get_global_state(mame_ui_manager &ui);

protected: // TODO: remove need to expose these - only used here and in selmenu.cpp
	int top_line;           // main box top line
	int m_visible_lines;    // main box visible lines, all of rows of items

private:
	global_state            &m_global_state;        // reference to global state for session
	mame_ui_manager         &m_ui;                  // UI we are attached to
	render_target           *m_target;              // render_target whose UI container we render into
	std::unique_ptr<menu>   m_parent;               // pointer to parent menu in the stack

	std::optional<std::string> m_heading;           // menu heading
	std::vector<menu_item>  m_items;                // array of items
	bool                    m_rebuilding;           // ensure items are only added during rebuild

	std::pair<uint32_t, uint32_t> m_last_size;      // pixel size of UI container when metrics were computed
	float                   m_last_aspect;          // aspect ratio of UI container when metrics were computed
	uint32_t                m_last_epoch;           // metrics epoch of the UI when metrics were computed: it stands for the rows, the padding and the font
	float                   m_line_height;
	float                   m_line_width;           // width of a rule
	float                   m_row_height;           // height of a menu item row
	float                   m_text_offset;          // from the top of a row to the top of its text
	float                   m_gutter_width;
	float                   m_tb_border;
	float                   m_lr_border;
	float                   m_lr_arrow_width;
	float                   m_ud_arrow_width;

	float                   m_items_left;           // left of the area where the items are drawn
	float                   m_items_right;          // right of the area where the items are drawn
	float                   m_items_top;            // top of the area where the items are drawn
	float                   m_items_bottom;         // bottom border of the box of the menu
	float                   m_adjust_top;           // top of the "increase"/"decrease" arrows
	float                   m_adjust_bottom;        // bottom of the "increase"/"decrease" arrows
	float                   m_decrease_left;        // left of the "decrease" arrow
	float                   m_increase_left;        // left of the "increase" arrow
	mame_ui_manager::scrollbar m_scrollbar;        // the scrollbar of the menu's own items
	std::vector<mame_ui_manager::scrollbar *> m_scrollbars; // the scrollbars of the lists the menu shows
	mame_ui_manager::scrollbar *m_scrollbar_hit;   // the bar the pointer is on
	std::vector<std::array<float, 5>> m_box_shadows; // left, top, right, bottom and corner radius of the boxes drawn last whose shadows come first
	bool                    m_scroll_drag;          // true if the pointer grabbed the thumb
	bool                    m_items_drawn;          // have we drawn the items at least once?

	track_pointer           m_pointer_state;        // tracking state for currently active pointer
	std::pair<float, float> m_pointer_down;         // start location of tracked pointer action
	std::pair<float, float> m_pointer_updated;      // location where pointer tracking was updated
	int                     m_pointer_line;         // the line we're tracking pointer motion in
	std::chrono::steady_clock::time_point m_pointer_repeat;
	int                     m_accumulated_wheel;    // accumulated scroll wheel/gesture movement

	uint32_t                m_process_flags;        // event processing options
	int                     m_selected;             // which item is selected
	bool                    m_special_main_menu;    // true if no real emulation running under the menu
	bool                    m_one_shot;             // true for menus outside the normal stack
	bool                    m_needs_prev_menu_item; // true to automatically create item to dismiss menu
	bool                    m_active;               // whether the menu is currently visible and topmost

	float                   m_customtop_lines = 0.0F;
	float                   m_customtop_borders = 0.0F;
	float                   m_custombottom_lines = 0.0F;
	float                   m_custombottom_borders = 0.0F;
	bool                    m_custom_rows = false;
	bool                    m_customtop_on_box = false;

	int                     m_resetpos;             // item index to select after repopulating
	void                    *m_resetref;            // item reference value to select after repopulating
};


template <typename Base = menu>
class autopause_menu : public Base
{
protected:
	using Base::Base;

	virtual void menu_activated() override
	{
		m_was_paused = this->machine().paused();
		if (m_was_paused)
			m_unpaused = false;
		else if (!m_unpaused)
			this->machine().pause();
		Base::menu_activated();
	}

	virtual void menu_deactivated() override
	{
		m_unpaused = !this->machine().paused();
		if (!m_was_paused && !m_unpaused)
			this->machine().resume();
		Base::menu_deactivated();
	}

private:
	bool m_was_paused = false;
	bool m_unpaused = false;
};


} // namespace ui

#endif  // MAME_FRONTEND_UI_MENU_H
