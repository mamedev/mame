// license:BSD-3-Clause
// copyright-holders:Vas Crabb
/***************************************************************************

    ui/textbox.cpp

    Menu that displays a non-interactive text box

***************************************************************************/

#include "emu.h"
#include "textbox.h"

#include "ui/ui.h"

#include "uiinput.h"

#include <string_view>
#include <utility>


namespace ui {

namespace {

inline std::string_view split_column(std::string_view &line)
{
	auto const split = line.find('\t');
	if (std::string::npos == split)
	{
		return std::exchange(line, std::string_view());
	}
	else
	{
		std::string_view result = line.substr(0, split);
		line.remove_prefix(split + 1);
		return result;
	}
}


template <typename T, typename U, typename V>
void populate_three_column_layout(std::string_view text, T &&l, U &&c, V &&r)
{
	while (!text.empty())
	{
		// pop a line from the front
		auto const eol = text.find('\n');
		std::string_view line = (std::string_view::npos != eol)
				? text.substr(0, eol + 1)
				: text;
		text.remove_prefix(line.length());

		// left-justify up to the first tab
		std::string_view const lcol = split_column(line);
		if (!lcol.empty())
			l(lcol);

		// centre up to the second tab
		if (!line.empty())
		{
			std::string_view const ccol = split_column(line);
			if (!ccol.empty())
				c(ccol);
		}

		// right-justify the rest
		if (!line.empty())
			r(line);
	}
}

} // anonymous namespace



//-------------------------------------------------
//  menu_textbox - base text box menu class
//-------------------------------------------------

menu_textbox::menu_textbox(mame_ui_manager &mui, render_target &target)
	: menu(mui, target)
	, m_layout()
	, m_line_bounds(0.0F, 0.0F)
	, m_visible_top(0.0F)
	, m_layout_width(-1.0F)
	, m_desired_width(-1.0F)
	, m_desired_lines(-1)
	, m_window_lines(0)
	, m_top_line(0)
	, m_scrollbar(mui)
	, m_pointer_action(pointer_action::NONE)
	, m_base_pointer(0.0F, 0.0F)
	, m_last_pointer(0.0F, 0.0F)
	, m_scroll_base(0)
{
	add_scrollbar(m_scrollbar);
}


menu_textbox::~menu_textbox()
{
}


void menu_textbox::reset_layout()
{
	// force recompute and scroll to top
	m_layout.reset();
	m_top_line = 0;
	m_pointer_action = pointer_action::NONE;
}


void menu_textbox::recompute_metrics(uint32_t width, uint32_t height, float aspect)
{
	menu::recompute_metrics(width, height, aspect);

	m_layout.reset();
	m_pointer_action = pointer_action::NONE;
}


pointer_result menu_textbox::custom_pointer_updated(bool changed, ui_event const &uievt)
{
	// no pointer input if we don't have up-to-date content on-screen
	if (!m_layout || (ui_event::type::POINTER_ABORT == uievt.event_type))
	{
		m_pointer_action = pointer_action::NONE;
		return std::make_tuple(IPT_INVALID, false, false);
	}

	// if nothing's happening, check for clicks
	if (pointer_idle())
	{
		if ((uievt.pointer_pressed & 0x01) && !(uievt.pointer_buttons & ~u32(0x01)))
		{
			auto const [x, y] = pointer_location();
			if ((x >= m_line_bounds.first) && (x < m_line_bounds.second))
			{
				if (!scrollbar_clicked_first() && (2 == uievt.pointer_clicks) && pointer_in_rect(m_line_bounds.first, m_exit_bounds.first, m_line_bounds.second, m_exit_bounds.second))
				{
					// return to previous menu item
					// FIXME: this should really use the start point of the multi-click action
					m_pointer_action = pointer_action::CHECK_EXIT;
					return std::make_tuple(IPT_INVALID, true, false);
				}
				else if ((ui_event::pointer::TOUCH == uievt.pointer_type) && (y >= m_visible_top) && (y < (m_visible_top + (float(m_window_lines) * line_height()))))
				{
					m_pointer_action = pointer_action::SCROLL_DRAG;
					m_base_pointer = std::make_pair(x, y);
					m_last_pointer = m_base_pointer;
					m_scroll_base = m_top_line;
					return std::make_tuple(IPT_INVALID, true, false);
				}
			}
		}
		return std::make_tuple(IPT_INVALID, false, false);
	}

	// handle in-progress actions
	switch (m_pointer_action)
	{
	case pointer_action::NONE:
		break;

	case pointer_action::SCROLL_DRAG:
		{
			// scroll if it moved
			auto const newtop(drag_scroll(
					pointer_location().second, m_base_pointer.second, m_last_pointer.second, -line_height(),
					m_scroll_base, 0, int(m_layout->lines() - m_window_lines)));
			bool const scrolled(newtop != m_top_line);
			m_top_line = newtop;

			// catch the end of the gesture
			if ((uievt.pointer_released & 0x01) || (uievt.pointer_pressed & ~u32(0x01)))
				m_pointer_action = pointer_action::NONE;
			return std::make_tuple(IPT_INVALID, pointer_action::NONE != m_pointer_action, scrolled);
		}

	case pointer_action::CHECK_EXIT:
		if (uievt.pointer_released & 0x01)
			return std::make_tuple((2 == uievt.pointer_clicks) ? IPT_UI_SELECT : IPT_INVALID, false, false);
		else if (uievt.pointer_buttons & ~u32(0x01))
			return std::make_tuple(IPT_INVALID, false, false);
		return std::make_tuple(IPT_INVALID, true, false);
	}
	return std::make_tuple(IPT_INVALID, false, false);
}


bool menu_textbox::custom_mouse_scroll(int lines)
{
	m_top_line += lines;
	return true;
}


void menu_textbox::scroll_list(mame_ui_manager::scrollbar const &bar, int top)
{
	// the text shows from the given line on, as far as it goes
	m_top_line = top;
}


bool menu_textbox::handle(event const *ev)
{
	if (ev)
	{
		switch (ev->iptkey)
		{
		case IPT_UI_SELECT:
			stack_pop();
			return true;

		case IPT_UI_UP:
			--m_top_line;
			return true;

		case IPT_UI_DOWN:
			++m_top_line;
			return true;

		// a page leaves the last line of the previous one as the first of the next
		case IPT_UI_PAGE_UP:
			m_top_line -= std::max(m_window_lines - 1, 1);
			return true;

		case IPT_UI_PAGE_DOWN:
			m_top_line += std::max(m_window_lines - 1, 1);
			return true;

		case IPT_UI_HOME:
			m_top_line = 0;
			return true;

		case IPT_UI_END:
			m_top_line = m_layout->lines() - m_window_lines;
			return true;
		}
	}

	// a pointer held on the track of the scrollbar keeps paging towards where it is
	return repeat_scrollbar_click();
}


void menu_textbox::draw(uint32_t flags)
{
	// the box keeps the menu's padding from the edges of the target, as the panels of the selection menus
	float const visible_width = 1.0F - (4.0F * lr_border());
	float const visible_left = (1.0F - visible_width) * 0.5F;
	float const panel_tb_border = 2.0F * tb_border();
	// the separator and the item for closing get regular menu rows
	float const extra_height = 2.0F * row_height();

	// the text keeps clear of the column the scrollbar takes when it scrolls, and is laid out to the same width whether
	// it does or not, so that the box keeps its shape
	float const scroll_column(ui().scrollbar_column() * x_aspect());

	// determine effective positions
	float const maximum_width = visible_width - (2.0F * gutter_width()) - scroll_column;

	// the heading of the menu, if it has one, lies over the top of the box in a box of its own, as wide as the box
	std::optional<text_layout> heading_layout;
	if (heading())
	{
		heading_layout.emplace(create_layout((std::max)(maximum_width - (2.0F * gutter_width()), 0.0F), text_layout::text_justify::CENTER));
		heading_layout->add_text(*heading(), ui().colors().colored_text_color());
	}
	float const heading_height(heading_layout ? (heading_layout->actual_height() + (2.0F * tb_border())) : 0.0F);
	float const visible_extra_menu_height = get_customtop() + get_custombottom() + heading_height + extra_height;

	draw_background();

	// account for extra space at the top and bottom and the separator/item for closing
	// (leaving a margin for TVs that overscan)
	float visible_main_menu_height = 1.0F - (2.0F * (0.04F + panel_tb_border)) - visible_extra_menu_height;
	m_window_lines = int(std::trunc(visible_main_menu_height / line_height()));

	// where the text is missing, the sign of what is missing takes the place of the text
	ui::icon missing_icon(ui::icon::INFO);
	std::string missing_what, missing_why;
	bool const missing(missing_text(missing_icon, missing_what, missing_why));

	// lay out the text if necessary
	if (!m_layout || (m_layout_width != maximum_width))
	{
		m_desired_width = maximum_width;
		populate_text(m_layout, m_desired_width, m_desired_lines);
		m_layout_width = maximum_width;
	}
	if (missing)
	{
		// the picture of the sign is a third of the shorter side of its place
		float const lines_of_sign(float(missing_why.empty() ? 1 : 2));
		float const sign_and_room((1.5F * lines_of_sign * (gutter_width() + line_height())) + (3.0F * line_height()));
		m_window_lines = (std::min)(m_window_lines, int(std::ceil(sign_and_room / line_height())));
	}
	else
	{
		m_window_lines = (std::min)(m_desired_lines, m_window_lines);
	}
	visible_main_menu_height = float(m_window_lines) * line_height();
	bool const scrolls(m_desired_lines > m_window_lines);
	float const column(scrolls ? scroll_column : 0.0F);

	// compute top/left of inner menu area by centering, if the menu is at the bottom of the extra, adjust
	m_visible_top = ((1.0F - (visible_main_menu_height + visible_extra_menu_height)) * 0.5F) + get_customtop() + heading_height;

	// get width required to draw the sole menu item, measured as it is drawn
	menu_item const &pitem = item(0);
	std::string_view const itemtext = pitem.text();
	text_layout item_layout(create_layout(1.0F, text_layout::text_justify::CENTER, text_layout::word_wrapping::TRUNCATE));
	item_layout.add_text(itemtext);
	float const itemwidth = item_layout.actual_width();

	// the box takes its text between a gutter at either side and, where the text scrolls, the scrollbar next to the
	// right one
	float const sign_width(missing ? float((std::max)(get_string_width(missing_what), get_string_width(missing_why))) + line_height() : 0.0F);
	float const text_width = std::min(maximum_width, std::max({ itemwidth, sign_width, std::max(heading_width(), heading_layout ? heading_layout->actual_width() : 0.0F) + (2.0F * gutter_width()), m_layout ? m_layout->actual_width() : 0.0F }));
	float const draw_width = text_width + column + (2.0F * gutter_width());

	// compute text box size
	float const x1 = visible_left + ((visible_width - draw_width) * 0.5F);
	float const y1 = m_visible_top - panel_tb_border;
	float const x2 = x1 + draw_width;
	float const y2 = m_visible_top + visible_main_menu_height + panel_tb_border + extra_height;
	float const effective_left = x1 + gutter_width();
	float const items_right(x2 - column);
	m_line_bounds = std::make_pair(x1 + (0.5F * lr_border()), items_right - (0.5F * lr_border()));

	// the box, the heading lying on it and what the menu draws above it where that is a box lying on it make one pile,
	// which casts one shadow
	bool const piled(customtop_on_box());
	float const on_box((piled ? get_customtop() : 0.0F) + heading_height);
	ui().painter().shadow(container(), x1, y1 - on_box, x2, y2, ui().box_radius());
	if (heading_layout)
	{
		ui().draw_title_box(container(), x1, y1 - on_box, x2, y1 - (piled ? get_customtop() : 0.0F) + tb_border(), ui().colors().accent_color(), false, box_corners::TOP);
		heading_layout->emit(container(), (x1 + x2 - heading_layout->width()) * 0.5F, y1 - on_box + tb_border());
	}
	// where tabs run along the top of the box, its top side is theirs to draw
	box_corners const corners((piled || heading_layout) ? box_corners::BOTTOM : box_corners::ALL);
	uint8_t const closed(uint8_t(box_sides::ALL) & ~uint8_t(box_sides::TOP));
	box_sides const sides(customtop_is_tabs() ? box_sides(closed) : box_sides::ALL);
	ui().draw_outlined_box(
			container(), x1, y1, x2, y2, ui().colors().background_color(), false, corners, sides);

	int const desired_lines = m_layout->lines();
	int const drawn_lines = (std::min)(desired_lines, m_window_lines);
	m_top_line = (std::max)(0, m_top_line);
	if ((m_top_line + drawn_lines) >= desired_lines)
		m_top_line = desired_lines - drawn_lines;

	// the scrollbar takes the column at the right of the text, and keeps to the right of it, next to the edge of the
	// box
	m_scrollbar.layout(
			items_right, m_visible_top, items_right + column - lr_border(), m_visible_top + (float(m_window_lines) * line_height()),
			desired_lines, m_window_lines, m_top_line);
	m_scrollbar.draw(container(), scrollbar_active(m_scrollbar));

	// where the text is missing, the sign of it stands in the middle of the place of the text
	if (missing)
		draw_missing_content(x1, m_visible_top, x2, m_visible_top + (float(m_window_lines) * line_height()), missing_icon, missing_what, missing_why);

	// draw visible lines
	m_layout->emit(container(), m_top_line, drawn_lines, effective_left, m_visible_top);

	// add visual separator before the "return to previous menu" item, kept faint
	// so it doesn't compete with the selection ring
	float const text_bottom = m_visible_top + float(m_window_lines) * line_height();
	rgb_t separator(ui().colors().text_color());
	separator.set_a(0x40);
	container().add_line(
			x1, text_bottom + (0.5F * row_height()),
			x2, text_bottom + (0.5F * row_height()),
			line_width(), separator, PRIMFLAG_BLENDMODE(BLENDMODE_ALPHA));

	float const line_y0 = text_bottom + row_height();
	float const line_y1 = line_y0 + row_height();
	m_exit_bounds = std::make_pair(line_y0, line_y1);

	float const pill_left(m_line_bounds.first + (0.5F * lr_border()));
	float const pill_right(m_line_bounds.second - (0.5F * lr_border()));
	rgb_t pillcolor(ui().colors().selected_bg_color());
	highlight(pill_left, line_y0, pill_right, line_y1, pillcolor.set_a(0xff));
	focus_ring(pill_left, line_y0, pill_right, line_y1);

	// the text of the item at least as wide as the box was sized to for it: narrower by a rounding, it would be cut
	ui().draw_text_full(
			target(), itemtext,
			effective_left, line_y0 + text_offset(), std::max(text_width, items_right - x1 - (2.0F * gutter_width())),
			text_layout::text_justify::CENTER, text_layout::word_wrapping::TRUNCATE,
			mame_ui_manager::NORMAL,
			ui().colors().selected_color(), ui().colors().selected_bg_color(),
			nullptr, nullptr,
			line_height());

	// if there is something special to add, do it by calling the virtual method
	custom_render(flags, get_selection_ref(), get_customtop(), get_custombottom(), x1, y1, x2, y2);
}


//-------------------------------------------------
//  menu_fixed_textbox - text box with three-
//  column content supplied at construction
//-------------------------------------------------

menu_fixed_textbox::menu_fixed_textbox(
		mame_ui_manager &mui,
		render_target &target,
		std::string &&heading,
		std::string &&content)
	: menu_textbox(mui, target)
	, m_heading(std::move(heading))
	, m_content(std::move(content))
{
}


menu_fixed_textbox::~menu_fixed_textbox()
{
}


void menu_fixed_textbox::recompute_metrics(uint32_t width, uint32_t height, float aspect)
{
	menu_textbox::recompute_metrics(width, height, aspect);

	set_custom_space(1.0F, 2.0F, 0.0F, 0.0F, true);
}


void menu_fixed_textbox::custom_render(uint32_t flags, void *selectedref, float top, float bottom, float origx1, float origy1, float origx2, float origy2)
{
	std::string_view const toptext[] = { m_heading };
	draw_text_box(
			std::begin(toptext), std::end(toptext),
			origx1, origx2, origy1 - top, origy1 + tb_border(),
			text_layout::text_justify::CENTER, text_layout::word_wrapping::NEVER, false,
			ui().colors().colored_text_color(), ui().colors().accent_color(), box_corners::TOP);
}


void menu_fixed_textbox::populate_text(
		std::optional<text_layout> &layout,
		float &width,
		int &lines)
{
	// ugly - use temporary layouts to compute required width
	{
		text_layout l(create_layout(width));
		text_layout c(create_layout(width));
		text_layout r(create_layout(width));
		populate_three_column_layout(
				m_content,
				[&l] (std::string_view s)
				{
					l.add_text(s, text_layout::text_justify::LEFT);
					if (s.back() != '\n')
						l.add_text("\n", text_layout::text_justify::LEFT);
				},
				[&c] (std::string_view s) {
					c.add_text(s, text_layout::text_justify::LEFT);
					if (s.back() != '\n')
						c.add_text("\n", text_layout::text_justify::LEFT);
				},
				[&r] (std::string_view s) {
					r.add_text(s, text_layout::text_justify::LEFT);
					if (s.back() != '\n')
						r.add_text("\n", text_layout::text_justify::LEFT);
				});
		width = (std::min)(l.actual_width() + c.actual_width() + r.actual_width(), width);
	}

	// now do it for real
	layout.emplace(create_layout(width));
	rgb_t const color = ui().colors().text_color();
	populate_three_column_layout(
			m_content,
			[&layout, color] (std::string_view s) { layout->add_text(s, text_layout::text_justify::LEFT, color); },
			[&layout, color] (std::string_view s) { layout->add_text(s, text_layout::text_justify::CENTER, color); },
			[&layout, color] (std::string_view s) { layout->add_text(s, text_layout::text_justify::RIGHT, color); });
	lines = layout->lines();
}


void menu_fixed_textbox::populate()
{
}

} // namespace ui
