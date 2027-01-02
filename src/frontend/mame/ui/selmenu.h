// license:BSD-3-Clause
// copyright-holders:Nicola Salmoria, Aaron Giles, Nathan Woods, Vas Crabb
/***************************************************************************

    ui/selmenu.h

    MAME system/software selection menu.

***************************************************************************/
#ifndef MAME_FRONTEND_UI_SELMENU_H
#define MAME_FRONTEND_UI_SELMENU_H

#pragma once

#include "ui/menu.h"
#include "ui/utils.h"

#include "audit.h"

#include "lrucache.h"

#include <chrono>
#include <map>
#include <memory>
#include <optional>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>


struct ui_system_info;
struct ui_software_info;

class ui_colors;


namespace ui {

enum
{
	RP_FIRST = 0,
	RP_IMAGES = RP_FIRST,
	RP_INFOS,
	RP_LAST = RP_INFOS
};

class machine_static_info;

class menu_select_launch : public menu
{
public:

	virtual ~menu_select_launch() override;

protected:
	static inline constexpr std::size_t MAX_ICONS_RENDER = 128;
	static inline constexpr std::size_t MAX_VISIBLE_SEARCH = 200;

	// tab navigation
	enum class focused_menu
	{
		MAIN,
		LEFT,
		RIGHTTOP,
		RIGHTBOTTOM
	};

	struct texture_and_bitmap
	{
		template <typename T>
		texture_and_bitmap(T &&tex) : texture(std::forward<T>(tex)) { }
		texture_and_bitmap(texture_and_bitmap &&that) = default;
		texture_and_bitmap &operator=(texture_and_bitmap &&that) = default;

		texture_ptr     texture;
		bitmap_argb32   bitmap;
	};

	template <typename Key, typename Compare = std::less<Key> >
	using texture_lru = util::lru_cache_map<Key, texture_and_bitmap, Compare>;

	class system_flags
	{
	public:
		system_flags(ui_colors const &colors, machine_static_info const &info);
		system_flags(system_flags const &) = default;
		system_flags(system_flags &&) = default;
		system_flags &operator=(system_flags const &) = default;
		system_flags &operator=(system_flags &&) = default;

		::machine_flags::type machine_flags() const { return m_machine_flags; }
		device_t::flags_type emulation_flags() const { return m_emulation_flags; }
		device_t::feature_type unemulated_features() const { return m_unemulated_features; }
		device_t::feature_type imperfect_features() const { return m_imperfect_features; }
		bool has_keyboard() const { return m_has_keyboard; }
		bool has_analog() const { return m_has_analog; }
		rgb_t status_color() const { return m_status_color; }

	private:
		::machine_flags::type   m_machine_flags;
		device_t::flags_type    m_emulation_flags;
		device_t::feature_type  m_unemulated_features;
		device_t::feature_type  m_imperfect_features;
		bool                    m_has_keyboard;
		bool                    m_has_analog;
		rgb_t                   m_status_color;
	};

	class reselect_last
	{
	public:
		static std::string const &driver() { return s_driver; }
		static std::string const &software() { return s_software; }
		static std::string const &swlist() { return s_swlist; }

		static void reselect(bool value) { s_reselect = value; }
		static bool get() { return s_reselect; }
		static void reset();

		static void set_driver(std::string const &name);
		static void set_driver(game_driver const &driver) { set_driver(driver.name); }
		static void set_software(game_driver const &driver, ui_software_info const &swinfo);

	private:
		static std::string  s_driver, s_software, s_swlist;
		static bool         s_reselect;
	};

	menu_select_launch(mame_ui_manager &mui, render_target &target, bool is_swlist);

	focused_menu get_focus() const { return m_focus; }

	bool dismiss_error();
	void set_error(reset_options ropt, std::string &&message);

	system_flags const &get_system_flags(game_driver const &driver);

	void launch_system(game_driver const &driver) { launch_system(ui(), driver, nullptr, nullptr, nullptr); }
	void launch_system(game_driver const &driver, ui_software_info const &swinfo) { launch_system(ui(), driver, &swinfo, nullptr, nullptr); }
	void launch_system(game_driver const &driver, ui_software_info const &swinfo, std::string const &part) { launch_system(ui(), driver, &swinfo, &part, nullptr); }

	virtual void recompute_metrics(uint32_t width, uint32_t height, float aspect) override;
	// the custom rendering around the list: the header above it and the info under it while shown, each a box of its
	// padding with a border's gap to the panels
	void set_list_custom_rows()
	{
		// the info takes four rows, and with its gap to the panels three borders
		set_custom_rows(1.0F, 3.0F, show_bottom_panel() ? 4.0F : 0.0F, show_bottom_panel() ? 3.0F : 0.0F);
	}
	virtual void custom_render(uint32_t flags, void *selectedref, float top, float bottom, float origx1, float origy1, float origx2, float origy2) override;
	virtual menu_color_context color_context() const noexcept override { return menu_color_context::SELECTION; }
	virtual void menu_activated() override;
	virtual void menu_deactivated() override;

	// handlers
	virtual void inkey_export() = 0;
	void inkey_dats();

	template <typename Filter>
	void draw_left_panel(u32 flags, typename Filter::type current, std::map<typename Filter::type, typename Filter::ptr> const &filters);

	// icon helpers
	void check_for_icons(char const *listname);
	std::string make_icon_paths(char const *listname) const;
	bool scale_icon(bitmap_argb32 &&src, texture_and_bitmap &dst) const;

	// forcing refresh
	void set_switch_image() { m_switch_image = true; }

	template <typename T> bool select_bios(T const &driver, bool inlist);
	bool select_part(software_info const &info, ui_software_info const &ui_info);

	void *get_selection_ptr() const
	{
		void *const selected_ref(get_selection_ref());
		return (uintptr_t(selected_ref) > m_skip_main_items) ? selected_ref : m_prev_selected;
	}

	bool show_left_panel() const { return !(m_panels_status & HIDE_LEFT_PANEL); }
	bool show_right_panel() const { return !(m_panels_status & HIDE_RIGHT_PANEL); }
	bool show_bottom_panel() const { return !(m_panels_status & HIDE_BOTTOM_PANEL); }
	u8 right_panel() const { return m_right_panel; }
	u8 right_image() const { return m_image_view; }

	char const *right_panel_config_string() const;
	char const *right_image_config_string() const;
	void set_right_panel(u8 index);
	void set_right_image(u8 index);
	void set_right_panel(std::string_view value);
	void set_right_image(std::string_view value);

	// whether the software list tells of a software item in a text of its own, which is the first view of its
	// information
	static bool software_has_info(ui_software_info const &software) { return !software.infotext.empty(); }
	// the name the data plugin takes a software item by: the driver of a system, the short name and the list of the
	// rest
	static std::string info_set_name(ui_software_info const &software);
	// whether a plugin lists a view of information on a system or on a software item
	static bool has_info(std::string const &set);
	static std::string make_system_audit_fail_text(media_auditor const &auditor, media_auditor::summary summary);
	static std::string make_software_audit_fail_text(media_auditor const &auditor, media_auditor::summary summary);
	static constexpr bool audit_passed(media_auditor::summary summary)
	{
		return (media_auditor::CORRECT == summary) || (media_auditor::BEST_AVAILABLE == summary) || (media_auditor::NONE_NEEDED == summary);
	}

	int         m_available_items;
	int         m_skip_main_items;
	void        *m_prev_selected;
	int         m_total_lines;
	int         m_topline_datsview;
	int         m_filter_highlight;
	std::string m_search;

private:
	enum class pointer_action
	{
		NONE,
		MAIN_TRACK_LINE,
		MAIN_TRACK_GLYPH,
		MAIN_TRACK_RBUTTON,
		MAIN_DRAG,
		LEFT_TRACK_LINE,
		LEFT_DRAG,
		RIGHT_TRACK_TAB,
		RIGHT_TRACK_ARROW,
		RIGHT_SWITCH,
		RIGHT_DRAG,
		TOOLBAR_TRACK
	};

	// the buttons of the toolbar outside the main group, by the line the pointer is tracked on
	enum
	{
		TOOLBAR_BACKTRACK = -4,    // leaves the launcher
		TOOLBAR_LEFT_PANEL = -3,   // shows and hides the left panel
		TOOLBAR_BOTTOM_PANEL = -2, // shows and hides the info under the list
		TOOLBAR_RIGHT_PANEL = -1   // shows and hides the right panel
	};


	using s_parts = std::unordered_map<std::string, std::string>;
	using s_bios = std::vector<std::pair<std::string, int> >;

	class software_parts;
	class bios_selection;

	class cache
	{
	public:
		cache(running_machine &machine);
		~cache();

		bitmap_argb32 &snapx_bitmap() { return *m_snapx_bitmap; }
		render_texture *snapx_texture() { return m_snapx_texture.get(); }
	bool snapx_driver_is(game_driver const *value) const { return m_snapx_driver == value; }
	bool snapx_software_is(ui_software_info const *software) const { return m_snapx_software == software; }
	void set_snapx_driver(game_driver const *value) { m_snapx_driver = value; }
	void set_snapx_software(ui_software_info const *software) { m_snapx_software = software; }
	// whether the image of the selection is missing, so that the sign of a missing image is drawn in its place
	bool no_image() const { return m_no_image; }
	void set_no_image(bool value) { m_no_image = value; }

private:
	bitmap_ptr              m_snapx_bitmap;
	texture_ptr             m_snapx_texture;
	game_driver const       *m_snapx_driver;
	ui_software_info const  *m_snapx_software;
	bool                    m_no_image;
};

	// this is to satisfy the std::any requirement that objects be copyable
	class cache_wrapper : public cache
	{
	public:
		cache_wrapper(running_machine &machine) : cache(machine), m_machine(machine) { }
		cache_wrapper(cache_wrapper const &that) : cache(that.m_machine), m_machine(that.m_machine) { }
	private:
		running_machine         &m_machine;
	};

	using flags_cache = util::lru_cache_map<game_driver const *, system_flags>;

	// various helpers for common calculations
	bool left_at_top() const noexcept { return !m_left_visible_top; }
	bool left_at_bottom() const noexcept { return (m_left_visible_top + m_left_visible_lines) >= m_left_item_count; }

	// geometry of the panels: they keep the menu's border from the screen edges and from each other; a hidden panel
	// leaves its place to the list. sizes are shares of the height of the target
	float left_panel_left() const noexcept { return 2.0F * lr_border(); }
	float left_panel_right() const noexcept { return left_panel_left() + m_left_panel_width; }
	float right_panel_left() const noexcept { return right_panel_right() - m_right_panel_width; }
	float right_panel_right() const noexcept { return 1.0F - (2.0F * lr_border()); }
	float right_tab_width() const noexcept { return m_right_panel_width / float(RP_LAST - RP_FIRST + 1); }
	float right_arrows_top() const noexcept { return m_right_heading_top + (0.1F * line_height()); }
	float right_arrows_bottom() const noexcept { return m_right_heading_top + (0.9F * line_height()); }
	// the rule that ends the heading of the right panel, the padding of the box under the line of its text
	float right_heading_rule() const noexcept { return m_right_heading_top + line_height() + tb_border(); }
	float main_panel_left() const noexcept { return show_left_panel() ? (left_panel_right() + (tb_border() * x_aspect())) : left_panel_left(); }
	float main_panel_right() const noexcept { return show_right_panel() ? (right_panel_left() - (tb_border() * x_aspect())) : right_panel_right(); }
	// the signs of a row, each a square a line of text high: the star of the favourites in front of the text, the sign
	// of the information at the end of the row
	float glyph_width() const noexcept { return line_height() * x_aspect(); }
	float favorite_left() const noexcept { return m_primary_items_hbounds.first + gutter_width(); }
	float info_left() const noexcept { return m_primary_items_right - glyph_width(); }
	float row_text_right() const noexcept { return info_left() - (tb_border() * x_aspect()); }
	// the text of a row starts after its star and, where the rows have icons, after the icon of the item
	float row_text_left() const noexcept { return favorite_left() + glyph_width() + gutter_width(); }

	// the image of the selection is set where one was found for it, or where it is known to be missing and its sign is
	// shown
	bool snapx_valid() const { return m_cache.snapx_bitmap().valid(); }
	bool snapx_set() const { return snapx_valid() || m_cache.no_image(); }

	// shows or hides a panel; the focus goes back to the list if it was in the panel
	void toggle_left_panel();
	void toggle_right_panel();
	void toggle_bottom_panel();

	// the metrics of the panels are computed as they are next drawn, as they are when the target is resized
	void invalidate_layout();

	// draw left panel
	virtual void draw_left_panel(u32 flags) = 0;

	// draw infos
	void infos_render(u32 flags);
	void general_info(ui_system_info const *system, game_driver const &driver, std::string &buffer);

	// get selected software and/or driver
	virtual void get_selection(ui_software_info const *&software, ui_system_info const *&system) const = 0;

	// show configuration menu
	virtual void show_config_menu(int index) = 0;

	virtual bool accept_search() const { return true; }
	void select_prev()
	{
		if (!m_prev_selected)
		{
			if (m_available_items)
				set_selected_index(0);
		}
		else
		{
			for (int x = 0; x < item_count(); ++x)
			{
				if (item(x).ref() == m_prev_selected)
				{
					set_selected_index(x);
					break;
				}
			}
		}
	}
	void set_focus(focused_menu focus) { m_focus = focus; }
	void rotate_focus(int dir);
	std::pair<bool, bool> next_right_panel_view();
	std::pair<bool, bool> previous_right_panel_view();
	std::pair<bool, bool> next_image_view();
	std::pair<bool, bool> previous_image_view();
	std::pair<bool, bool> next_info_view();
	std::pair<bool, bool> previous_info_view();

	void layout_toolbar(float x1, float y1, float x2, float y2);
	// the button of the header a point is on, by the line the pointer tracks it on, where it is on one
	bool toolbar_button_at(float x, float y, int &line) const noexcept;
	void draw_toolbar(u32 flags);
	void draw_toolbar_icon(ui::icon which, float x0, float y0, rgb_t color);
	// the signs of a row as the item of the row makes them; while the pointer may act on them, a sign takes the colour
	// of selected text where the pointer is on it
	void draw_row_glyphs(int linenum, void *itemref, float text_y, rgb_t color, bool live);
	void draw_icon(int linenum, void *selectedref, float x1, float y1);
	virtual render_texture *get_icon_texture(int linenum, void *selectedref) = 0;

	// images render
	void arts_render(u32 flags);
	void arts_render_images(bitmap_argb32 &&bitmap);
	void draw_snapx();
	void draw_no_image();

	std::string get_arts_searchpath();

	// event handling
	virtual bool handle_events(u32 flags, event &ev) override;
	virtual bool handle_keys(u32 flags, int &iptkey) override;
	virtual pointer_result custom_pointer_updated(bool changed, ui_event const &uievt) override;
	virtual void scroll_list(mame_ui_manager::scrollbar const &bar, int top) override;

	// pointer handling helpers
	pointer_result handle_primary_down(bool changed, ui_event const &uievt);
	pointer_result handle_right_down(bool changed, ui_event const &uievt);
	pointer_result handle_middle_down(bool changed, ui_event const &uievt);
	pointer_result update_main_track_line(bool changed, ui_event const &uievt);
	pointer_result update_main_track_glyph(bool changed, ui_event const &uievt);
	pointer_result update_main_track_rbutton(bool changed, ui_event const &uievt);
	pointer_result update_main_drag(bool changed, ui_event const &uievt);
	pointer_result update_left_track_line(bool changed, ui_event const &uievt);
	pointer_result update_left_drag(bool changed, ui_event const &uievt);
	pointer_result update_right_track_tab(bool changed, ui_event const &uievt);
	pointer_result update_right_track_arrow(bool changed, ui_event const &uievt);
	pointer_result update_right_switch(bool changed, ui_event const &uievt);
	pointer_result update_right_drag(bool changed, ui_event const &uievt);
	pointer_result update_toolbar_track(bool changed, ui_event const &uievt);

	bool main_force_visible_selection();

	// draw game list
	virtual void draw(u32 flags) override;

	// draw right panel
	void draw_right_panel(u32 flags);
	void draw_right_box_tabs(u32 flags);
	void draw_right_box_heading(u32 flags, bool larrow, bool rarrow, std::string_view text);

	// the title of the header, and the name of the filter and what it filters by, where one is set
	virtual void make_topbox_text(std::string &title, std::string &filter) const = 0;
	virtual std::string make_software_description(ui_software_info const &software, ui_system_info const *system) const = 0;
	// whether the item of a row is a favourite and whether there is information on it; the second is asked only once an
	// item was found for it
	virtual bool item_is_favorite(void *itemref) const = 0;
	virtual bool item_has_info(void *itemref) = 0;

	// filter navigation
	virtual void filter_selected(int index) = 0;

	static void make_audit_fail_text(std::ostream &str, media_auditor const &auditor, media_auditor::summary summary);
	static void launch_system(mame_ui_manager &mui, game_driver const &driver, ui_software_info const *swinfo, std::string const *part, int const *bios);
	static bool select_part(mame_ui_manager &mui, render_target &target, software_info const &info, ui_software_info const &ui_info);
	static bool has_multiple_bios(ui_software_info const &swinfo, s_bios &biosname);
	static bool has_multiple_bios(game_driver const &driver, s_bios &biosname);

	bool        m_ui_error;
	std::string m_error_text;

	game_driver const           *m_info_driver;
	ui_software_info const      *m_info_software;
	int                         m_info_view;
	std::vector<std::string>    m_items_list;
	std::string                 m_info_buffer;
	std::optional<text_layout>  m_info_layout;
	// the scrollbars of the list, of the filters and of the info
	mame_ui_manager::scrollbar  m_main_scrollbar;
	mame_ui_manager::scrollbar  m_left_scrollbar;
	mame_ui_manager::scrollbar  m_info_scrollbar;

	int                         m_icon_width;
	int                         m_icon_height;
	// the text of the side panels takes the infos text size of the main text, its row as large a share of a row; where
	// the lines of a panel do not fill it, its rows are stretched into what they leave over
	float                       m_info_line_height;
	float                       m_info_row_height;
	float                       m_info_text_offset;
	float                       m_left_row_height;
	float                       m_left_text_offset;
	float                       m_right_row_height;
	float                       m_right_text_offset;

	cache                       &m_cache;
	bool                        m_is_swlist;
	focused_menu                m_focus;

	pointer_action              m_pointer_action;
	std::chrono::steady_clock::time_point m_scroll_repeat;
	std::pair<float, float>     m_base_pointer;
	std::pair<float, float>     m_last_pointer;
	int                         m_clicked_line;
	// the sign a press on a row of the list is tracked on: its star, or the sign of its information
	int                         m_clicked_glyph;
	focused_menu                m_wheel_target;
	int                         m_wheel_movement;

	std::pair<float, float>     m_primary_vbounds;
	float                       m_primary_items_top;
	std::pair<float, float>     m_primary_items_hbounds;
	// where the rows of the list end at the right, before the column of its scrollbar
	float                       m_primary_items_right;
	int                         m_primary_lines;
	// the boxes above and below the panels: the header, and the info while it is shown
	std::pair<float, float>     m_header_vbounds;
	std::pair<float, float>     m_footer_vbounds;
	// a quarter of what whole rows leave over of the height the list may take, for each of the four gaps: the two
	// margins of the screen and the two gaps to the header and the info
	float                       m_rows_leftover_quarter;

	float                       m_left_panel_width;
	std::pair<float, float>     m_left_items_hbounds;
	float                       m_left_items_top;
	int                         m_left_item_count;
	int                         m_left_visible_lines;
	int                         m_left_visible_top;

	float                       m_right_panel_width;
	float                       m_right_tabs_bottom;
	float                       m_right_heading_top;
	std::pair<float, float>     m_right_content_vbounds;
	std::pair<float, float>     m_right_content_hbounds;
	int                         m_right_visible_lines;  // right box lines

	// the buttons of the toolbar at the sides of the header: their icons are a line of text high with their top at
	// m_toolbar_icon_top, the whole height of the header is theirs for the pointer, and the text of the header goes
	// between the two groups
	std::pair<float, float>     m_toolbar_button_vbounds;
	std::pair<float, float>     m_toolbar_hbounds;
	float                       m_toolbar_icon_top;
	float                       m_toolbar_button_width;
	float                       m_toolbar_button_spacing;
	float                       m_toolbar_backtrack_left;
	float                       m_toolbar_main_left;
	float                       m_toolbar_main_right;
	float                       m_toolbar_panels_left;

	u8                          m_panels_status;
	u8                          m_right_panel;
	bool                        m_has_icons;
	bool                        m_switch_image;
	u8                          m_image_view;
	flags_cache                 m_flags;
};

} // namespace ui

#endif // MAME_FRONTEND_UI_SELMENU_H
