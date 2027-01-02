// license:BSD-3-Clause
// copyright-holders:Maurizio Petrarota, Vas Crabb
/*********************************************************************

    ui/datmenu.cpp

    Internal UI user interface.

*********************************************************************/

#include "emu.h"
#include "ui/datmenu.h"

#include "ui/systemlist.h"
#include "ui/ui.h"

#include "luaengine.h"
#include "mame.h"

#include "drivenum.h"
#include "rendfont.h"
#include "softlist.h"
#include "uiinput.h"

#include <cmath>
#include <limits>
#include <string_view>


namespace ui {

//-------------------------------------------------
//  construct for currently running or specified
//  system
//-------------------------------------------------

menu_dats_view::menu_dats_view(mame_ui_manager &mui, render_target &target, const ui_system_info *system)
	: menu_textbox(mui, target)
	, m_system(!system ? &system_list::instance().systems()[driver_list::find(mui.machine().system().name)] : system)
	, m_swinfo(nullptr)
	, m_issoft(false)
	, m_current_tab(0)
	, m_clicked_tab(-1)
{
	set_process_flags(PROCESS_LR_ALWAYS | PROCESS_CUSTOM_NAV);
	for (device_image_interface& image : image_interface_enumerator(mui.machine().root_device()))
	{
		if (image.loaded_through_softlist())
		{
			m_list = image.software_list_name();
			m_short = image.software_entry()->shortname();
			m_long = image.software_entry()->longname();
			m_parent = image.software_entry()->parentname();
			break;
		}
	}

	std::vector<std::string> lua_list;
	if (mame_machine_manager::instance()->lua()->call_plugin("data_list", system ? system->driver->name : "", lua_list))
	{
		int count = 0;
		m_items_list.reserve(lua_list.size());
		for (std::string& item : lua_list)
		{
			std::string version;
			mame_machine_manager::instance()->lua()->call_plugin("data_version", count, version);
			m_items_list.emplace_back(std::move(item), count, std::move(version));
			count++;
		}
	}
}

//-------------------------------------------------
//  ctor
//-------------------------------------------------

menu_dats_view::menu_dats_view(mame_ui_manager &mui, render_target &target, const ui_software_info &swinfo)
	: menu_textbox(mui, target)
	, m_system(nullptr)
	, m_swinfo(&swinfo)
	, m_issoft(true)
	, m_current_tab(0)
	, m_list(swinfo.listname)
	, m_short(swinfo.shortname)
	, m_long(swinfo.longname)
	, m_parent(swinfo.parentname)
	, m_clicked_tab(-1)
{
	set_process_flags(PROCESS_LR_ALWAYS | PROCESS_CUSTOM_NAV);

	std::vector<std::string> lua_list;
	bool const retrieved(mame_machine_manager::instance()->lua()->call_plugin("data_list", std::string(m_short).append(1, ',').append(m_list).c_str(), lua_list));

	if (!swinfo.infotext.empty() || retrieved)
		m_items_list.reserve((!swinfo.infotext.empty() ? 1 : 0) + (retrieved ? lua_list.size() : 0));

	if (!swinfo.infotext.empty())
		m_items_list.emplace_back(_("Software List Info"), -1, "");

	if (retrieved)
	{
		int count = 0;
		for (std::string &item : lua_list)
		{
			std::string version;
			mame_machine_manager::instance()->lua()->call_plugin("data_version", count, version);
			m_items_list.emplace_back(std::move(item), count, std::move(version));
			count++;
		}
	}
}

//-------------------------------------------------
//  dtor
//-------------------------------------------------

menu_dats_view::~menu_dats_view()
{
}

//-------------------------------------------------
//  add text to layout
//-------------------------------------------------

void menu_dats_view::add_info_text(text_layout &layout, std::string_view text, rgb_t color, float size)
{
	char justify = 'l'; // left justify by default
	if ((text.length() > 3) && (text[0] == '#') && (text[1] == 'j'))
	{
		auto const eol = text.find('\n');
		if ((std::string_view::npos != eol) && (2 < eol))
		{
			justify = text[2];
			text.remove_prefix(eol + 1);
		}
	}

	if ('2' == justify)
	{
		while (!text.empty())
		{
			// pop a line from the front
			auto const eol = text.find('\n');
			std::string_view const line = (std::string_view::npos != eol)
					? text.substr(0, eol + 1)
					: text;
			text.remove_prefix(line.length());

			// the line ends a row, and the rows are drawn one under the other, each in a line of its own; a row too
			// wide for the layout goes on in a second line, followed by an empty one, so that the rows stay apart
			size_t const lines(layout.lines());
			bool const next_empty(text.starts_with('\n'));

			// split on the first tab
			auto const split = line.find('\t');
			if (std::string_view::npos != split)
			{
				layout.add_text(line.substr(0, split), text_layout::text_justify::LEFT, color, rgb_t::transparent(), size);
				layout.add_text(" ", text_layout::text_justify::LEFT, color, rgb_t::transparent(), size);
				layout.add_text(line.substr(split + 1), text_layout::text_justify::RIGHT, color, rgb_t::transparent(), size);
			}
			else
			{
				layout.add_text(line, text_layout::text_justify::LEFT, color, rgb_t::transparent(), size);
			}

			// the last row of the text may be left open, which is closed to be counted
			if (line.back() != '\n')
				layout.add_text("\n", text_layout::text_justify::LEFT, color, rgb_t::transparent(), size);

			if ((lines + 2) <= layout.lines() && !next_empty)
				layout.add_text("\n", text_layout::text_justify::LEFT, color, rgb_t::transparent(), size);
		}
	}
	else
	{
		// use the same alignment for all the text
		auto const j =
				('c' == justify) ? text_layout::text_justify::CENTER :
				('r' == justify) ? text_layout::text_justify::RIGHT :
				text_layout::text_justify::LEFT;
		layout.add_text(text, j, color, rgb_t::transparent(), size);
	}

}

//-------------------------------------------------
//  handle
//-------------------------------------------------

bool menu_dats_view::handle(event const *ev)
{
	if (ev)
	{
		// don't bother with parent event handling if we need to redraw anyway
		switch (ev->iptkey)
		{
		case IPT_UI_LEFT:
			if (m_current_tab > 0)
			{
				m_current_tab--;
				m_clicked_tab = -1;
				reset_layout();
				return true;
			}
			break;

		case IPT_UI_RIGHT:
			if ((m_current_tab + 1) < m_items_list.size())
			{
				m_current_tab++;
				m_clicked_tab = -1;
				reset_layout();
				return true;
			}
			break;
		}
	}

	return menu_textbox::handle(ev);
}

//-------------------------------------------------
//  populate
//-------------------------------------------------

void menu_dats_view::populate()
{
}

//-------------------------------------------------
//  recompute metrics
//-------------------------------------------------

void menu_dats_view::recompute_metrics(uint32_t width, uint32_t height, float aspect)
{
	menu_textbox::recompute_metrics(width, height, aspect);

	m_clicked_tab = -1;

	// the title lies on the tabs, which are the top of the box of the text: the pile takes a line with its padding
	// for each; under the box, the hint of the revision
	bool const tabs(!m_items_list.empty());
	set_custom_space(tabs ? 2.0F : 1.0F, tabs ? 4.0F : 2.0F, tabs ? 1.0F : 0.0F, tabs ? HINT_BOX_BORDERS : 0.0F, true);
}

//-------------------------------------------------
//  heading width
//-------------------------------------------------

float menu_dats_view::heading_width() const
{
	// the box is as wide as its title, or as its tabs with a gutter at either side of the label of each
	float const title(get_string_width(m_issoft ? m_swinfo->longname : m_system->description));
	float tabs(float(m_items_list.size()) * (2.0F * gutter_width()));
	for (auto const &item : m_items_list)
		tabs += get_string_width(item.label);
	return (std::max)(title, tabs);
}


//-------------------------------------------------
//  perform our special rendering
//-------------------------------------------------

void menu_dats_view::custom_render(uint32_t flags, void *selectedref, float top, float bottom, float origx1, float origy1, float origx2, float origy2)
{
	std::string_view const driver(m_issoft ? m_swinfo->longname : m_system->description);

	// the title lies on the tabs, which are the top of the box of the text; each is open on the side where the next
	// lies on it, that the line between two of them is one pixel
	float const tab_top(origy1 - (m_items_list.empty() ? 0.0F : (line_height() + (2.0F * tb_border()))));
	float const title_top(tab_top - title_height());
	uint8_t const open_below(uint8_t(box_sides::TOP) | uint8_t(box_sides::LEFT) | uint8_t(box_sides::RIGHT));
	ui().draw_title_box(
			container(), origx1, title_top, origx2, tab_top,
			ui().colors().accent_color(), false, box_corners::TOP, box_sides(open_below));
	ui().draw_text_full(
			target(),
			driver,
			origx1 + gutter_width(), title_top + tb_border(), (origx2 - origx1) - (2.0F * gutter_width()),
			text_layout::text_justify::CENTER, text_layout::word_wrapping::TRUNCATE,
			mame_ui_manager::NORMAL, ui().colors().colored_text_color(), rgb_t::transparent(),
			nullptr, nullptr,
			line_height());

	if (m_items_list.empty())
		return;

	// the row of the tabs is filled as the box and outlined as its top; the tabs share the width of the box, and
	// their labels take the largest size at which each fits its tab
	ui().painter().fill(
			container(), origx1, tab_top, origx2, origy1, 0.0F, ui().colors().background_color(), box_corners::NONE);
	float const tabwidth((origx2 - origx1) / float(m_items_list.size()));
	float text_size(1.0F);
	for (auto const &item : m_items_list)
		text_size = (std::min)(text_size, tabwidth / (get_string_width(item.label) + 0.01F));

	m_tab_line = std::make_pair(tab_top, origy1);
	for (int i = 0; m_items_list.size() > i; ++i)
	{
		auto &elem(m_items_list[i]);
		elem.bounds = std::make_pair(origx1 + (float(i) * tabwidth), origx1 + (float(i + 1) * tabwidth));

		// the tab shown is in the colour of the text with no line under it, as the tabs of the launcher are without the
		// focus; the others are dimmed
		rgb_t fgcolor(ui().colors().text_color());
		rgb_t bgcolor(ui().colors().text_bg_color());
		if (i != m_current_tab)
		{
			fgcolor = ui().colors().clone_color();
			bool const hovered(pointer_in_rect(elem.bounds.first, tab_top, elem.bounds.second, origy1));
			if ((i == m_clicked_tab) && hovered)
			{
				// draw selected highlight for tracked item
				fgcolor = ui().colors().selected_color();
				bgcolor = ui().colors().selected_bg_color();
				highlight(elem.bounds.first, tab_top, elem.bounds.second, origy1, bgcolor, box_corners::NONE);
			}
			else if ((i == m_clicked_tab) || (hovered && pointer_idle()))
			{
				// draw hover highlight when hovered over or dragged off
				fgcolor = ui().colors().mouseover_color();
				bgcolor = ui().colors().mouseover_bg_color();
				highlight(elem.bounds.first, tab_top, elem.bounds.second, origy1, bgcolor, box_corners::NONE);
			}
		}

		ui().draw_text_full(
				target(),
				elem.label,
				elem.bounds.first, tab_top + tb_border() + (0.5F * (line_height() - (line_height() * text_size))),
				tabwidth,
				text_layout::text_justify::CENTER, text_layout::word_wrapping::NEVER,
				mame_ui_manager::NORMAL, fgcolor, bgcolor,
				nullptr, nullptr,
				line_height() * text_size);
	}

	// the outline comes last, as a side of the tab shown lies over the fill of the tab next to it
	ui().painter().tabs(
			container(), origx1, origx2, tab_top, origy1, int(m_items_list.size()), m_current_tab, 0.0F, ui().rule_color());

	// the revision of what is shown, in a hint under the box
	std::string const revision(util::string_format(_("Revision: %1$s"), m_items_list[m_current_tab].revision));
	std::string_view const text[] = { revision };
	draw_hint_box(
			std::begin(text), std::end(text), origx1, origx2, origy2, bottom, text_layout::word_wrapping::TRUNCATE);
}

//-------------------------------------------------
//  custom pointer handling
//-------------------------------------------------

pointer_result menu_dats_view::custom_pointer_updated(bool changed, ui_event const &uievt)
{
	if (0 <= m_clicked_tab)
	{
		if ((ui_event::type::POINTER_ABORT != uievt.event_type) && uievt.pointer_released & 0x01)
		{
			// primary button released - take action if still on the tab
			bool const hit(pointer_in_rect(
						m_items_list[m_clicked_tab].bounds.first, m_tab_line.first,
						m_items_list[m_clicked_tab].bounds.second, m_tab_line.second));
			if (hit && (m_current_tab != m_clicked_tab))
			{
				m_current_tab = m_clicked_tab;
				reset_layout();
			}
			m_clicked_tab = -1;
			return std::make_tuple(hit ? IPT_CUSTOM : IPT_INVALID, false, true);
		}
		else if ((ui_event::type::POINTER_ABORT == uievt.event_type) || (uievt.pointer_buttons & ~u32(0x01)))
		{
			// treat pressing another button as cancellation
			m_clicked_tab = -1;
			return std::make_tuple(IPT_INVALID, false, true);
		}
		return std::make_tuple(IPT_INVALID, true, false);
	}
	else if (pointer_idle() && (uievt.pointer_pressed & 0x01) && !(uievt.pointer_buttons & ~u32(0x01)))
	{
		// primary click - see if it's over a tab
		auto const [x, y] = pointer_location();
		if ((y >= m_tab_line.first) && (y < m_tab_line.second))
		{
			for (int i = 0; m_items_list.size() > i; ++i)
			{
				if ((x >= m_items_list[i].bounds.first) && (x < m_items_list[i].bounds.second))
				{
					m_clicked_tab = i;
					return std::make_tuple(IPT_INVALID, true, true);
				}
			}
		}
	}

	// let the base class have a look
	return menu_textbox::custom_pointer_updated(changed, uievt);
}

//-------------------------------------------------
//  populate selected DAT text
//-------------------------------------------------

void menu_dats_view::populate_text(std::optional<text_layout> &layout, float &width, int &lines)
{
	if (!layout || (layout->width() != width))
	{
		std::string buffer;
		if (!m_items_list.empty())
		{
			if (0 > m_items_list[m_current_tab].option)
				buffer = m_swinfo->infotext;
			else
				mame_machine_manager::instance()->lua()->call_plugin("data", m_items_list[m_current_tab].option, buffer);
		}
		layout.emplace(create_layout(width));
		add_info_text(*layout, buffer, ui().colors().text_color());
		lines = layout->lines();
	}
}


//-------------------------------------------------
//  missing_text - whether no view of information is listed for the system or the software
//-------------------------------------------------

bool menu_dats_view::missing_text(ui::icon &which, std::string &what, std::string &why)
{
	if (!m_items_list.empty())
		return false;
	which = ui::icon::INFO;
	what = _("No information available");
	why = _("No history or info file has an entry for it.");
	return true;
}

} // namespace ui
