// license:BSD-3-Clause
// copyright-holders:Maurizio Petrarota
/***************************************************************************

    ui/custui.h

    Internal UI user interface.

***************************************************************************/

#ifndef MAME_FRONTEND_UI_CUSTUI_H
#define MAME_FRONTEND_UI_CUSTUI_H

#pragma once

#include "ui/menu.h"

#include <functional>
#include <string>
#include <vector>
#include <utility>


class ui_colors;

namespace ui {

//-------------------------------------------------
//  Custom UI menu
//-------------------------------------------------

class menu_custom_ui : public menu
{
public:
	menu_custom_ui(mame_ui_manager &mui, render_target &target, std::function<void ()> &&handler);

protected:
	virtual void menu_dismissed() override;

private:
	virtual void populate() override;
	virtual bool handle(event const *ev) override;

	void find_languages();
	void find_sysnames();

	std::function<void ()>      m_handler;
	std::vector<std::string>    m_languages;
	std::vector<std::string>    m_sysnames;
	std::size_t                 m_currlang;
	std::size_t                 m_currsysnames;
	u8                          m_currpanels;
};

//-------------------------------------------------
//  Font UI menu
//-------------------------------------------------

class menu_font_ui : public menu
{
public:
	menu_font_ui(mame_ui_manager &mui, render_target &target, std::function<void (bool)> &&handler);

protected:
	virtual void menu_dismissed() override;

private:
	virtual void populate() override;
	virtual bool handle(event const *ev) override;

	void list();
	// writes the sizes into the options, and has the UI take them at once
	void apply();
	// writes the font into the options, and has the UI load it at once
	void set_font();
	// the default value of a slider's option
	float default_value(char const *option);
	// the flags of the item of a slider: its arrows, and deemphasis where its value is the default
	uint32_t slider_flags(float value, float minimum, float maximum, char const *option);

	std::function<void (bool)> m_handler;
	std::vector<std::pair<std::string, std::string> > m_fonts;
	int const m_rows_min, m_rows_max;
	int m_rows;
	float const m_padding_min, m_padding_max;
	float m_padding;
	float const m_info_min, m_info_max;
	float m_info_size;
	bool m_changed;

	std::uint16_t m_actual;
#ifdef UI_WINDOWS
	bool m_bold, m_italic;
#endif

};

//-------------------------------------------------
//  Colors UI menu
//-------------------------------------------------

class menu_colors_ui : public menu
{
public:
	menu_colors_ui(mame_ui_manager &mui, render_target &target);

protected:
	virtual void recompute_metrics(uint32_t width, uint32_t height, float aspect) override;
	virtual void custom_render(uint32_t flags, void *selectedref, float top, float bottom, float origx1, float origy1, float origx2, float origy2) override;
	virtual void menu_dismissed() override;

private:
	enum
	{
		MUI_PALETTE = 1,

		MUI_TEXT_COLOR,
		MUI_TEXT_BG_COLOR,
		MUI_SELECTED_COLOR,
		MUI_SELECTED_BG_COLOR,
		MUI_SUBITEM_COLOR,
		MUI_CLONE_COLOR,
		MUI_BORDER_COLOR,
		MUI_BACKGROUND_COLOR,
		MUI_DIPSW_COLOR,
		MUI_UNAVAILABLE_COLOR,
		MUI_SLIDER_COLOR,
		MUI_GFXVIEWER_BG_COLOR,
		MUI_MOUSEOVER_COLOR,
		MUI_MOUSEOVER_BG_COLOR,
		MUI_MOUSEDOWN_COLOR,
		MUI_MOUSEDOWN_BG_COLOR,
		MUI_CONFIG_DEEMPHASIZED_COLOR,
		MUI_ACCENT_COLOR,
		MUI_STATUS_GOOD_COLOR,
		MUI_STATUS_WARNING_COLOR,
		MUI_STATUS_ERROR_COLOR,
		MUI_FOCUS_OUTLINE_COLOR,
		MUI_OVERLAY_COLOR,
		MUI_HINT_BG_COLOR,
		MUI_HINT_TEXT_COLOR,
		MUI_RESET,
		MUI_COLOR_COUNT
	};

	struct s_color_table
	{
		rgb_t       color;
		const char  *option;
	};

	virtual void populate() override;
	virtual bool handle(event const *ev) override;

	void set_palette(std::size_t index);
	void write_color_options();
	bool palette_colors_customized() const;
	void copy_effective(ui_colors const &colors, s_color_table *table) const;

	s_color_table m_color_table[MUI_COLOR_COUNT];
	std::size_t   m_palette;
};

//-------------------------------------------------
//  ARGB UI menu
//-------------------------------------------------

class menu_rgb_ui : public menu
{
public:
	menu_rgb_ui(mame_ui_manager &mui, render_target &target, rgb_t *color, std::string &&title);

protected:
	virtual void recompute_metrics(uint32_t width, uint32_t height, float aspect) override;
	virtual void custom_render(uint32_t flags, void *selectedref, float top, float bottom, float origx1, float origy1, float origx2, float origy2) override;
	virtual void menu_dismissed() override;
private:
	enum
	{
		RGB_ALPHA = 1,
		RGB_RED,
		RGB_GREEN,
		RGB_BLUE,
		PALETTE_CHOOSE
	};

	virtual void populate() override;
	virtual bool handle(event const *ev) override;

	bool inkey_special(const event *menu_event);

	rgb_t           *m_color;
	std::string     m_search;
	bool            m_key_active;
	int             m_lock_ref;
};

//-------------------------------------------------
//  Palette UI menu
//-------------------------------------------------

class menu_palette_sel : public menu
{
public:
	using palette_entry = std::pair<char const *, rgb_t>;

	menu_palette_sel(mame_ui_manager &mui, render_target &target, rgb_t &_color, std::vector<palette_entry> &&palette);

private:
	virtual void populate() override;
	virtual bool handle(event const *ev) override;

	rgb_t &m_original;
	std::vector<palette_entry> m_palette;
};

} // namespace ui

#endif // MAME_FRONTEND_UI_CUSTUI_H
