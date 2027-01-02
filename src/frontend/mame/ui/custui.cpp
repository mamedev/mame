// license:BSD-3-Clause
// copyright-holders:Maurizio Petrarota
/*********************************************************************

    ui/custui.cpp

    Internal UI user interface.

*********************************************************************/

#include "emu.h"
#include "ui/custui.h"

#include "ui/selector.h"
#include "ui/ui.h"
#include "ui/utils.h"

#include "drivenum.h"
#include "emuopts.h"
#include "fileio.h"
#include "uiinput.h"

#include "corestr.h"
#include "osdepend.h"
#include "path.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <locale>
#include <sstream>
#include <utility>


namespace ui {

namespace {

enum
{
	LANGUAGE_MENU = 1,
	SYSNAMES_MENU,
	FONT_MENU,
	COLORS_MENU,
	HIDE_MENU,

	INFOS_SIZE = 1,
	ROWS,
	PADDING,
	MUI_FNT,
	MUI_BOLD,
	MUI_ITALIC
};

// what is hidden in the selection menus, by the value of the option
const char *const HIDE_STATUS[] = {
		N_("Show All"),
		N_("Hide Filters"),
		N_("Hide Info/Image"),
		N_("Hide Filters and Info/Image"),
		N_("Hide System Info"),
		N_("Hide Filters and System Info"),
		N_("Hide Info/Image and System Info"),
		N_("Hide All") };

std::size_t palette_count()
{
	return ui_colors::predefined_palettes().size();
}

char const *palette_name(std::size_t index)
{
	return ui_colors::predefined_palettes()[index].name;
}

char const *palette_value(std::size_t index)
{
	return ui_colors::predefined_palettes()[index].id;
}

std::size_t palette_index(char const *palette)
{
	auto const &palettes(ui_colors::predefined_palettes());
	for (std::size_t index = 0; palettes.size() > index; index++)
		if (!strcmp(palette, palettes[index].id))
			return index;
	return 0; // the palette the options are asked for is one of the predefined ones; Classic is the first
}

std::vector<std::pair<char const *, rgb_t>> palette_tokens(ui_colors const &colors)
{
	std::vector<std::pair<char const *, rgb_t>> result;
	result.reserve(colors.palette_colors().size());
	for (ui_colors::palette_color const &color : colors.palette_colors())
		result.emplace_back(color.name, color.value);
	return result;
}

template <typename T, typename U>
T parse_number(U &&s)
{
	T result(T(0));
	std::istringstream ss(std::forward<U>(s));
	ss.imbue(std::locale::classic());
	ss >> result;
	return result;
}

} // anonymous namespace


//-------------------------------------------------
//  ctor
//-------------------------------------------------

menu_custom_ui::menu_custom_ui(mame_ui_manager &mui, render_target &target, std::function<void ()> &&handler)
	: menu(mui, target)
	, m_handler(std::move(handler))
	, m_currlang(0)
	, m_currsysnames(0)
	, m_currpanels(ui().options().hide_panels())
{
	set_process_flags(PROCESS_LR_REPEAT);
	set_heading(_("Customize UI"));

	find_languages();
	find_sysnames();
}

//-------------------------------------------------
//  menu dismissed
//-------------------------------------------------

void menu_custom_ui::menu_dismissed()
{
	ui().options().set_value(OPTION_HIDE_PANELS, m_currpanels, OPTION_PRIORITY_CMDLINE);

	machine().options().set_value(OPTION_LANGUAGE, m_currlang ? m_languages[m_currlang] : "", OPTION_PRIORITY_CMDLINE);
	load_translation(machine().options());

	ui().options().set_value(OPTION_SYSTEM_NAMES, m_currsysnames ? m_sysnames[m_currsysnames] : "", OPTION_PRIORITY_CMDLINE);

	ui_globals::reset = true;

	if (m_handler)
		m_handler();
}

//-------------------------------------------------
//  handle
//-------------------------------------------------

bool menu_custom_ui::handle(event const *ev)
{
	if (!ev || !ev->itemref)
		return false;

	switch ((uintptr_t)ev->itemref)
	{
	case FONT_MENU:
		if (ev->iptkey == IPT_UI_SELECT)
			menu::stack_push<menu_font_ui>(ui(), target(), nullptr);
		break;
	case COLORS_MENU:
		if (ev->iptkey == IPT_UI_SELECT)
			menu::stack_push<menu_colors_ui>(ui(), target());
		break;
	case LANGUAGE_MENU:
		if ((ev->iptkey == IPT_UI_LEFT) || (ev->iptkey == IPT_UI_RIGHT) || (ev->iptkey == IPT_UI_CLEAR))
		{
			if (ev->iptkey == IPT_UI_LEFT)
				--m_currlang;
			else if (ev->iptkey == IPT_UI_RIGHT)
				++m_currlang;
			else
				m_currlang = 0;
			ev->item->set_subtext(m_languages[m_currlang]);
			ev->item->set_flags(get_arrow_flags<std::size_t>(0, m_languages.size() - 1, m_currlang));
			return true;
		}
		else if (ev->iptkey == IPT_UI_SELECT)
		{
			// copying list of language names - expensive
			menu::stack_push<menu_selector>(
					ui(), target(), _("UI Language"), std::vector<std::string>(m_languages), m_currlang,
					[this, item = ev->item] (int selection)
					{
						m_currlang = selection;
						item->set_subtext(m_languages[selection]);
						item->set_flags(get_arrow_flags<std::size_t>(0, m_languages.size() - 1, selection));
					});
		}
		break;
	case SYSNAMES_MENU:
		if ((ev->iptkey == IPT_UI_LEFT) || (ev->iptkey == IPT_UI_RIGHT) || (ev->iptkey == IPT_UI_CLEAR))
		{
			if (ev->iptkey == IPT_UI_LEFT)
				--m_currsysnames;
			else if (ev->iptkey == IPT_UI_RIGHT)
				++m_currsysnames;
			else
				m_currsysnames = 0;
			ev->item->set_subtext(m_sysnames[m_currsysnames]);
			ev->item->set_flags(get_arrow_flags<std::size_t>(0, m_sysnames.size() - 1, m_currsysnames));
			return true;
		}
		else if (ev->iptkey == IPT_UI_SELECT)
		{
			// copying list of file names - expensive
			menu::stack_push<menu_selector>(
					ui(), target(), _("System Names"), std::vector<std::string>(m_sysnames), m_currsysnames,
					[this, item = ev->item] (int selection)
					{
						m_currsysnames = selection;
						item->set_subtext(m_sysnames[selection]);
						item->set_flags(get_arrow_flags<std::size_t>(0, m_sysnames.size() - 1, selection));
					});
		}
		break;
	case HIDE_MENU:
		if ((ev->iptkey == IPT_UI_LEFT) || (ev->iptkey == IPT_UI_RIGHT) || (ev->iptkey == IPT_UI_CLEAR))
		{
			if (ev->iptkey == IPT_UI_LEFT)
				--m_currpanels;
			else if (ev->iptkey == IPT_UI_RIGHT)
				++m_currpanels;
			else
				m_currpanels = 0;
			ev->item->set_subtext(_(HIDE_STATUS[m_currpanels]));
			ev->item->set_flags(get_arrow_flags<uint16_t>(0, std::size(HIDE_STATUS) - 1, m_currpanels));
			return true;
		}
		else if (ev->iptkey == IPT_UI_SELECT)
		{
			std::vector<std::string> s_sel(std::size(HIDE_STATUS));
			std::transform(std::begin(HIDE_STATUS), std::end(HIDE_STATUS), s_sel.begin(), [](auto &s) { return _(s); });
			menu::stack_push<menu_selector>(
					ui(), target(), _("Hidden Panels"), std::move(s_sel), m_currpanels,
					[this, item = ev->item] (int selection)
					{
						m_currpanels = selection;
						item->set_subtext(_(HIDE_STATUS[selection]));
						item->set_flags(get_arrow_flags<uint16_t>(0, std::size(HIDE_STATUS) - 1, selection));
					});
		}
		break;
	}

	return false;
}

//-------------------------------------------------
//  populate
//-------------------------------------------------

void menu_custom_ui::populate()
{
	uint32_t arrow_flags;
	item_append(_("Fonts"), 0, (void *)(uintptr_t)FONT_MENU);
	item_append(_("Colors"), 0, (void *)(uintptr_t)COLORS_MENU);

	arrow_flags = get_arrow_flags<std::size_t>(0, m_languages.size() - 1, m_currlang);
	item_append(_("Language"), m_languages[m_currlang], arrow_flags, (void *)(uintptr_t)LANGUAGE_MENU);

	arrow_flags = get_arrow_flags<std::size_t>(0, m_sysnames.size() - 1, m_currsysnames);
	item_append(_("System Names"), m_sysnames[m_currsysnames], arrow_flags, (void *)(uintptr_t)SYSNAMES_MENU);

	arrow_flags = get_arrow_flags<uint16_t>(0, std::size(HIDE_STATUS) - 1, m_currpanels);
	item_append(_("Hidden Panels"), _(HIDE_STATUS[m_currpanels]), arrow_flags, (void *)(uintptr_t)HIDE_MENU);

	item_append(menu_item_type::SEPARATOR);
}

//-------------------------------------------------
//  find UI translation files
//-------------------------------------------------

void menu_custom_ui::find_languages()
{
	m_languages.emplace_back(_("[built-in]"));

	file_enumerator path(machine().options().language_path());
	osd::directory::entry const *dirent;
	std::string name;
	while ((dirent = path.next()))
	{
		if (dirent->type == osd::directory::entry::entry_type::DIR && strcmp(dirent->name, ".") != 0 && strcmp(dirent->name, "..") != 0)
		{
			name = dirent->name;
			auto i = strreplace(name, "_", " (");
			if (i > 0)
				name.append(")");
			m_languages.emplace_back(std::move(name));
		}
	}
	std::sort(
			std::next(m_languages.begin()),
			m_languages.end(),
			[] (std::string const &x, std::string const &y) { return 0 > core_stricmp(x, y); });

	char const *const lang = machine().options().language();
	if (*lang)
	{
		auto const found = std::lower_bound(
				std::next(m_languages.begin()),
				m_languages.end(),
				lang,
				[] (std::string const &x, char const *y) { return 0 > core_stricmp(x, y); });
		if ((m_languages.end() != found) && !core_stricmp(*found, lang))
			m_currlang = std::distance(m_languages.begin(), found);
	}
	else
	{
		m_currlang = 0;
	}
}

//-------------------------------------------------
//  find translated system names
//-------------------------------------------------

void menu_custom_ui::find_sysnames()
{
	m_sysnames.emplace_back(_("[built-in]"));

	path_iterator search(ui().options().history_path());
	std::string path;
	while (search.next(path))
	{
		file_enumerator dir(path);
		osd::directory::entry const *dirent;
		while ((dirent = dir.next()))
		{
			if (dirent->type == osd::directory::entry::entry_type::FILE && core_filename_ends_with(dirent->name, ".lst"))
				m_sysnames.emplace_back(dirent->name);
		}
	}
	std::sort(
			m_sysnames.begin(),
			m_sysnames.end(),
			[] (std::string const &x, std::string const &y) { return 0 > core_stricmp(x, y); });

	char const *const names = ui().options().system_names();
	if (*names)
	{
		auto const found = std::lower_bound(
				std::next(m_sysnames.begin()),
				m_sysnames.end(),
				names,
				[] (std::string const &x, char const *y) { return 0 > core_stricmp(x, y); });
		m_currsysnames = std::distance(m_sysnames.begin(), found);
		if ((m_sysnames.end() == found) || core_stricmp(*found, names))
			m_sysnames.emplace(found, names);
	}
	else
	{
		m_currsysnames = 0;
	}
}


//-------------------------------------------------
//  ctor
//-------------------------------------------------

menu_font_ui::menu_font_ui(mame_ui_manager &mui, render_target &target, std::function<void (bool)> &&handler)
	: menu(mui, target)
	, m_handler(std::move(handler))
	, m_fonts()
	, m_rows_min(parse_number<int>(mui.options().get_entry(OPTION_FONT_ROWS)->minimum()))
	, m_rows_max(parse_number<int>(mui.options().get_entry(OPTION_FONT_ROWS)->maximum()))
	, m_rows(mui.options().font_rows())
	, m_padding_min(parse_number<float>(mui.options().get_entry(OPTION_UI_PADDING)->minimum()))
	, m_padding_max(parse_number<float>(mui.options().get_entry(OPTION_UI_PADDING)->maximum()))
	, m_padding(mui.options().padding())
	, m_info_min(parse_number<float>(mui.options().get_entry(OPTION_INFOS_SIZE)->minimum()))
	, m_info_max(parse_number<float>(mui.options().get_entry(OPTION_INFOS_SIZE)->maximum()))
	, m_info_size(mui.options().infos_size())
	, m_changed(false)
	, m_actual(0U)
{
	set_process_flags(PROCESS_LR_REPEAT);
	set_heading(_("UI Fonts"));

	std::string name(mui.machine().options().ui_font());
	list();

#ifdef UI_WINDOWS
	m_bold = (strreplace(name, "[B]", "") + strreplace(name, "[b]", "") > 0);
	m_italic = (strreplace(name, "[I]", "") + strreplace(name, "[i]", "") > 0);
#endif

	for (std::size_t index = 0; index < m_fonts.size(); index++)
	{
		if (m_fonts[index].first == name)
		{
			m_actual = index;
			break;
		}
	}
}

//-------------------------------------------------
//  create fonts list
//-------------------------------------------------

void menu_font_ui::list()
{
	machine().osd().get_font_families(machine().options().font_path(), m_fonts);

	// add default string to the top of array
	m_fonts.emplace(m_fonts.begin(), std::string("default"), std::string(_("default")));
}

//-------------------------------------------------
//  menu dismissed
//-------------------------------------------------

void menu_font_ui::menu_dismissed()
{
	// the values went into the options, and the UI took them, as they were changed
	if (m_handler)
		m_handler(m_changed);
}


//-------------------------------------------------
//  apply - write the sizes into the options, and have the UI take them at once
//-------------------------------------------------

void menu_font_ui::apply()
{
	ui_options &moptions(ui().options());
	moptions.set_value(OPTION_FONT_ROWS, m_rows, OPTION_PRIORITY_CMDLINE);
	moptions.set_value(OPTION_UI_PADDING, m_padding, OPTION_PRIORITY_CMDLINE);
	moptions.set_value(OPTION_INFOS_SIZE, m_info_size, OPTION_PRIORITY_CMDLINE);

	// the heights of the rows and of the text follow from them, and the menus compute their metrics again
	ui().update_metrics();
}


//-------------------------------------------------
//  set_font - write the font into the options, and have the UI load it at once
//-------------------------------------------------

void menu_font_ui::set_font()
{
	std::string name(m_fonts[m_actual].first);
#ifdef UI_WINDOWS
	if (name != "default")
	{
		if (m_italic)
			name.insert(0, "[I]");
		if (m_bold)
			name.insert(0, "[B]");
	}
#endif
	machine().options().set_value(OPTION_UI_FONT, name, OPTION_PRIORITY_CMDLINE);

	// loaded again at once, so that the menus show the font while it is being chosen
	ui().reload_font();
}


//-------------------------------------------------
//  default_value - the default value of a slider's option
//-------------------------------------------------

float menu_font_ui::default_value(char const *option)
{
	return parse_number<float>(ui().options().get_entry(option)->default_value().c_str());
}


//-------------------------------------------------
//  slider_flags - the flags of the item of a slider: its arrows, and deemphasis where its value is the default
//-------------------------------------------------

uint32_t menu_font_ui::slider_flags(float value, float minimum, float maximum, char const *option)
{
	return get_arrow_flags(minimum, maximum, value) | ((value == default_value(option)) ? FLAG_DEEMPHASIZE : 0U);
}


//-------------------------------------------------
//  handle
//-------------------------------------------------

bool menu_font_ui::handle(event const *ev)
{
	if (!ev || !ev->itemref)
		return false;

	// moves a slider by its step, or puts back the default: every change is taken by the UI at once
	auto const slide = [ev, this] (float &value, float minimum, float maximum, char const *option)
	{
		value = (IPT_UI_CLEAR == ev->iptkey)
				? default_value(option)
				: (std::clamp)(std::round((value + ((IPT_UI_LEFT == ev->iptkey) ? -0.05f : 0.05f)) * 100.0f) / 100.0f, minimum, maximum);
		ev->item->set_subtext(string_format("%.2f", value));
		ev->item->set_flags(slider_flags(value, minimum, maximum, option));
	};

	switch ((uintptr_t)ev->itemref)
	{
	case INFOS_SIZE:
		if ((ev->iptkey == IPT_UI_LEFT) || (ev->iptkey == IPT_UI_RIGHT) || (ev->iptkey == IPT_UI_CLEAR))
		{
			slide(m_info_size, m_info_min, m_info_max, OPTION_INFOS_SIZE);
			m_changed = true;
			apply();
			return true;
		}
		break;

	case PADDING:
		if ((ev->iptkey == IPT_UI_LEFT) || (ev->iptkey == IPT_UI_RIGHT) || (ev->iptkey == IPT_UI_CLEAR))
		{
			slide(m_padding, m_padding_min, m_padding_max, OPTION_UI_PADDING);
			ev->item->set_subtext(string_format("%d%%", int(std::lround(m_padding * 100.0f))));
			m_changed = true;
			apply();
			return true;
		}
		break;

	case ROWS:
		if ((ev->iptkey == IPT_UI_LEFT) || (ev->iptkey == IPT_UI_RIGHT) || (ev->iptkey == IPT_UI_CLEAR))
		{
			if (IPT_UI_CLEAR == ev->iptkey)
				m_rows = int(default_value(OPTION_FONT_ROWS));
			else
				m_rows = (std::clamp)(m_rows + ((IPT_UI_LEFT == ev->iptkey) ? -1 : 1), m_rows_min, m_rows_max);
			ev->item->set_subtext(string_format("%d", m_rows));
			ev->item->set_flags(slider_flags(float(m_rows), float(m_rows_min), float(m_rows_max), OPTION_FONT_ROWS));
			m_changed = true;
			apply();
			return true;
		}
		break;

	case MUI_FNT:
		if ((ev->iptkey == IPT_UI_LEFT) || (ev->iptkey == IPT_UI_RIGHT) || (ev->iptkey == IPT_UI_CLEAR))
		{
			// the default font is the first of the list
			m_actual = (IPT_UI_CLEAR == ev->iptkey)
					? 0
					: std::uint16_t((std::clamp)(int(m_actual) + ((IPT_UI_LEFT == ev->iptkey) ? -1 : 1), 0, int(m_fonts.size() - 1)));
			m_changed = true;
			set_font();
			reset(reset_options::REMEMBER_REF);
		}
		else if (ev->iptkey == IPT_UI_SELECT)
		{
			std::vector<std::string> display_names;
			display_names.reserve(m_fonts.size());
			for (auto const &font : m_fonts)
				display_names.emplace_back(font.second);
			menu::stack_push<menu_selector>(
					ui(), target(), _("UI Font"), std::move(display_names), m_actual,
					[this] (int selection)
					{
						m_actual = std::uint16_t(selection);
						m_changed = true;
						set_font();
						reset(reset_options::REMEMBER_REF);
					});
		}
		break;

#ifdef UI_WINDOWS
	case MUI_BOLD:
	case MUI_ITALIC:
		if ((ev->iptkey == IPT_UI_LEFT) || (ev->iptkey == IPT_UI_RIGHT) || (ev->iptkey == IPT_UI_SELECT) || (ev->iptkey == IPT_UI_CLEAR))
		{
			m_changed = true;
			bool &val = ((uintptr_t)ev->itemref == MUI_BOLD) ? m_bold : m_italic;
			if (ev->iptkey == IPT_UI_CLEAR)
				val = false;
			else
				val = !val;
			ev->item->set_subtext(val ? _("On") : _("Off"));
			ev->item->set_color_state(val ? menu_item_color_state::ON : menu_item_color_state::OFF);
			ev->item->set_flags(val ? FLAG_LEFT_ARROW : FLAG_RIGHT_ARROW);
			set_font();
			return true;
		}
		break;
#endif
	}

	return false;
}

//-------------------------------------------------
//  populate
//-------------------------------------------------

void menu_font_ui::populate()
{
	// a value that is the default is deemphasized; the default font is the first of the list
	item_append(
			_("UI Font"), m_fonts[m_actual].second,
			get_arrow_flags<std::uint16_t>(0, m_fonts.size() - 1, m_actual) | (m_actual ? 0U : FLAG_DEEMPHASIZE),
			(void *)(uintptr_t)MUI_FNT);

#ifdef UI_WINDOWS
	if (m_fonts[m_actual].first != "default")
	{
		item_append_on_off(_("Bold"), m_bold, 0, (void *)(uintptr_t)MUI_BOLD);
		item_append_on_off(_("Italic"), m_italic, 0, (void *)(uintptr_t)MUI_ITALIC);
	}
#endif

	item_append(
			_("Font rows"), string_format("%d", m_rows),
			slider_flags(float(m_rows), float(m_rows_min), float(m_rows_max), OPTION_FONT_ROWS),
			(void *)(uintptr_t)ROWS);

	item_append(
			_("Padding"), string_format("%d%%", int(std::lround(m_padding * 100.0f))),
			slider_flags(m_padding, m_padding_min, m_padding_max, OPTION_UI_PADDING),
			(void *)(uintptr_t)PADDING);

	item_append(menu_item_type::SEPARATOR);

	item_append(
			_("Infos text size"), string_format("%.2f", m_info_size),
			slider_flags(m_info_size, m_info_min, m_info_max, OPTION_INFOS_SIZE),
			(void *)(uintptr_t)INFOS_SIZE);

	item_append(menu_item_type::SEPARATOR);
}

//-------------------------------------------------
//  ctor
//-------------------------------------------------
#define SET_COLOR_UI(var, opt) var[M##opt].color = mui.options().rgb_value(OPTION_##opt); var[M##opt].option = OPTION_##opt

menu_colors_ui::menu_colors_ui(mame_ui_manager &mui, render_target &target)
	: menu(mui, target)
	, m_color_table{}
	, m_palette(palette_index(mui.options().palette()))
{
	set_process_flags(PROCESS_LR_REPEAT);
	set_heading(_("UI Colors"));

	// the editor draft always holds the persisted custom slots
	SET_COLOR_UI(m_color_table, UI_TEXT_COLOR);
	SET_COLOR_UI(m_color_table, UI_TEXT_BG_COLOR);
	SET_COLOR_UI(m_color_table, UI_SELECTED_COLOR);
	SET_COLOR_UI(m_color_table, UI_SELECTED_BG_COLOR);
	SET_COLOR_UI(m_color_table, UI_SUBITEM_COLOR);
	SET_COLOR_UI(m_color_table, UI_CLONE_COLOR);
	SET_COLOR_UI(m_color_table, UI_BORDER_COLOR);
	SET_COLOR_UI(m_color_table, UI_BACKGROUND_COLOR);
	SET_COLOR_UI(m_color_table, UI_DIPSW_COLOR);
	SET_COLOR_UI(m_color_table, UI_UNAVAILABLE_COLOR);
	SET_COLOR_UI(m_color_table, UI_SLIDER_COLOR);
	SET_COLOR_UI(m_color_table, UI_GFXVIEWER_BG_COLOR);
	SET_COLOR_UI(m_color_table, UI_MOUSEOVER_COLOR);
	SET_COLOR_UI(m_color_table, UI_MOUSEOVER_BG_COLOR);
	SET_COLOR_UI(m_color_table, UI_MOUSEDOWN_COLOR);
	SET_COLOR_UI(m_color_table, UI_MOUSEDOWN_BG_COLOR);
	SET_COLOR_UI(m_color_table, UI_CONFIG_DEEMPHASIZED_COLOR);
	SET_COLOR_UI(m_color_table, UI_ACCENT_COLOR);
	SET_COLOR_UI(m_color_table, UI_STATUS_GOOD_COLOR);
	SET_COLOR_UI(m_color_table, UI_STATUS_WARNING_COLOR);
	SET_COLOR_UI(m_color_table, UI_STATUS_ERROR_COLOR);
	SET_COLOR_UI(m_color_table, UI_FOCUS_OUTLINE_COLOR);
	SET_COLOR_UI(m_color_table, UI_OVERLAY_COLOR);
	SET_COLOR_UI(m_color_table, UI_HINT_BG_COLOR);
	SET_COLOR_UI(m_color_table, UI_HINT_TEXT_COLOR);
}

//-------------------------------------------------
//  menu dismissed
//-------------------------------------------------

void menu_colors_ui::menu_dismissed()
{
	write_color_options();
	ui().options().set_value(OPTION_UI_PALETTE, palette_value(m_palette), OPTION_PRIORITY_CMDLINE);

	// refresh our cached colors
	ui().colors().refresh(ui().options());
}

//-------------------------------------------------
//  select a palette, copy its roles into the editor
//  and keep those roles independently editable
//-------------------------------------------------

void menu_colors_ui::set_palette(std::size_t index)
{
	m_palette = index;
	ui_colors selected;
	selected.load_palette(palette_value(index));
	copy_effective(selected, m_color_table);
	write_color_options();
	ui().options().set_value(OPTION_UI_PALETTE, palette_value(index), OPTION_PRIORITY_CMDLINE);
	ui().colors().refresh(ui().options());
}

//-------------------------------------------------
//  write the editor values into the color options
//-------------------------------------------------

void menu_colors_ui::write_color_options()
{
	std::string dec_color;
	for (int index = MUI_TEXT_COLOR; index < MUI_RESET; index++)
	{
		dec_color = string_format("%x", (uint32_t)m_color_table[index].color);
		ui().options().set_value(m_color_table[index].option, dec_color, OPTION_PRIORITY_CMDLINE);
	}
}

//-------------------------------------------------
//  palette colors customized
//-------------------------------------------------

bool menu_colors_ui::palette_colors_customized() const
{
	ui_colors selected;
	selected.load_palette(palette_value(m_palette));
	s_color_table palette[MUI_RESET]{};
	copy_effective(selected, palette);

	for (int index = MUI_TEXT_COLOR; index < MUI_RESET; index++)
		if (m_color_table[index].color != palette[index].color)
			return true;

	return false;
}

//-------------------------------------------------
//  copy an effective palette into a color table
//-------------------------------------------------

void menu_colors_ui::copy_effective(ui_colors const &colors, s_color_table *table) const
{
	table[MUI_TEXT_COLOR].color = colors.text_color();
	table[MUI_TEXT_BG_COLOR].color = colors.text_bg_color();
	table[MUI_SELECTED_COLOR].color = colors.selected_color();
	table[MUI_SELECTED_BG_COLOR].color = colors.selected_bg_color();
	table[MUI_SUBITEM_COLOR].color = colors.subitem_color();
	table[MUI_CLONE_COLOR].color = colors.clone_color();
	table[MUI_BORDER_COLOR].color = colors.border_color();
	table[MUI_BACKGROUND_COLOR].color = colors.background_color();
	table[MUI_DIPSW_COLOR].color = colors.dipsw_color();
	table[MUI_UNAVAILABLE_COLOR].color = colors.unavailable_color();
	table[MUI_SLIDER_COLOR].color = colors.slider_color();
	table[MUI_GFXVIEWER_BG_COLOR].color = colors.gfxviewer_bg_color();
	table[MUI_MOUSEOVER_COLOR].color = colors.mouseover_color();
	table[MUI_MOUSEOVER_BG_COLOR].color = colors.mouseover_bg_color();
	table[MUI_MOUSEDOWN_COLOR].color = colors.mousedown_color();
	table[MUI_MOUSEDOWN_BG_COLOR].color = colors.mousedown_bg_color();
	table[MUI_CONFIG_DEEMPHASIZED_COLOR].color = colors.config_deemphasized_color();
	table[MUI_ACCENT_COLOR].color = colors.accent_color();
	table[MUI_STATUS_GOOD_COLOR].color = colors.status_good_color();
	table[MUI_STATUS_WARNING_COLOR].color = colors.status_warning_color();
	table[MUI_STATUS_ERROR_COLOR].color = colors.status_error_color();
	table[MUI_FOCUS_OUTLINE_COLOR].color = colors.focus_outline_color();
	table[MUI_OVERLAY_COLOR].color = colors.overlay_color();
	table[MUI_HINT_BG_COLOR].color = colors.hint_bg_color();
	table[MUI_HINT_TEXT_COLOR].color = colors.hint_text_color();
}

//-------------------------------------------------
//  handle
//-------------------------------------------------

bool menu_colors_ui::handle(event const *ev)
{
	if (!ev || !ev->itemref)
		return false;

	uintptr_t const ref((uintptr_t)ev->itemref);

	if (MUI_PALETTE == ref)
	{
		if ((ev->iptkey == IPT_UI_LEFT) || (ev->iptkey == IPT_UI_RIGHT))
		{
			if ((IPT_UI_LEFT == ev->iptkey) && (0U < m_palette))
				set_palette(m_palette - 1);
			else if ((IPT_UI_RIGHT == ev->iptkey) && (m_palette + 1U < palette_count()))
				set_palette(m_palette + 1);
			ev->item->set_subtext(_(palette_name(m_palette)));
			ev->item->set_flags(get_arrow_flags<std::size_t>(0U, palette_count() - 1U, m_palette));
			reset(reset_options::REMEMBER_REF);
			return true;
		}
		else if (ev->iptkey == IPT_UI_SELECT)
		{
			std::vector<std::string> palettelist;
			palettelist.reserve(palette_count());
			for (std::size_t index = 0; palette_count() > index; index++)
				palettelist.emplace_back(_(palette_name(index)));
			menu::stack_push<menu_selector>(
					ui(), target(), _("Palette"), std::move(palettelist), int(m_palette),
					[this, item = ev->item] (int selection)
					{
						set_palette(selection);
						item->set_subtext(_(palette_name(selection)));
						item->set_flags(get_arrow_flags<std::size_t>(0U, palette_count() - 1U, selection));
						reset(reset_options::REMEMBER_REF);
					});
		}
	}
	else if (ev->iptkey == IPT_UI_SELECT)
	{
		if (MUI_RESET == ref)
		{
			// Restore the selected palette's role values without changing the palette.
			ui_colors selected;
			selected.load_palette(palette_value(m_palette));
			copy_effective(selected, m_color_table);
			write_color_options();
			ui().colors().refresh(ui().options());
			reset(reset_options::REMEMBER_REF);
			return true;
		}

		std::string title(selected_item().text());
		menu::stack_push<menu_rgb_ui>(ui(), target(), &m_color_table[ref].color, std::move(title));
	}

	return false;
}

//-------------------------------------------------
//  populate
//-------------------------------------------------

void menu_colors_ui::populate()
{

	uint32_t const arrow_flags(get_arrow_flags<std::size_t>(0U, palette_count() - 1U, m_palette));
	item_append(_("Palette"), std::string(_(palette_name(m_palette))), arrow_flags, (void *)(uintptr_t)MUI_PALETTE);
	item_append(menu_item_type::SEPARATOR);
	item_append(_("Main"), FLAG_DISABLE | FLAG_UI_HEADING, nullptr);
	item_append(_("color-option", "Surface Background"),         0, (void *)(uintptr_t)MUI_BACKGROUND_COLOR);
	item_append(_("color-option", "Graphics Viewer Background"), 0, (void *)(uintptr_t)MUI_GFXVIEWER_BG_COLOR);
	item_append(_("color-option", "Overlay"),                    0, (void *)(uintptr_t)MUI_OVERLAY_COLOR);
	item_append(_("color-option", "Hint Background"),            0, (void *)(uintptr_t)MUI_HINT_BG_COLOR);
	item_append(_("color-option", "Hint Text"),                  0, (void *)(uintptr_t)MUI_HINT_TEXT_COLOR);
	item_append(_("color-option", "Border"),                     0, (void *)(uintptr_t)MUI_BORDER_COLOR);
	item_append(_("color-option", "Accent"),                     0, (void *)(uintptr_t)MUI_ACCENT_COLOR);
	item_append(_("color-option", "Normal Text Background"),     0, (void *)(uintptr_t)MUI_TEXT_BG_COLOR);
	item_append(_("color-option", "Normal Text Foreground"),     0, (void *)(uintptr_t)MUI_TEXT_COLOR);
	item_append(_("color-option", "Selected Text Background"),   0, (void *)(uintptr_t)MUI_SELECTED_BG_COLOR);
	item_append(_("color-option", "Selected Text Foreground"),   0, (void *)(uintptr_t)MUI_SELECTED_COLOR);
	item_append(_("color-option", "Clone Text (Selection)"),     0, (void *)(uintptr_t)MUI_CLONE_COLOR);
	item_append(_("color-option", "Mouse Over Background"),      0, (void *)(uintptr_t)MUI_MOUSEOVER_BG_COLOR);
	item_append(_("color-option", "Mouse Over Foreground"),      0, (void *)(uintptr_t)MUI_MOUSEOVER_COLOR);
	item_append(_("color-option", "Mouse Down Background"),      0, (void *)(uintptr_t)MUI_MOUSEDOWN_BG_COLOR);
	item_append(_("color-option", "Mouse Down Foreground"),      0, (void *)(uintptr_t)MUI_MOUSEDOWN_COLOR);
	item_append(_("color-option", "Focus Outline"),              0, (void *)(uintptr_t)MUI_FOCUS_OUTLINE_COLOR);
	item_append(_("color-option", "Status Good"),                0, (void *)(uintptr_t)MUI_STATUS_GOOD_COLOR);
	item_append(_("color-option", "Status Warning"),             0, (void *)(uintptr_t)MUI_STATUS_WARNING_COLOR);
	item_append(_("color-option", "Status Bad"),                 0, (void *)(uintptr_t)MUI_STATUS_ERROR_COLOR);

	item_append(_("Configuration"), FLAG_DISABLE | FLAG_UI_HEADING, nullptr);
	item_append(_("color-option", "Subitem Foreground"),         0, (void *)(uintptr_t)MUI_SUBITEM_COLOR);
	item_append(_("color-option", "Default/Inherited"),          0, (void *)(uintptr_t)MUI_CONFIG_DEEMPHASIZED_COLOR);
	item_append(_("color-option", "Unavailable"),                0, (void *)(uintptr_t)MUI_UNAVAILABLE_COLOR);
	item_append(_("color-option", "Slider"),                     0, (void *)(uintptr_t)MUI_SLIDER_COLOR);
	item_append(_("color-option", "DIP Switch"),                 0, (void *)(uintptr_t)MUI_DIPSW_COLOR);

	item_append(menu_item_type::SEPARATOR);

	item_append(_("Restore Palette Colors"), palette_colors_customized() ? 0U : FLAG_DISABLE, (void *)(uintptr_t)MUI_RESET);
}

//-------------------------------------------------
//  recompute metrics
//-------------------------------------------------

void menu_colors_ui::recompute_metrics(uint32_t width, uint32_t height, float aspect)
{
	menu::recompute_metrics(width, height, aspect);

	set_hint_space(1);
}

//-------------------------------------------------
//  perform our special rendering
//-------------------------------------------------

void menu_colors_ui::custom_render(uint32_t flags, void *selectedref, float top, float bottom, float origx1, float origy1, float origx2, float origy2)
{
	// the colours are read from the draft of the editor, so that what is being changed is previewed live
	s_color_table preview[MUI_COLOR_COUNT];
	std::copy(std::begin(m_color_table), std::end(m_color_table), std::begin(preview));
	// the fills that cover what is under them have the least alpha the UI gives them
	for (int const role : { MUI_BACKGROUND_COLOR, MUI_HINT_BG_COLOR })
		preview[role].color.set_a((std::max)(preview[role].color.a(), ui_colors::PANEL_ALPHA));

	// the hint below the menu is the sample of the colours of the hints
	std::string const bottomtext[] = { util::string_format(_("Double-click or press %1$s to change color"), ui().get_general_input_setting(IPT_UI_SELECT)) };
	draw_hint_box(
			std::begin(bottomtext), std::end(bottomtext), origx1, origx2, origy2, bottom,
			text_layout::word_wrapping::TRUNCATE, preview[MUI_HINT_TEXT_COLOR].color, preview[MUI_HINT_BG_COLOR].color);

	// the panels either side of the menu start level with the box of the menu and keep its padding
	float const panel_top(origy1);
	float const content_top(panel_top + (2.0f * tb_border()));
	auto const draw_panel = [this, &preview] (float x1, float y1, float x2, float y2)
	{
		ui().painter().shadow(container(), x1, y1, x2, y2, ui().box_radius());
		ui().draw_box(container(), x1, y1, x2, y2, preview[MUI_BACKGROUND_COLOR].color, preview[MUI_BORDER_COLOR].color);
	};

	// the palette of the editor to the left of the menu: its sixteen colours in two columns of eight; where the room is
	// narrower than their swatches, there is no panel
	auto const &palette(ui().colors().palette_colors());
	float palette_label_width(0.0f);
	for (ui_colors::palette_color const &color : palette)
		palette_label_width = std::max(palette_label_width, get_string_width(_(color.name)));
	float const palette_gap(lr_border());
	float const swatch_width(line_height() * x_aspect());
	// a colour takes a swatch, a gap and its name, with a border's width inside its column on either side
	float const colour_width(swatch_width + palette_gap + palette_label_width + (2.0f * lr_border()));
	float const swatches_width((2.0f * (swatch_width + (2.0f * lr_border()))) + (4.0f * lr_border()));
	// the panel ends two borders short of the menu, as the panels of the launcher end short of the list
	float const palette_x2(origx1 - (2.0f * lr_border()));
	float const palette_room(palette_x2 - (2.0f * lr_border()));
	float const palette_bottom(1.0f - 0.04f - (2.0f * tb_border()));
	float const palette_height((float(palette.size() / 2) * row_height()) + (4.0f * tb_border()));
	if ((swatches_width <= palette_room) && ((panel_top + palette_height) <= palette_bottom))
	{
		constexpr unsigned columns(2);
		unsigned const rows(unsigned(palette.size()) / columns);
		float const palette_width((std::min)((float(columns) * colour_width) + (4.0f * lr_border()), palette_room));
		float const palette_x1(palette_x2 - palette_width);
		float const column_width((palette_width - (4.0f * lr_border())) / float(columns));
		draw_panel(palette_x1, panel_top, palette_x2, panel_top + palette_height);

		for (std::size_t index = 0; palette.size() > index; ++index)
		{
			unsigned const column(unsigned(index) / rows), row(unsigned(index) % rows);
			float const cell_x1(palette_x1 + (2.0f * lr_border()) + (float(column) * column_width));
			float const cell_y(content_top + (float(row) * row_height()) + text_offset());
			// the swatch is a disc the height of a line, without an outline
			ui().painter().fill(container(), cell_x1, cell_y, cell_x1 + swatch_width, cell_y + line_height(), 0.5f, palette[index].value);
			ui().draw_text_full(
					target(), _(palette[index].name), cell_x1 + swatch_width + palette_gap, cell_y, column_width - swatch_width - palette_gap - (2.0f * lr_border()),
					text_layout::text_justify::LEFT, text_layout::word_wrapping::TRUNCATE,
					mame_ui_manager::NORMAL, preview[MUI_TEXT_COLOR].color, preview[MUI_BACKGROUND_COLOR].color,
					nullptr, nullptr, line_height());
		}
	}

	// the samples to the right of the menu: a row each, but for the values of the switches, three to a row
	enum sample_id
	{
		SAMPLE_CLONE,
		SAMPLE_MOUSE_OVER,
		SAMPLE_MOUSE_DOWN,
		SAMPLE_SUBITEM,
		SAMPLE_DEFAULT,
		SAMPLE_UNAVAILABLE,
		SAMPLE_ON,
		SAMPLE_OFF,
		SAMPLE_AUTO,
		SAMPLE_STATUS_GOOD,
		SAMPLE_STATUS_WARNING,
		SAMPLE_STATUS_BAD,
		SAMPLE_MAIN_MENU,
		SAMPLE_COUNT
	};
	std::array<std::string, SAMPLE_COUNT> const sampletxt = {
			_("color-sample", "Clone"),
			_("color-sample", "Mouse Over"),
			_("color-sample", "Mouse Down"),
			_("color-sample", "Subitem"),
			_("color-sample", "Default"),
			_("color-sample", "Unavailable"),
			_("color-sample", "On"),
			_("color-sample", "Off"),
			_("color-sample", "Auto"),
			_("color-sample", "Good"),
			_("color-sample", "Warning"),
			_("color-sample", "Bad"),
			_("color-sample", "Main"),
			};

	// each pill keeps a border's width between its text and its ends: the panel is as wide as two of the widest labels
	float labelwidth(0.0f);
	for (auto const &elem : sampletxt)
		labelwidth = std::max(labelwidth, get_string_width(elem));
	float const maxwidth((2.0f * labelwidth) + (9.0f * lr_border()));
	float const gap(lr_border() * 0.5f);
	constexpr size_t status_count(3);
	float const x1(origx2 + (2.0f * lr_border()));
	float const x2(x1 + (std::min)(maxwidth, (1.0f - lr_border()) - x1));
	float const ix1(x1 + (2.0f * lr_border()));
	float const ix2(x2 - (2.0f * lr_border()));
	float const mid((ix1 + ix2) * 0.5f);
	float const third((ix2 - ix1) / 3.0f);
	// a DIP switch is taller than a row: the last row is as tall as one
	float const dipsw_height(1.6f * line_height());
	float const y2(panel_top + (4.0f * tb_border()) + (9.0f * row_height()) + (std::max)(row_height(), dipsw_height));
	draw_panel(x1, panel_top, x2, y2);

	// a row of a sample: its label in the colours of the sample, on the pill the menus draw under a highlighted row
	auto const sample = [this] (std::string const &text, float cx1, float cx2, float ry, rgb_t fgcolor, rgb_t bgcolor, bool highlighted)
	{
		if (highlighted)
			highlight(cx1, ry, cx2, ry + row_height(), bgcolor);
		ui().draw_text_full(
				target(), text, cx1, ry + text_offset(), cx2 - cx1,
				text_layout::text_justify::CENTER, text_layout::word_wrapping::TRUNCATE,
				mame_ui_manager::NORMAL, fgcolor, highlighted ? rgb_t::transparent() : bgcolor,
				nullptr, nullptr, line_height());
	};

	// the statuses as three panels under the panel, filled with the colour of the status and with the text colour such
	// panels take
	auto const status_panels = [this, &preview, &sampletxt] (float px1, float px2, float py)
	{
		float const height(line_height() + (2.0f * tb_border()));
		float const step(height + tb_border());
		float const left(px1);
		float const width(px2 - px1);
		float const top(py + tb_border());
		rgb_t const colors[status_count] = { preview[MUI_STATUS_GOOD_COLOR].color, preview[MUI_STATUS_WARNING_COLOR].color, preview[MUI_STATUS_ERROR_COLOR].color };
		// the shadows go first, that none of them lies on a panel
		for (size_t status = 0; status_count > status; ++status)
			ui().painter().shadow(container(), left, top + (float(status) * step), left + width, top + (float(status + 1) * step) - tb_border(), ui().box_radius());
		for (size_t status = 0; status_count > status; ++status)
		{
			float const y(top + (float(status) * step));
			ui().painter().fill(container(), left, y, left + width, y + height, ui().box_radius(), colors[status]);
			ui().painter().border(container(), left, y, left + width, y + height, ui().box_radius(), preview[MUI_BORDER_COLOR].color);
			ui().draw_text_full(
					target(), sampletxt[SAMPLE_STATUS_GOOD + status], left, y + tb_border(), width,
					text_layout::text_justify::CENTER, text_layout::word_wrapping::TRUNCATE,
					mame_ui_manager::NORMAL,
					ui_colors::contrasting_color(colors[status], { ui().colors().colored_text_color(), preview[MUI_TEXT_COLOR].color, preview[MUI_BACKGROUND_COLOR].color }),
					rgb_t::transparent(),
					nullptr, nullptr, line_height());
		}
	};

	// the heading of a group of samples, as the headings among the items of a menu: between two faint rules
	auto const group_heading = [this, &preview] (std::string const &text, float cx1, float cx2, float ry)
	{
		// as the headings among the rows of a menu, in the middle of its row
		ui().draw_text_full(
				target(), text, cx1, ry + text_offset(), cx2 - cx1,
				text_layout::text_justify::CENTER, text_layout::word_wrapping::TRUNCATE,
				mame_ui_manager::NORMAL, preview[MUI_TEXT_COLOR].color, preview[MUI_BACKGROUND_COLOR].color,
				nullptr, nullptr, line_height());
		draw_heading_rules(cx1, cx2, ry + (0.5f * row_height()), get_string_width(text), preview[MUI_TEXT_COLOR].color);
	};

	// the track the menu of the sliders draws: a closed outline, filled up to the current value
	auto const slider_sample = [this, &preview] (float cx1, float cx2, float ry)
	{
		float const ty(ry + text_offset());
		float const control_x1(cx1);
		float const control_x2(cx2);
		float const bar_top(ty + (0.2f * line_height()));
		float const bar_bottom(ty + (0.8f * line_height()));
		float const bar_radius(0.5f * (bar_bottom - bar_top));
		float const current_x(control_x1 + (0.7f * (control_x2 - control_x1)));
		float const default_x(control_x1 + (0.5f * (control_x2 - control_x1)));
		ui().painter().border(container(), control_x1, bar_top, control_x2, bar_bottom, bar_radius, preview[MUI_BORDER_COLOR].color);
		float const inset(line_width());
		ui().painter().fill(container(), control_x1 + inset, bar_top + inset, current_x, bar_bottom - inset, bar_radius - inset, preview[MUI_SLIDER_COLOR].color);
		container().add_line(default_x, ty, default_x, bar_top, line_width(), preview[MUI_BORDER_COLOR].color, PRIMFLAG_BLENDMODE(BLENDMODE_ALPHA));
		container().add_line(default_x, bar_bottom, default_x, ty + line_height(), line_width(), preview[MUI_BORDER_COLOR].color, PRIMFLAG_BLENDMODE(BLENDMODE_ALPHA));
	};

	// a block of DIP switches, as the menu of the DIP switches draws it: nubs at the top or the bottom
	auto const dipsw_sample = [this, &preview, dipsw_height] (float cx1, float cx2, float ry)
	{
		constexpr int switch_count(6);
		constexpr float single_width_lines(0.8f), nub_lines(0.64f);
		float const single_width(single_width_lines * line_height() * x_aspect());
		float const nub_width(nub_lines * line_height() * x_aspect());
		float const nub_height(nub_lines * line_height());
		float const control_x1(cx1);
		float const control_x2(cx2);
		float const switch_width((std::min)(float(switch_count) * single_width, control_x2 - control_x1));
		float const switch_x1(control_x1 + (0.5f * (control_x2 - control_x1 - switch_width)));
		float const ygap(((0.5f * dipsw_height) - nub_height) * 0.5f);
		float const xgap((single_width - nub_width) * 0.5f);

		// the switches are divided from each other by a rule; the block has no frame
		for (int toggle = 1; switch_count > toggle; ++toggle)
			container().add_line(
					switch_x1 + (toggle * single_width), ry, switch_x1 + (toggle * single_width), ry + dipsw_height,
					line_width(), preview[MUI_TEXT_COLOR].color, PRIMFLAG_BLENDMODE(BLENDMODE_ALPHA));

		for (int toggle = 0; switch_count > toggle; ++toggle)
		{
			float const nub_x(switch_x1 + (toggle * single_width) + xgap);
			float const nub_y((toggle & 1) ? ((ry + dipsw_height) - ygap - nub_height) : (ry + ygap));
			container().add_rect(
					nub_x, nub_y, nub_x + nub_width, nub_y + nub_height,
					(toggle & 1) ? preview[MUI_DIPSW_COLOR].color : preview[MUI_TEXT_COLOR].color,
					PRIMFLAG_BLENDMODE(BLENDMODE_ALPHA));
		}
	};

	// the rows: what the main menus show, then what the menus of the configuration show
	float ry(content_top);
	group_heading(sampletxt[SAMPLE_MAIN_MENU], ix1, ix2, ry);
	ry += row_height();
	sample(sampletxt[SAMPLE_CLONE], ix1, ix2, ry, preview[MUI_CLONE_COLOR].color, preview[MUI_BACKGROUND_COLOR].color, false);
	ry += row_height();
	sample(sampletxt[SAMPLE_MOUSE_OVER], ix1, ix2, ry, preview[MUI_MOUSEOVER_COLOR].color, preview[MUI_MOUSEOVER_BG_COLOR].color, true);
	ry += row_height();
	sample(sampletxt[SAMPLE_MOUSE_DOWN], ix1, ix2, ry, preview[MUI_MOUSEDOWN_COLOR].color, preview[MUI_MOUSEDOWN_BG_COLOR].color, true);
	ry += row_height();
	group_heading(_("Configuration"), ix1, ix2, ry);
	ry += row_height();
	sample(sampletxt[SAMPLE_SUBITEM], ix1, ix2, ry, preview[MUI_SUBITEM_COLOR].color, preview[MUI_TEXT_BG_COLOR].color, false);
	ry += row_height();
	sample(sampletxt[SAMPLE_DEFAULT], ix1, mid - gap, ry, preview[MUI_CONFIG_DEEMPHASIZED_COLOR].color, preview[MUI_TEXT_BG_COLOR].color, false);
	sample(sampletxt[SAMPLE_UNAVAILABLE], mid + gap, ix2, ry, preview[MUI_UNAVAILABLE_COLOR].color, preview[MUI_TEXT_BG_COLOR].color, false);
	ry += row_height();
	sample(sampletxt[SAMPLE_ON], ix1, ix1 + third, ry, preview[MUI_STATUS_GOOD_COLOR].color, preview[MUI_TEXT_BG_COLOR].color, false);
	sample(sampletxt[SAMPLE_OFF], ix1 + third, ix2 - third, ry, preview[MUI_STATUS_ERROR_COLOR].color, preview[MUI_TEXT_BG_COLOR].color, false);
	sample(sampletxt[SAMPLE_AUTO], ix2 - third, ix2, ry, preview[MUI_STATUS_WARNING_COLOR].color, preview[MUI_TEXT_BG_COLOR].color, false);
	ry += row_height();
	slider_sample(ix1, ix2, ry);
	ry += row_height();
	dipsw_sample(ix1, ix2, ry);

	status_panels(x1, x2, y2);
}

//-------------------------------------------------
//  ctor
//-------------------------------------------------

menu_rgb_ui::menu_rgb_ui(mame_ui_manager &mui, render_target &target, rgb_t *color, std::string &&title)
	: menu(mui, target)
	, m_color(color)
	, m_search()
	, m_key_active(false)
	, m_lock_ref(0)
{
	set_process_flags(PROCESS_LR_REPEAT);
	set_heading(std::move(title));
}

//-------------------------------------------------
//  menu dismissed
//-------------------------------------------------

void menu_rgb_ui::menu_dismissed()
{
	reset_parent(reset_options::REMEMBER_REF);
}

//-------------------------------------------------
//  handle
//-------------------------------------------------

bool menu_rgb_ui::handle(event const *ev)
{
	if (!ev || !ev->itemref)
		return false;

	switch (ev->iptkey)
	{
	case IPT_UI_LEFT:
	case IPT_UI_RIGHT:
		{
			bool changed = false;
			int updated = (IPT_UI_LEFT == ev->iptkey) ? -1 : 1;
			switch (uintptr_t(ev->itemref))
			{
			case RGB_ALPHA:
				updated += m_color->a();
				if ((0 <= updated) && (255 >= updated))
				{
					m_color->set_a(updated);
					changed = true;
				}
				break;
			case RGB_RED:
				updated += m_color->r();
				if ((0 <= updated) && (255 >= updated))
				{
					m_color->set_r(updated);
					changed = true;
				}
				break;
			case RGB_GREEN:
				updated += m_color->g();
				if ((0 <= updated) && (255 >= updated))
				{
					m_color->set_g(updated);
					changed = true;
				}
				break;
			case RGB_BLUE:
				updated += m_color->b();
				if ((0 <= updated) && (255 >= updated))
				{
					m_color->set_b(updated);
					changed = true;
				}
				break;
			}
			if (changed)
			{
				ev->item->set_subtext(string_format("%3u", updated));
				ev->item->set_flags(get_arrow_flags<uint8_t>(0, 255, updated));
				return true;
			}
		}
		break;

	case IPT_UI_SELECT:
		if (uintptr_t(ev->itemref) == PALETTE_CHOOSE)
		{
			menu::stack_push<menu_palette_sel>(ui(), target(), *m_color, palette_tokens(ui().colors()));
			break;
		}
		[[fallthrough]];
	case IPT_SPECIAL:
		switch (uintptr_t(ev->itemref))
		{
		case RGB_ALPHA:
		case RGB_RED:
		case RGB_GREEN:
		case RGB_BLUE:
			return inkey_special(ev);
		}
		break;
	}

	return false;
}

//-------------------------------------------------
//  populate
//-------------------------------------------------

void menu_rgb_ui::populate()
{
	// set filter arrow
	std::string s_text = std::string(m_search).append("_");
	item_append(_("ARGB Settings"), FLAG_DISABLE | FLAG_UI_HEADING, nullptr);

	if (m_lock_ref != RGB_ALPHA)
	{
		uint32_t arrow_flags = get_arrow_flags<uint8_t>(0, 255, m_color->a());
		item_append(_("color-channel", "Alpha"), string_format("%3u", m_color->a()), arrow_flags, (void *)(uintptr_t)RGB_ALPHA);
	}
	else
		item_append(_("color-channel", "Alpha"), s_text, 0, (void *)(uintptr_t)RGB_ALPHA);

	if (m_lock_ref != RGB_RED)
	{
		uint32_t arrow_flags = get_arrow_flags<uint8_t>(0, 255, m_color->r());
		item_append(_("color-channel", "Red"), string_format("%3u", m_color->r()), arrow_flags, (void *)(uintptr_t)RGB_RED);
	}
	else
		item_append(_("color-channel", "Red"), s_text, 0, (void *)(uintptr_t)RGB_RED);

	if (m_lock_ref != RGB_GREEN)
	{
		uint32_t arrow_flags = get_arrow_flags<uint8_t>(0, 255, m_color->g());
		item_append(_("color-channel", "Green"), string_format("%3u", m_color->g()), arrow_flags, (void *)(uintptr_t)RGB_GREEN);
	}
	else
		item_append(_("color-channel", "Green"), s_text, 0, (void *)(uintptr_t)RGB_GREEN);

	if (m_lock_ref != RGB_BLUE)
	{
		uint32_t arrow_flags = get_arrow_flags<uint8_t>(0, 255, m_color->b());
		item_append(_("color-channel", "Blue"), string_format("%3u", m_color->b()), arrow_flags, (void *)(uintptr_t)RGB_BLUE);
	}
	else
		item_append(_("color-channel", "Blue"), s_text, 0, (void *)(uintptr_t)RGB_BLUE);

	item_append(menu_item_type::SEPARATOR);
	item_append(_("Choose from palette"), 0, (void *)(uintptr_t)PALETTE_CHOOSE);
	item_append(menu_item_type::SEPARATOR);
}

//-------------------------------------------------
//  recompute metrics
//-------------------------------------------------

void menu_rgb_ui::recompute_metrics(uint32_t width, uint32_t height, float aspect)
{
	menu::recompute_metrics(width, height, aspect);

	// the box of the preview floats a border below the box of the menu and keeps the padding of the panels above and
	// below its line
	set_custom_space(0.0f, 0.0f, 1.0f, 5.0f);
}

//-------------------------------------------------
//  perform our special rendering
//-------------------------------------------------

void menu_rgb_ui::custom_render(uint32_t flags, void *selectedref, float top, float bottom, float origx1, float origy1, float origx2, float origy2)
{
	float maxwidth = origx2 - origx1;

	std::string sampletxt(_("Color preview:"));
	float width = get_string_width(sampletxt);
	width += 2 * lr_border();
	maxwidth = std::max(origx2 - origx1, width);

	// compute our bounds
	float x1 = 0.5f - 0.5f * maxwidth;
	float x2 = x1 + maxwidth;
	float y1 = origy2 + tb_border();
	float y2 = origy2 + bottom;

	draw_shadow(x1, y1, x2, y2);
	ui().draw_outlined_box(container(), x1, y1, x2, y2, ui().colors().background_color(), false);

	// take off the border and the padding
	x1 += lr_border();
	y1 += (2.0f * tb_border());

	// draw the text label
	ui().draw_text_full(
			target(),
			sampletxt,
			x1, y1, width - lr_border(),
			text_layout::text_justify::CENTER, text_layout::word_wrapping::NEVER,
			mame_ui_manager::NORMAL, ui().colors().text_color(), rgb_t::transparent(),
			nullptr, nullptr,
			line_height());

	x1 += width + (lr_border() * 2.0f);
	x2 -= lr_border();
	y2 -= (2.0f * tb_border());

	// the sample of the colour over black and over white, that its alpha shows
	container().add_rect(x1, y1, (x1 + x2) * 0.5f, y2, rgb_t::black(), PRIMFLAG_BLENDMODE(BLENDMODE_ALPHA));
	container().add_rect((x1 + x2) * 0.5f, y1, x2, y2, rgb_t::white(), PRIMFLAG_BLENDMODE(BLENDMODE_ALPHA));
	container().add_rect(x1, y1, x2, y2, *m_color, PRIMFLAG_BLENDMODE(BLENDMODE_ALPHA));
}

//-------------------------------------------------
//  handle special key event
//-------------------------------------------------

bool menu_rgb_ui::inkey_special(const event *menu_event)
{
	if (menu_event->iptkey == IPT_UI_SELECT)
	{
		m_key_active = !m_key_active;
		set_process_flags(m_key_active ? PROCESS_ONLYCHAR : PROCESS_LR_REPEAT);
		m_lock_ref = (uintptr_t)menu_event->itemref;

		if (!m_key_active)
		{
			int val = atoi(m_search.data());
			val = m_color->clamp(val);

			switch ((uintptr_t)menu_event->itemref)
			{
			case RGB_ALPHA:
				m_color->set_a(val);
				break;

			case RGB_RED:
				m_color->set_r(val);
				break;

			case RGB_GREEN:
				m_color->set_g(val);
				break;

			case RGB_BLUE:
				m_color->set_b(val);
				break;
			}

			m_search.erase();
			m_lock_ref = 0;

			menu_event->item->set_subtext(string_format("%3u", val));
			menu_event->item->set_flags(get_arrow_flags<uint8_t>(0, 255, val));
		}
		else
		{
			menu_event->item->set_subtext("_");
			menu_event->item->set_flags(0);
		}
		return true;
	}
	else if (m_key_active && input_character(m_search, 3, menu_event->unichar, uchar_is_digit))
	{
		menu_event->item->set_subtext(m_search + "_");
		return true;
	}
	else
	{
		return false;
	}
}


//-------------------------------------------------
//  ctor
//-------------------------------------------------

menu_palette_sel::menu_palette_sel(mame_ui_manager &mui, render_target &target, rgb_t &_color, std::vector<palette_entry> &&palette)
	: menu(mui, target)
	, m_original(_color)
	, m_palette(std::move(palette))
{
}

//-------------------------------------------------
//  handle
//-------------------------------------------------

bool menu_palette_sel::handle(event const *ev)
{
	if (ev && ev->itemref)
	{
		if (ev->iptkey == IPT_UI_SELECT)
		{
			std::size_t const index(uintptr_t(ev->itemref) - 1U);
			if (m_palette.size() > index)
				m_original = m_palette[index].second;
			reset_parent(reset_options::REMEMBER_REF);
			stack_pop();
		}
	}

	return false;
}

//-------------------------------------------------
//  populate
//-------------------------------------------------

void menu_palette_sel::populate()
{
	for (std::size_t x = 0; m_palette.size() > x; ++x)
		item_append(_(m_palette[x].first), string_format("%08x", uint32_t(m_palette[x].second)), FLAG_COLOR_BOX, (void *)(uintptr_t)(x + 1));

	item_append(menu_item_type::SEPARATOR);
}

} // namespace ui
