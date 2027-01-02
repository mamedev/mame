// license:BSD-3-Clause
// copyright-holders:Vas Crabb
/***************************************************************************

    ui/textbox.h

    Menu that displays a non-interactive text box

***************************************************************************/
#ifndef MAME_FRONTEND_UI_TEXTBOX_H
#define MAME_FRONTEND_UI_TEXTBOX_H

#include "ui/menu.h"
#include "ui/text.h"

#include <optional>
#include <string>
#include <tuple>
#include <utility>


namespace ui {

class menu_textbox : public menu
{
public:
	virtual ~menu_textbox() override;

protected:
	menu_textbox(mame_ui_manager &mui, render_target &target);

	void reset_layout();

	virtual void populate_text(std::optional<text_layout> &layout, float &width, int &lines) = 0;

	// the width of what the menu draws over its box, as the widest line of its heading or its row of
	// tabs: the box is at least as wide, between its gutters; none by default
	virtual float heading_width() const { return 0.0F; }

	// whether what the menu draws above the box is a row of tabs along its top: they draw its top
	// side, as the tab shown is open at the bottom
	virtual bool customtop_is_tabs() const { return false; }

	// whether the text is missing, in which case the box shows, in the place of the text, the sign of
	// what is missing: a picture, a line saying what is missing and one saying why there is none. the
	// box is as wide as the lines of the sign with a line of room at either side, and the place of the
	// text is as high as the sign with a line of room over and under it
	virtual bool missing_text(ui::icon &which, std::string &what, std::string &why) { return false; }

	virtual void recompute_metrics(uint32_t width, uint32_t height, float aspect) override;
	virtual pointer_result custom_pointer_updated(bool changed, ui_event const &uievt) override;
	virtual bool custom_mouse_scroll(int lines) override;
	virtual void scroll_list(mame_ui_manager::scrollbar const &bar, int top) override;

	virtual bool handle(event const *ev) override;

private:
	enum class pointer_action
	{
		NONE,
		SCROLL_DRAG,
		CHECK_EXIT
	};

	virtual void draw(uint32_t flags) override;

	std::optional<text_layout> m_layout;
	std::pair<float, float> m_line_bounds;
	std::pair<float, float> m_exit_bounds;
	float m_visible_top;
	float m_layout_width;
	float m_desired_width;
	int m_desired_lines;
	int m_window_lines;
	int m_top_line;
	mame_ui_manager::scrollbar m_scrollbar;

	pointer_action m_pointer_action;
	std::pair<float, float> m_base_pointer;
	std::pair<float, float> m_last_pointer;
	int m_scroll_base;
};


class menu_fixed_textbox : public menu_textbox
{
public:
	menu_fixed_textbox(
			mame_ui_manager &mui,
			render_target &target,
			std::string &&headig,
			std::string &&content);
	virtual ~menu_fixed_textbox() override;

protected:
	virtual void recompute_metrics(uint32_t width, uint32_t height, float aspect) override;
	virtual void custom_render(uint32_t flags, void *selectedref, float top, float bottom, float origx1, float origy1, float origx2, float origy2) override;
	virtual float heading_width() const override { return get_string_width(m_heading); }

	virtual void populate_text(std::optional<text_layout> &layout, float &width, int &lines) override;

private:
	virtual void populate() override;

	std::string const m_heading;
	std::string const m_content;
};

} // namespace ui

#endif // MAME_FRONTEND_UI_TEXTBOX_H
