// license:BSD-3-Clause
// copyright-holders:Nicola Salmoria, Aaron Giles, Nathan Woods, Vas Crabb
/***************************************************************************

    ui/selmenu.cpp

    MAME system/software selection menu.

***************************************************************************/

#include "emu.h"
#include "ui/selmenu.h"

#include "ui/datmenu.h"
#include "ui/info.h"
#include "ui/inifile.h"

#include "audit.h"
#include "cheat.h"
#include "infoxml.h"
#include "mame.h"
#include "mameopts.h"

#include "corestr.h"
#include "drivenum.h"
#include "emuopts.h"
#include "fileio.h"
#include "rendfont.h"
#include "rendutil.h"
#include "romload.h"
#include "softlist.h"
#include "softlist_dev.h"
#include "uiinput.h"
#include "luaengine.h"

#include "util/path.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>


namespace {

void set_side_row(float &row_height, float &text_offset, float height, float text_height, float pixelheight)
{
	row_height = std::floor(height * pixelheight) / pixelheight;
	text_offset = std::floor((row_height - text_height) * 0.5F * pixelheight) / pixelheight;
}

} // namespace


namespace ui {

namespace {

std::pair<char const *, char const *> RIGHT_PANEL_NAMES[RP_LAST + 1] = {
		{ "image", N_("Images") },
		{ "info",  N_("Info") } };

enum
{
	FIRST_VIEW = 0,
	SNAPSHOT_VIEW = FIRST_VIEW,
	CABINETS_VIEW,
	CPANELS_VIEW,
	PCBS_VIEW,
	FLYERS_VIEW,
	TITLES_VIEW,
	ENDS_VIEW,
	ARTPREV_VIEW,
	BOSSES_VIEW,
	LOGOS_VIEW,
	VERSUS_VIEW,
	GAMEOVER_VIEW,
	HOWTO_VIEW,
	SCORES_VIEW,
	SELECT_VIEW,
	MARQUEES_VIEW,
	COVERS_VIEW,
	LAST_VIEW = COVERS_VIEW
};

std::tuple<char const *, char const *, char const *> const ARTS_INFO[] =
{
	{ "snap",       N_p("selmenu-artwork", "Snapshots"),       OPTION_SNAPSHOT_DIRECTORY },
	{ "cabinet",    N_p("selmenu-artwork", "Cabinet"),         OPTION_CABINETS_PATH },
	{ "cpanel",     N_p("selmenu-artwork", "Control Panel"),   OPTION_CPANELS_PATH },
	{ "pcb",        N_p("selmenu-artwork", "PCB"),             OPTION_PCBS_PATH },
	{ "flyer",      N_p("selmenu-artwork", "Flyer"),           OPTION_FLYERS_PATH },
	{ "title",      N_p("selmenu-artwork", "Title Screen"),    OPTION_TITLES_PATH },
	{ "ending",     N_p("selmenu-artwork", "Ending"),          OPTION_ENDS_PATH },
	{ "artpreview", N_p("selmenu-artwork", "Artwork Preview"), OPTION_ARTPREV_PATH },
	{ "boss",       N_p("selmenu-artwork", "Bosses"),          OPTION_BOSSES_PATH },
	{ "logo",       N_p("selmenu-artwork", "Logo"),            OPTION_LOGOS_PATH },
	{ "versus",     N_p("selmenu-artwork", "Versus"),          OPTION_VERSUS_PATH },
	{ "gameover",   N_p("selmenu-artwork", "Game Over"),       OPTION_GAMEOVER_PATH },
	{ "howto",      N_p("selmenu-artwork", "HowTo"),           OPTION_HOWTO_PATH },
	{ "scores",     N_p("selmenu-artwork", "Scores"),          OPTION_SCORES_PATH },
	{ "select",     N_p("selmenu-artwork", "Select"),          OPTION_SELECT_PATH },
	{ "marquee",    N_p("selmenu-artwork", "Marquee"),         OPTION_MARQUEES_PATH },
	{ "cover",      N_p("selmenu-artwork", "Covers"),          OPTION_COVER_PATH },
};

char const *const hover_msg[] = {
	N_("Add or remove favorite"),
	N_("Export displayed list to file"),
	N_("Audit media"),
	N_("Show DATs view"),
};

// the buttons of the main group of the header are those that act on the list as a whole; what acts on an item is at its
// row
constexpr std::array<std::tuple<ui::icon, int, bool>, 2> SYS_TOOLBAR_BITMAPS = { {
		{ ui::icon::SAVE,  IPT_UI_EXPORT, false },
		{ ui::icon::AUDIT, IPT_UI_AUDIT,  false }
} };

constexpr std::array<std::tuple<ui::icon, int, bool>, 0> SW_TOOLBAR_BITMAPS = { { } };


void load_image(bitmap_argb32 &bitmap, emu_file &file, std::string const &base)
{
	if (!file.open(base + ".png"))
	{
		render_load_png(bitmap, file);
		file.close();
	}

	if (!bitmap.valid() && !file.open(base + ".jpg"))
	{
		render_load_jpeg(bitmap, file);
		file.close();
	}

	if (!bitmap.valid() && !file.open(base + ".bmp"))
	{
		render_load_msdib(bitmap, file);
		file.close();
	}
}


void load_driver_image(bitmap_argb32 &bitmap, emu_file &file, game_driver const &driver)
{
	// try to load snapshot first from saved "0000.png" file
	std::string fullname = driver.name;
	load_image(bitmap, file, util::path_concat(fullname, "0000"));

	// if fail, attempt to load from standard file
	if (!bitmap.valid())
		load_image(bitmap, file, fullname);

	// if fail again, attempt to load from parent file
	if (!bitmap.valid())
	{
		// ignore BIOS sets
		bool isclone = strcmp(driver.parent, "0") != 0;
		if (isclone)
		{
			int const cx = driver_list::find(driver.parent);
			if ((0 <= cx) && (driver_list::driver(cx).flags & machine_flags::IS_BIOS_ROOT))
				isclone = false;
		}

		if (isclone)
		{
			fullname = driver.parent;
			load_image(bitmap, file, util::path_concat(fullname, "0000"));

			if (!bitmap.valid())
				load_image(bitmap, file, fullname);
		}
	}
}

} // anonymous namespace


class menu_select_launch::software_parts : public menu
{
public:
	software_parts(mame_ui_manager &mui, render_target &target, s_parts &&parts, ui_software_info const &ui_info);
	virtual ~software_parts() override;

private:
	virtual void populate() override;
	virtual bool handle(event const *ev) override;

	ui_software_info const &m_uiinfo;
	s_parts const          m_parts;
};

class menu_select_launch::bios_selection : public menu
{
public:
	bios_selection(mame_ui_manager &mui, render_target &target, s_bios &&biosname, game_driver const &driver, bool inlist);
	bios_selection(mame_ui_manager &mui, render_target &target, s_bios &&biosname, ui_software_info const &swinfo, bool inlist);
	virtual ~bios_selection() override;

private:
	bios_selection(mame_ui_manager &mui, render_target &target, s_bios &&biosname, void const *driver, bool software, bool inlist);

	virtual void populate() override;
	virtual bool handle(event const *ev) override;

	void const  *m_driver;
	bool        m_software, m_inlist;
	s_bios      m_bios;
};

std::string menu_select_launch::reselect_last::s_driver;
std::string menu_select_launch::reselect_last::s_software;
std::string menu_select_launch::reselect_last::s_swlist;
bool menu_select_launch::reselect_last::s_reselect = false;

// instantiate possible variants of these so derived classes don't get link errors
template bool menu_select_launch::select_bios(game_driver const &, bool);
template bool menu_select_launch::select_bios(ui_software_info const &, bool);
template void menu_select_launch::draw_left_panel<machine_filter>(u32 flags, machine_filter::type current, std::map<machine_filter::type, machine_filter::ptr> const &filters);
template void menu_select_launch::draw_left_panel<software_filter>(u32 flags, software_filter::type current, std::map<software_filter::type, software_filter::ptr> const &filters);


menu_select_launch::system_flags::system_flags(ui_colors const &colors, machine_static_info const &info)
	: m_machine_flags(info.machine_flags())
	, m_emulation_flags(info.emulation_flags())
	, m_unemulated_features(info.unemulated_features())
	, m_imperfect_features(info.imperfect_features())
	, m_has_keyboard(info.has_keyboard())
	, m_has_analog(info.has_analog())
	, m_status_color(info.status_color(colors))
{
}


void menu_select_launch::reselect_last::reset()
{
	s_driver.clear();
	s_software.clear();
	s_swlist.clear();
	reselect(false);
}

void menu_select_launch::reselect_last::set_driver(std::string const &name)
{
	s_driver = name;
	s_software.clear();
	s_swlist.clear();
}

void menu_select_launch::reselect_last::set_software(game_driver const &driver, ui_software_info const &swinfo)
{
	s_driver = driver.name;
	if (swinfo.startempty)
	{
		// FIXME: magic strings are bad...
		s_software = "[Start empty]";
		s_swlist.clear();
	}
	else
	{
		s_software = swinfo.shortname;
		s_swlist = swinfo.listname;
	}
}


//-------------------------------------------------
//  ctor
//-------------------------------------------------

menu_select_launch::software_parts::software_parts(mame_ui_manager &mui, render_target &target, s_parts &&parts, ui_software_info const &ui_info)
	: menu(mui, target)
	, m_uiinfo(ui_info)
	, m_parts(std::move(parts))
{
	set_heading(_("Select Software Package Part"));
}

//-------------------------------------------------
//  dtor
//-------------------------------------------------

menu_select_launch::software_parts::~software_parts()
{
}

//-------------------------------------------------
//  populate
//-------------------------------------------------

void menu_select_launch::software_parts::populate()
{
	std::vector<s_parts::const_iterator> parts;
	parts.reserve(m_parts.size());
	for (s_parts::const_iterator it = m_parts.begin(); m_parts.end() != it; ++it)
		parts.push_back(it);
	std::sort(parts.begin(), parts.end(), [] (auto const &left, auto const &right) { return 0 > core_stricmp(left->first, right->first); });
	for (auto const &elem : parts)
		item_append(elem->first, elem->second, 0, (void *)&*elem);

	item_append(menu_item_type::SEPARATOR);
}

//-------------------------------------------------
//  handle
//-------------------------------------------------

bool menu_select_launch::software_parts::handle(event const *ev)
{
	if (ev && (ev->iptkey == IPT_UI_SELECT) && ev->itemref)
	{
		for (auto const &elem : m_parts)
		{
			if ((void*)&elem == ev->itemref)
			{
				launch_system(ui(), *m_uiinfo.driver, &m_uiinfo, &elem.first, nullptr);
				break;
			}
		}
	}

	return false;
}


//-------------------------------------------------
//  ctor
//-------------------------------------------------

menu_select_launch::bios_selection::bios_selection(mame_ui_manager &mui, render_target &target, s_bios &&biosname, game_driver const &driver, bool inlist)
	: bios_selection(mui, target, std::move(biosname), reinterpret_cast<void const *>(&driver), false, inlist)
{
}

menu_select_launch::bios_selection::bios_selection(mame_ui_manager &mui, render_target &target, s_bios &&biosname, ui_software_info const &swinfo, bool inlist)
	: bios_selection(mui, target, std::move(biosname), reinterpret_cast<void const *>(&swinfo), true, inlist)
{
}

menu_select_launch::bios_selection::bios_selection(mame_ui_manager &mui, render_target &target, s_bios &&biosname, void const *driver, bool software, bool inlist)
	: menu(mui, target)
	, m_driver(driver)
	, m_software(software)
	, m_inlist(inlist)
	, m_bios(std::move(biosname))
{
	set_heading(_("Select System BIOS"));
}

//-------------------------------------------------
//  dtor
//-------------------------------------------------

menu_select_launch::bios_selection::~bios_selection()
{
}

//-------------------------------------------------
//  populate
//-------------------------------------------------

void menu_select_launch::bios_selection::populate()
{
	for (auto &elem : m_bios)
		item_append(elem.first, 0, (void *)&elem.first);

	item_append(menu_item_type::SEPARATOR);
}

//-------------------------------------------------
//  handle
//-------------------------------------------------

bool menu_select_launch::bios_selection::handle(event const *ev)
{
	if (ev && (ev->iptkey == IPT_UI_SELECT) && ev->itemref)
	{
		for (auto & elem : m_bios)
		{
			if ((void*)&elem.first == ev->itemref)
			{
				if (!m_software)
				{
					const game_driver *s_driver = (const game_driver *)m_driver;
					if (m_inlist)
					{
						ui_software_info empty(*s_driver);
						launch_system(ui(), *s_driver, &empty, nullptr, &elem.second);
					}
					else
					{
						reselect_last::reselect(true);
						launch_system(ui(), *s_driver, nullptr, nullptr, &elem.second);
					}
				}
				else
				{
					ui_software_info *ui_swinfo = (ui_software_info *)m_driver;
					machine().options().set_value(OPTION_BIOS, elem.second, OPTION_PRIORITY_CMDLINE); // oh dear, relying on this persisting through the part selection menu
					driver_enumerator drivlist(machine().options(), *ui_swinfo->driver);
					drivlist.next();
					software_list_device *swlist = software_list_device::find_by_name(*drivlist.config(), ui_swinfo->listname);
					const software_info *swinfo = swlist->find(ui_swinfo->shortname);
					if (!select_part(ui(), target(), *swinfo, *ui_swinfo))
					{
						reselect_last::reselect(true);
						launch_system(ui(), drivlist.driver(), ui_swinfo, nullptr, &elem.second);
					}
				}
			}
		}
	}

	return false;
}


menu_select_launch::cache::cache(running_machine &machine)
	: m_snapx_bitmap(std::make_unique<bitmap_argb32>(0, 0))
	, m_snapx_texture(nullptr, machine.render())
	, m_snapx_driver(nullptr)
	, m_snapx_software(nullptr)
	, m_no_image(false)
{
	render_manager &render(machine.render());

	// create a texture for snapshot
	m_snapx_texture.reset(render.texture_alloc(render_texture::hq_scale));
}


menu_select_launch::cache::~cache()
{
}


menu_select_launch::~menu_select_launch()
{
}


menu_select_launch::menu_select_launch(mame_ui_manager &mui, render_target &target, bool is_swlist)
	: menu(mui, target)
	, m_skip_main_items(0)
	, m_prev_selected(nullptr)
	, m_total_lines(0)
	, m_topline_datsview(0)
	, m_filter_highlight(0)
	, m_ui_error(false)
	, m_info_driver(nullptr)
	, m_info_software(nullptr)
	, m_info_view(-1)
	, m_items_list()
	, m_info_buffer()
	, m_info_layout()
	, m_main_scrollbar(mui)
	, m_left_scrollbar(mui)
	, m_info_scrollbar(mui)
	, m_icon_width(0)
	, m_icon_height(0)
	, m_info_line_height(0.0F)
	, m_info_row_height(0.0F)
	, m_info_text_offset(0.0F)
	, m_left_row_height(0.0F)
	, m_left_text_offset(0.0F)
	, m_right_row_height(0.0F)
	, m_right_text_offset(0.0F)
	, m_cache(mui.get_session_data<menu_select_launch, cache_wrapper>(machine()))
	, m_is_swlist(is_swlist)
	, m_focus(focused_menu::MAIN)
	, m_pointer_action(pointer_action::NONE)
	, m_scroll_repeat(std::chrono::steady_clock::time_point::min())
	, m_base_pointer(0.0F, 0.0F)
	, m_last_pointer(0.0F, 0.0F)
	, m_clicked_line(0)
	, m_clicked_glyph(0)
	, m_wheel_target(focused_menu::MAIN)
	, m_wheel_movement(0)
	, m_primary_vbounds(0.0F, -1.0F)
	, m_primary_items_top(-1.0F)
	, m_primary_items_hbounds(0.0F, -1.0F)
	, m_primary_items_right(-1.0F)
	, m_primary_lines(0)
	, m_header_vbounds(0.0F, -1.0F)
	, m_footer_vbounds(0.0F, -1.0F)
	, m_rows_leftover_quarter(0.0F)
	, m_left_panel_width(-1.0F)
	, m_left_items_hbounds(0.0F, -1.0F)
	, m_left_items_top(1.0F)
	, m_left_item_count(0)
	, m_left_visible_lines(0)
	, m_left_visible_top(0)
	, m_right_panel_width(-1.0F)
	, m_right_tabs_bottom(-1.0F)
	, m_right_heading_top(-1.0F)
	, m_right_content_vbounds(0.0F, -1.0F)
	, m_right_content_hbounds(0.0F, -1.0F)
	, m_right_visible_lines(0)
	, m_toolbar_button_vbounds(0.0F, -1.0F)
	, m_toolbar_icon_top(-1.0F)
	, m_toolbar_button_width(-1.0F)
	, m_toolbar_button_spacing(-1.0)
	, m_toolbar_backtrack_left(-1.0)
	, m_toolbar_main_left(-1.0)
	, m_toolbar_main_right(-1.0)
	, m_toolbar_panels_left(-1.0)
	, m_panels_status(SHOW_PANELS)
	, m_right_panel(RP_FIRST)
	, m_has_icons(false)
	, m_switch_image(false)
	, m_image_view(FIRST_VIEW)
	, m_flags(256)
{
	set_needs_prev_menu_item(false);
	set_process_flags(PROCESS_LR_REPEAT);

	// the list, the filters and the info each scroll by their own scrollbar
	add_scrollbar(m_main_scrollbar);
	add_scrollbar(m_left_scrollbar);
	add_scrollbar(m_info_scrollbar);
}


std::pair<bool, bool> menu_select_launch::next_right_panel_view()
{
	if (right_panel() == RP_IMAGES)
		return next_image_view();
	else if (right_panel() == RP_INFOS)
		return next_info_view();
	else
		return std::make_pair(false, false);
}


std::pair<bool, bool> menu_select_launch::previous_right_panel_view()
{
	if (right_panel() == RP_IMAGES)
		return previous_image_view();
	else if (right_panel() == RP_INFOS)
		return previous_info_view();
	else
		return std::make_pair(false, false);
}


std::pair<bool, bool> menu_select_launch::next_image_view()
{
	if (LAST_VIEW > m_image_view)
	{
		++m_image_view;
		set_switch_image();
		return std::make_pair(true, (LAST_VIEW > m_image_view));
	}
	else
	{
		return std::make_pair(false, false);
	}
}


std::pair<bool, bool> menu_select_launch::previous_image_view()
{
	if (FIRST_VIEW < m_image_view)
	{
		--m_image_view;
		set_switch_image();
		return std::make_pair(true, (FIRST_VIEW < m_image_view));
	}
	else
	{
		return std::make_pair(false, false);
	}
}


std::pair<bool, bool> menu_select_launch::next_info_view()
{
	ui_software_info const *software;
	ui_system_info const *system;
	get_selection(software, system);
	if (software && !software->startempty)
	{
		if ((ui_globals::cur_sw_dats_total - 1) > ui_globals::cur_sw_dats_view)
		{
			++ui_globals::cur_sw_dats_view;
			m_topline_datsview = 0;
			return std::make_pair(true, (ui_globals::cur_sw_dats_total - 1) > ui_globals::cur_sw_dats_view);
		}
	}
	else if (system || (software && software->driver))
	{
		if ((ui_globals::curdats_total - 1) > ui_globals::curdats_view)
		{
			++ui_globals::curdats_view;
			m_topline_datsview = 0;
			return std::make_pair(true, (ui_globals::curdats_total - 1) > ui_globals::curdats_view);
		}
	}
	return std::make_pair(false, false);
}


std::pair<bool, bool> menu_select_launch::previous_info_view()
{
	ui_software_info const *software;
	ui_system_info const *system;
	get_selection(software, system);
	if (software && !software->startempty)
	{
		if (0 < ui_globals::cur_sw_dats_view)
		{
			--ui_globals::cur_sw_dats_view;
			m_topline_datsview = 0;
			return std::make_pair(true, 0 < ui_globals::cur_sw_dats_view);
		}
	}
	else if (system || (software && software->driver))
	{
		if (0 < ui_globals::curdats_view)
		{
			--ui_globals::curdats_view;
			m_topline_datsview = 0;
			return std::make_pair(true, 0 < ui_globals::curdats_view);
		}
	}
	return std::make_pair(false, false);
}


bool menu_select_launch::dismiss_error()
{
	bool const result = m_ui_error;
	if (result)
	{
		m_ui_error = false;
		m_error_text.clear();
		machine().ui_input().reset();
	}
	return result;
}

void menu_select_launch::set_error(reset_options ropt, std::string &&message)
{
	reset(ropt);
	m_ui_error = true;
	m_error_text = std::move(message);
}


//-------------------------------------------------
//  get overall emulation status for a system
//-------------------------------------------------

menu_select_launch::system_flags const &menu_select_launch::get_system_flags(game_driver const &driver)
{
	// try the cache
	flags_cache::const_iterator const found(m_flags.find(&driver));
	if (m_flags.end() != found)
		return found->second;

	// aggregate flags
	emu_options clean_options;
	machine_config const mconfig(driver, clean_options);
	return m_flags.emplace(&driver, system_flags(ui().colors(), machine_static_info(mconfig))).first->second;
}


//-------------------------------------------------
//  actually start an emulation session
//-------------------------------------------------

void menu_select_launch::launch_system(mame_ui_manager &mui, game_driver const &driver, ui_software_info const *swinfo, std::string const *part, int const *bios)
{
	emu_options &moptions(mui.machine().options());
	moptions.set_system_name(driver.name);

	if (swinfo)
	{
		if (!swinfo->startempty)
		{
			if (part)
				moptions.set_value(swinfo->instance, util::string_format("%s:%s:%s", swinfo->listname, swinfo->shortname, *part), OPTION_PRIORITY_CMDLINE);
			else
				moptions.set_value(OPTION_SOFTWARENAME, util::string_format("%s:%s", swinfo->listname, swinfo->shortname), OPTION_PRIORITY_CMDLINE);

			moptions.set_value(OPTION_SNAPNAME, util::path_concat(swinfo->listname, swinfo->shortname), OPTION_PRIORITY_CMDLINE);
		}
		reselect_last::set_software(driver, *swinfo);
	}
	else
	{
		reselect_last::set_driver(driver);
	}

	if (bios)
		moptions.set_value(OPTION_BIOS, *bios, OPTION_PRIORITY_CMDLINE);

	mame_machine_manager::instance()->schedule_new_driver(driver);
	mui.machine().schedule_hard_reset();
	stack_reset(mui);
}


//-------------------------------------------------
//  recompute metrics
//-------------------------------------------------

void menu_select_launch::recompute_metrics(uint32_t width, uint32_t height, float aspect)
{
	menu::recompute_metrics(width, height, aspect);

	// calculate icon size in pixels
	bool const rotated((target().orientation() & ORIENTATION_SWAP_XY) != 0);
	m_icon_width = int((rotated ? height : width) * line_height() * aspect);
	m_icon_height = int((rotated ? width : height) * line_height());

	// force info text to be laid out again
	m_info_layout = std::nullopt;

	// calculate info text size; the text of the side panels takes as large a share of its row as of the main text,
	// until the panels stretch their rows
	m_info_line_height = ui().get_line_height(target(), ui().options().infos_size());
	set_side_row(m_info_row_height, m_info_text_offset, ui().target_row_height() * ui().options().infos_size(), m_info_line_height, float(height));
	m_left_row_height = m_right_row_height = m_info_row_height;
	m_left_text_offset = m_right_text_offset = m_info_text_offset;

	invalidate_layout();
}


//-------------------------------------------------
//  invalidate_layout - compute the metrics of the panels again as they are next drawn
//-------------------------------------------------

void menu_select_launch::invalidate_layout()
{
	// invalidate panel metrics
	m_primary_vbounds = std::make_pair(0.0F, -1.0F);
	m_primary_items_hbounds = std::make_pair(0.0F, -1.0F);
	m_left_panel_width = -1.0F;
	m_left_items_hbounds = std::make_pair(0.0F, -1.0F);
	m_right_panel_width = -1.0F;
	m_right_heading_top = -1.0F;
	m_right_content_vbounds = std::make_pair(0.0F, -1.0F);
	m_right_content_hbounds = std::make_pair(0.0F, -1.0F);
	m_toolbar_button_vbounds = std::make_pair(0.0F, -1.0F);
	m_primary_items_right = -1.0F;
	m_header_vbounds = m_footer_vbounds = std::make_pair(0.0F, -1.0F);

	// abandon pointer input
	m_pointer_action = pointer_action::NONE;

	// force right panel images to be redrawn
	m_cache.set_snapx_driver(nullptr);
	m_cache.set_snapx_software(nullptr);
}


//-------------------------------------------------
//  perform our special rendering
//-------------------------------------------------

void menu_select_launch::custom_render(uint32_t flags, void *selectedref, float top, float bottom, float origx1, float origy1, float origx2, float origy2)
{
	std::string tempbuf[4];

	// the header is a line of text in a box in the colour of the toolbar, with the buttons of the toolbar at its sides;
	// the title in the middle, and the filter at the left from where one is set, made smaller together where they do
	// not fit
	std::string title, filter;
	make_topbox_text(title, filter);
	// the icons of the toolbar are masks, and take the colour of the palette that stands out most on the header
	rgb_t const ink(ui().colors().colored_text_color());
	ui().draw_outlined_box(
			container(),
			origx1, m_header_vbounds.first, origx2, m_header_vbounds.second,
			ui().colors().selection_toolbar_color(), false);
	layout_toolbar(origx1, m_header_vbounds.first, origx2, m_header_vbounds.second);
	draw_toolbar(flags);

	float const room_left(m_toolbar_main_right + lr_border());
	float const room_right(m_toolbar_panels_left - lr_border());
	float const room(room_right - room_left);
	float const title_width(get_string_width(title));
	float const filter_width(filter.empty() ? 0.0F : get_string_width(filter));
	float const text_size((std::min)((std::min)(1.0F, (room - (2.0F * (filter_width + lr_border()))) / title_width), room / (title_width + filter_width + (2.0F * lr_border()))));
	float const text_top(m_toolbar_icon_top + (0.5F * (line_height() - (line_height() * text_size))));
	auto const draw_text = [&ink, &text_top, &text_size, this] (std::string const &text, float x, float width, text_layout::text_justify justify)
	{
		ui().draw_text_full(
				target(), text,
				x, text_top, width,
				justify, text_layout::word_wrapping::NEVER,
				mame_ui_manager::NORMAL, ink, rgb_t::transparent(),
				nullptr, nullptr, line_height() * text_size);
	};
	if (!filter.empty())
		draw_text(filter, room_left, filter_width * text_size, text_layout::text_justify::LEFT);
	draw_text(title, room_left + ((room - (title_width * text_size)) * 0.5F), title_width * text_size, text_layout::text_justify::CENTER);

	// while there is a search, it lies in a box of its own over the list it narrows, in the bottom left corner of the
	// list, and takes no room from the list
	if (!m_search.empty())
		draw_search_box(m_search, main_panel_left(), m_primary_items_right - ((m_available_items > m_visible_lines) ? lr_border() : 0.0F), m_primary_vbounds.second);

	// determine the text to render below
	ui_software_info const *swinfo;
	ui_system_info const *system;
	get_selection(swinfo, system);

	// the info is a box in the colour the palette gives the status of what it tells of, in the colour of the panel
	// where it tells of nothing in particular
	rgb_t color = ui().colors().background_color();
	rgb_t text_color = ui().colors().text_color();
	if (swinfo && !swinfo->startempty)
	{
		// first line is long name or system
		tempbuf[0] = make_software_description(*swinfo, system);

		// next line is year, publisher
		tempbuf[1] = string_format(_("%1$s, %2$s"), swinfo->year, swinfo->publisher);

		// next line is parent/clone
		if (!swinfo->parentname.empty())
			tempbuf[2] = string_format(_("Software is clone of: %1$s"), !swinfo->parentlongname.empty() ? swinfo->parentlongname : swinfo->parentname);
		else
			tempbuf[2] = _("Software is parent");

		if (swinfo->supported == software_support::UNSUPPORTED)
		{
			tempbuf[3] = _("Supported: No");
			color = ui().colors().status_error_color();
		}
		else if (swinfo->supported == software_support::PARTIALLY_SUPPORTED)
		{
			tempbuf[3] = _("Supported: Partial");
			color = ui().colors().status_warning_color();
		}
		else
		{
			tempbuf[3] = _("Supported: Yes");
			color = ui().colors().status_good_color();
		}
		text_color = ui().colors().colored_text_color();
	}
	else if (system || (swinfo && swinfo->driver))
	{
		game_driver const &driver(system ? *system->driver : *swinfo->driver);

		// first line is year, manufacturer
		tempbuf[0] = string_format(_("%1$s, %2$s"), driver.year, driver.manufacturer);

		// next line is clone/parent status
		int cloneof = driver_list::non_bios_clone(driver);

		if (0 > cloneof)
			tempbuf[1] = _("System is parent");
		else if (system)
			tempbuf[1] = string_format(_("System is clone of: %1$s"), system->parent);
		else
			tempbuf[1] = string_format(_("System is clone of: %1$s"), driver_list::driver(cloneof).type.fullname());

		// next line is overall driver status
		system_flags const &flags(get_system_flags(driver));
		if (flags.emulation_flags() & device_t::flags::NOT_WORKING)
			tempbuf[2] = _("Status: NOT WORKING");
		else if ((flags.unemulated_features() | flags.imperfect_features()) & device_t::feature::PROTECTION)
			tempbuf[2] = _("Status: Unemulated Protection");
		else
			tempbuf[2] = _("Status: Working");

		// next line is graphics, sound status
		if (flags.unemulated_features() & device_t::feature::GRAPHICS)
			tempbuf[3] = _("Graphics: Unimplemented, ");
		else if ((flags.unemulated_features() | flags.imperfect_features()) & (device_t::feature::GRAPHICS | device_t::feature::PALETTE))
			tempbuf[3] = _("Graphics: Imperfect, ");
		else
			tempbuf[3] = _("Graphics: OK, ");

		if (driver.flags & machine_flags::NO_SOUND_HW)
			tempbuf[3].append(_("Sound: None"));
		else if (flags.unemulated_features() & device_t::feature::SOUND)
			tempbuf[3].append(_("Sound: Unimplemented"));
		else if (flags.imperfect_features() & device_t::feature::SOUND)
			tempbuf[3].append(_("Sound: Imperfect"));
		else
			tempbuf[3].append(_("Sound: OK"));
		color = flags.status_color();
		text_color = ui().colors().colored_text_color();
	}
	else
	{
		std::string_view copyright(emulator_info::get_copyright());
		unsigned line(0);

		// first line is version string
		tempbuf[line++] = string_format("%s %s", emulator_info::get_appname(), build_version);

		// output message
		while (line < std::size(tempbuf))
		{
			auto const found = copyright.find('\n');
			if (std::string::npos != found)
			{
				tempbuf[line++] = copyright.substr(0, found);
				copyright.remove_prefix(found + 1);
			}
			else
			{
				tempbuf[line++] = copyright;
				copyright = std::string_view();
			}
		}
	}

	if (show_bottom_panel())
	{
		draw_text_box(
				std::begin(tempbuf), std::end(tempbuf),
				origx1, origx2, m_footer_vbounds.first, m_footer_vbounds.second,
				text_layout::text_justify::CENTER, text_layout::word_wrapping::NEVER, true,
				text_color, color, line_height(), false, row_height(), origx1, origx2, false);
	}
}


void menu_select_launch::menu_activated()
{
	m_panels_status = ui().options().hide_panels();
	m_wheel_target = focused_menu::MAIN;
	m_wheel_movement = 0;
}


void menu_select_launch::menu_deactivated()
{
	ui().options().set_value(OPTION_HIDE_PANELS, m_panels_status, OPTION_PRIORITY_CMDLINE);
}


void menu_select_launch::rotate_focus(int dir)
{
	switch (get_focus())
	{
	case focused_menu::MAIN:
		if (selected_index() >= m_available_items)
		{
			if (!show_left_panel() && !show_right_panel())
				select_prev();
			else if (0 > dir)
				set_focus(show_right_panel() ? focused_menu::RIGHTBOTTOM : focused_menu::LEFT);
			else
				set_focus(show_left_panel() ? focused_menu::LEFT : focused_menu::RIGHTTOP);
		}
		else if (m_skip_main_items || show_left_panel() || show_right_panel())
		{
			m_prev_selected = get_selection_ref();
			if (0 < dir)
			{
				if (m_skip_main_items)
					set_selected_index(m_available_items + 1);
				else
					set_focus(show_left_panel() ? focused_menu::LEFT : focused_menu::RIGHTTOP);
			}
			else if (show_left_panel())
			{
				set_focus(focused_menu::LEFT);
			}
			else if (show_right_panel())
			{
				set_focus(focused_menu::RIGHTBOTTOM);
			}
			else
			{
				set_selected_index(m_available_items + 1);
			}
		}
		break;

	case focused_menu::LEFT:
		if (0 > dir)
		{
			set_focus(focused_menu::MAIN);
			if (m_skip_main_items)
				set_selected_index(m_available_items + 1);
			else
				select_prev();
		}
		else if (show_right_panel())
		{
			set_focus(focused_menu::RIGHTTOP);
		}
		else
		{
			set_focus(focused_menu::MAIN);
			select_prev();
		}
		break;

	case focused_menu::RIGHTTOP:
		if (0 < dir)
		{
			set_focus(focused_menu::RIGHTBOTTOM);
		}
		else if (show_left_panel())
		{
			set_focus(focused_menu::LEFT);
		}
		else
		{
			set_focus(focused_menu::MAIN);
			if (m_skip_main_items)
				set_selected_index(m_available_items + 1);
			else
				select_prev();
		}
		break;

	case focused_menu::RIGHTBOTTOM:
		if (0 > dir)
		{
			set_focus(focused_menu::RIGHTTOP);
		}
		else
		{
			set_focus(focused_menu::MAIN);
			select_prev();
		}
		break;
	}
}


void menu_select_launch::inkey_dats()
{
	ui_software_info const *software;
	ui_system_info const *system;
	get_selection(software, system);
	if (software && !software->startempty)
		menu::stack_push<menu_dats_view>(ui(), target(), *software);
	else if (system)
		menu::stack_push<menu_dats_view>(ui(), target(), system);
}



void menu_select_launch::toggle_left_panel()
{
	if (focused_menu::LEFT == get_focus())
	{
		set_focus(focused_menu::MAIN);
		select_prev();
	}
	m_panels_status ^= HIDE_LEFT_PANEL;
}


void menu_select_launch::toggle_right_panel()
{
	if ((focused_menu::RIGHTTOP == get_focus()) || (focused_menu::RIGHTBOTTOM == get_focus()))
	{
		set_focus(focused_menu::MAIN);
		select_prev();
	}
	m_panels_status ^= HIDE_RIGHT_PANEL;
}


void menu_select_launch::toggle_bottom_panel()
{
	m_panels_status ^= HIDE_BOTTOM_PANEL;

	recompute_metrics(target().width(), target().height(), machine().render().ui_aspect(target()));
}


//-------------------------------------------------
//  draw left panel (filter list)
//-------------------------------------------------

template <typename Filter>
void menu_select_launch::draw_left_panel(u32 flags, typename Filter::type current, std::map<typename Filter::type, typename Filter::ptr> const &filters)
{
	if (!show_left_panel())
	{
		// left panel hidden, but no need to recompute metrics if target isn't resized
		m_left_panel_width = 0.0F;
		return;
	}

	// get the width of the selection indicator glyphs
	float const checkmark_width = ui().get_string_width(target(), convert_command_glyph("_# "), m_info_line_height);

	if (m_left_items_hbounds.first >= m_left_items_hbounds.second)
	{
		// the lines that fit are counted free of rounding, so that they are as many at every size of the target; the
		// rows then take what whole rows leave over inside the padding
		float const height(m_primary_vbounds.second - m_primary_vbounds.first);
		float const panel_tb_border(2.0F * tb_border());
		int const lines(int((height - (panel_tb_border * 2.0F)) / (ui().target_row_height() * ui().options().infos_size())));
		m_left_row_height = m_info_row_height;
		m_left_text_offset = m_info_text_offset;
		if (Filter::COUNT <= lines)
		{
			m_left_items_top = m_primary_vbounds.first + panel_tb_border;
		}
		else
		{
			set_side_row(m_left_row_height, m_left_text_offset, (height - (panel_tb_border * 2.0F)) / float(lines), m_info_line_height, target_size().second);
			m_left_items_top = m_primary_vbounds.first + panel_tb_border + (0.5F * ((height - (panel_tb_border * 2.0F)) - (float(lines) * m_left_row_height)));
		}
		float const pixelheight(target_size().second);
		m_left_items_top = std::round(m_left_items_top * pixelheight) / pixelheight;
		m_left_item_count = Filter::COUNT;
		m_left_visible_lines = std::min<int>(Filter::COUNT, lines);

		// get the maximum filter name width, restricted to a quarter of the target width
		float line_width(0.0F);
		for (typename Filter::type x = Filter::FIRST; Filter::COUNT > x; ++x)
			line_width = std::max(ui().get_string_width(target(), Filter::display_name(x), m_info_line_height) + checkmark_width, line_width);
		line_width = std::min(line_width + (lr_border() * 2.0F), 0.25F) + ((Filter::COUNT > lines) ? (ui().scrollbar_column() * x_aspect()) : 0.0F);
		m_left_items_hbounds = std::make_pair(left_panel_left() + (2.0F * lr_border()), left_panel_left() + (2.0F * lr_border()) + line_width);

		// make sure the scroll position makes sense
		m_left_visible_top = (std::min)(m_left_visible_top, m_left_item_count - m_left_visible_lines);
	}
	m_left_panel_width = (m_left_items_hbounds.second - m_left_items_hbounds.first) + (lr_border() * 4.0F);

	// the filters that do not fit give up a column at their right for their scrollbar
	float const scroll_column((Filter::COUNT > m_left_visible_lines) ? (ui().scrollbar_column() * x_aspect()) : 0.0F);
	float const scroll_right(m_left_items_hbounds.second - lr_border());
	float const items_right(scroll_right - scroll_column);

	if ((m_filter_highlight - Filter::FIRST) < (m_left_visible_top + 1))
		m_left_visible_top = (Filter::FIRST == m_filter_highlight) ? 0 : (m_filter_highlight - Filter::FIRST - 1);
	else if ((m_filter_highlight - Filter::FIRST) >= (m_left_visible_top + m_left_visible_lines - 1))
		m_left_visible_top = (std::min)(m_filter_highlight - Filter::FIRST + 2 - m_left_visible_lines, m_left_item_count - m_left_visible_lines);

	// outline the box and inset by the border width
	ui().draw_outlined_box(
			container(),
			left_panel_left(), m_primary_vbounds.first, left_panel_right(), m_primary_vbounds.second,
			ui().colors().background_color());

	m_left_scrollbar.layout(
			items_right, m_left_items_top, scroll_right, m_left_items_top + (float(m_left_visible_lines) * m_left_row_height),
			m_left_item_count, m_left_visible_lines, m_left_visible_top);
	m_left_scrollbar.draw(container(), scrollbar_active(m_left_scrollbar));
	float const pill_left(m_left_items_hbounds.first + (0.5F * lr_border()));
	float const pill_right(items_right - (0.5F * lr_border()));

	// now draw the rows
	typename Filter::type filter(Filter::FIRST);
	for (int i = 0; i < m_left_visible_top; ++i)
		++filter;
	auto const active_filter(filters.find(current));
	std::string str;
	for (int line = 0; line < m_left_visible_lines; ++line, ++filter)
	{
		float const line_top(m_left_items_top + (float(line) * m_left_row_height));

		// work out the colours for this item
		rgb_t bgcolor = ui().colors().text_bg_color();
		rgb_t fgcolor = ui().colors().text_color();
		bool const hovered(pointer_in_rect(m_left_items_hbounds.first, line_top, items_right, line_top + m_left_row_height));
		bool const pointerline((pointer_action::LEFT_TRACK_LINE == m_pointer_action) && (line == m_clicked_line));
		if (pointerline && hovered)
		{
				// draw selected highlight for tracked item
				bgcolor = ui().colors().selected_bg_color();
				fgcolor = ui().colors().selected_color();
				highlight(pill_left, line_top, pill_right, line_top + m_left_row_height, bgcolor);
		}
		else if ((m_filter_highlight == filter) && (get_focus() == focused_menu::LEFT))
		{
			// draw primary highlight if keyboard focus is here
			fgcolor = ui().colors().selected_color();
			bgcolor = ui().colors().selected_bg_color();
			highlight(pill_left, line_top, pill_right, line_top + m_left_row_height, bgcolor.set_a(0xff));
			focus_ring(pill_left, line_top, pill_right, line_top + m_left_row_height);
		}
		else if (pointerline || (!m_ui_error && !(flags & PROCESS_NOINPUT) && hovered && pointer_idle()))
		{
			// draw hover highlight when hovered over or dragged off
			bgcolor = ui().colors().mouseover_bg_color();
			fgcolor = ui().colors().mouseover_color();
			highlight(pill_left, line_top, pill_right, line_top + m_left_row_height, bgcolor);
		}

		// finally draw the text itself
		if (filters.end() != active_filter)
			str = active_filter->second->adorned_display_name(filter);
		else if (current == filter)
			(str = convert_command_glyph("_> ")).append(Filter::display_name(filter));
		else
			str = Filter::display_name(filter);
		float const x1t = m_left_items_hbounds.first + lr_border() + ((str == Filter::display_name(filter)) ? checkmark_width : 0.0F);
		ui().draw_text_full(
				target(), str,
				x1t, line_top + m_left_text_offset, items_right - x1t - lr_border() + (1.0F / float(target_size().second)),
				text_layout::text_justify::LEFT, text_layout::word_wrapping::TRUNCATE,
				mame_ui_manager::NORMAL, fgcolor, bgcolor,
				nullptr, nullptr,
				m_info_line_height);
	}
}


//-------------------------------------------------
//  icon helpers
//-------------------------------------------------

void menu_select_launch::check_for_icons(char const *listname)
{
	// only ever set the flag, never clear it
	if (m_has_icons)
		return;

	// iterate over configured icon paths
	path_iterator paths(ui().options().icons_directory());
	std::string current;
	while (paths.next(current))
	{
		// if we're doing a software list, append it to the configured path
		if (listname)
			util::path_append(current, listname);
		osd_printf_verbose("Checking for icons in directory %s\n", current);

		// open and walk the directory
		osd::directory::ptr const dir(osd::directory::open(current));
		if (dir)
		{
			// this could be improved in many ways - it's just a rough go/no-go
			osd::directory::entry const *entry;
			while ((entry = dir->read()) != nullptr)
			{
				current = entry->name;
				std::string::size_type const found(current.rfind(".ico"));
				if ((std::string::npos != found) && ((current.length() - 4) == found))
				{
					osd_printf_verbose("Entry %s is a candidate icon file\n", entry->name);
					m_has_icons = true;
					return;
				}
				else if (("icons" == current) || (current.find("icons.") == 0U))
				{
					osd_printf_verbose("Entry %s is a candidate icon collection\n", entry->name);
					m_has_icons = true;
					return;
				}
			}
		}
	}

	// nothing promising
	osd_printf_verbose(
			"No candidate icons found for %s%s\n",
			listname ? "software list " : "",
			listname ? listname : "machines");
}

std::string menu_select_launch::make_icon_paths(char const *listname) const
{
	// iterate over configured icon paths
	path_iterator paths(ui().options().icons_directory());
	std::string current, result;
	while (paths.next(current))
	{
		// if we're doing a software list, append it to the configured path
		if (listname)
			util::path_append(current, listname);

		// append the configured path
		if (!result.empty())
			result.append(1, ';'); // FIXME: should be a macro
		result.append(current);

		// append with "icons" appended so it'll search icons.zip or icons.7z in the directory
		if (!current.empty())
		{
			result.append(1, ';'); // FIXME: should be a macro
			result.append(current);
			if (!util::is_directory_separator(result.back()))
				result.append(PATH_SEPARATOR);
		}
		result.append("icons");
	}

	// log the result for debugging
	osd_printf_verbose(
			"Icon path for %s%s set to %s\n",
			listname ? "software list " : "",
			listname ? listname : "machines",
			result.c_str());
	return result;
}

bool menu_select_launch::scale_icon(bitmap_argb32 &&src, texture_and_bitmap &dst) const
{
	assert(dst.texture);
	if (src.valid())
	{
		// scale the source bitmap
		bitmap_argb32 tmp;
		float const ratio((std::min)(float(m_icon_height) / src.height(), float(m_icon_width) / src.width()));
		if ((1.0F > ratio) || (1.2F < ratio))
		{
			float const pix_height(std::ceil(src.height() * ratio));
			float const pix_width(std::ceil(src.width() * ratio));
			tmp.allocate(s32(pix_width), s32(pix_height));
			render_resample_argb_bitmap_hq(tmp, src, render_color{ 1.0F, 1.0F, 1.0F, 1.0F }, true);
		}
		else
		{
			tmp = std::move(src);
		}

		// copy into the destination
		dst.bitmap.allocate(m_icon_width, m_icon_height);
		for (int y = 0; tmp.height() > y; ++y)
			for (int x = 0; tmp.width() > x; ++x)
				dst.bitmap.pix(y, x) = tmp.pix(y, x);
		dst.texture->set_bitmap(dst.bitmap, dst.bitmap.cliprect(), TEXFORMAT_ARGB32);
		return true;
	}
	else
	{
		// couldn't load icon
		dst.bitmap.reset();
		return false;
	}
}


template <typename T> bool menu_select_launch::select_bios(T const &driver, bool inlist)
{
	s_bios biosname;
	if (ui().options().skip_bios_menu() || !has_multiple_bios(driver, biosname))
		return false;

	menu::stack_push<bios_selection>(ui(), target(), std::move(biosname), driver, inlist);
	return true;
}

bool menu_select_launch::select_part(software_info const &info, ui_software_info const &ui_info)
{
	return select_part(ui(), target(), info, ui_info);
}

//-------------------------------------------------
//  has_info - whether a plugin lists a view of information on a set
//-------------------------------------------------
//  info_set_name - the name the data plugin takes
//  a software item by
//-------------------------------------------------

std::string menu_select_launch::info_set_name(ui_software_info const &software)
{
	return software.startempty
			? std::string(software.driver->name)
			: std::string(software.shortname).append(1, ',').append(software.listname);
}

//-------------------------------------------------
//  has_info - whether a plugin lists a view of information on a system or on a software item
//-------------------------------------------------

bool menu_select_launch::has_info(std::string const &set)
{
	std::vector<std::string> items;
	mame_machine_manager::instance()->lua()->call_plugin("data_list", set.c_str(), items);
	return !items.empty();
}

bool menu_select_launch::select_part(mame_ui_manager &mui, render_target &target, software_info const &info, ui_software_info const &ui_info)
{
	if (mui.options().skip_parts_menu() || !info.has_multiple_parts(ui_info.interface.c_str()))
		return false;

	s_parts parts;
	for (software_part const &part : info.parts())
	{
		if (part.matches_interface(ui_info.interface.c_str()))
		{
			std::string menu_part_name(part.name());
			if (part.feature("part_id"))
				menu_part_name.assign("(").append(part.feature("part_id")).append(")");
			parts.emplace(part.name(), std::move(menu_part_name));
		}
	}
	menu::stack_push<software_parts>(mui, target, std::move(parts), ui_info);
	return true;
}


	//-------------------------------------------------
	//  layout_toolbar - work out where the buttons of the header go, once its box is known
	//-------------------------------------------------

void menu_select_launch::layout_toolbar(float x1, float y1, float x2, float y2)
{
	if (m_toolbar_button_vbounds.first < m_toolbar_button_vbounds.second)
		return;

	// a button is the room from half a gap before its icon to half a gap after it, and for the pointer the whole height
	// of the header
	m_toolbar_hbounds = std::make_pair(x1, x2);
	m_toolbar_button_vbounds = std::make_pair(y1, y2);
	float const icon_height(line_height());
	float const pixelheight(target_size().second);
	// the icons, and with them the text of the header, start on a whole pixel, that they stay sharp
	m_toolbar_icon_top = std::floor((y1 + ((y2 - y1 - icon_height) * 0.5F)) * pixelheight) / pixelheight;
	m_toolbar_button_width = icon_height * float(x_aspect());
	m_toolbar_button_spacing = m_toolbar_button_width * 1.5F;

	// the main group starts at the left edge; the button that leaves the launcher ends at the right edge, and the three
	// that show and hide the panels end a gap before it
	unsigned const toolbar_count(m_is_swlist ? std::size(SW_TOOLBAR_BITMAPS) : std::size(SYS_TOOLBAR_BITMAPS));
	m_toolbar_main_left = x1 + lr_border();
	m_toolbar_main_right = m_toolbar_main_left
			+ (toolbar_count ? ((float(toolbar_count - 1) * m_toolbar_button_spacing) + m_toolbar_button_width + (0.25F * m_toolbar_button_width)) : 0.0F);
	m_toolbar_backtrack_left = x2 - lr_border() - m_toolbar_button_width;
	m_toolbar_panels_left = m_toolbar_backtrack_left - (3.0F * m_toolbar_button_spacing);
}


//-------------------------------------------------
//  toolbar_button_at - the button of the header a point is on
//-------------------------------------------------

bool menu_select_launch::toolbar_button_at(float x, float y, int &line) const noexcept
{
	if ((y < m_toolbar_button_vbounds.first) || (y >= m_toolbar_button_vbounds.second))
		return false;

	float const reach(0.25F * m_toolbar_button_width);
	auto const group = [&x, reach, this] (float left, unsigned count, int &found)
	{
		float const button(std::floor((x - left + reach) / m_toolbar_button_spacing));
		found = int(button);
		return (0.0F <= button) && (count > button);
	};

	if ((m_toolbar_backtrack_left - reach) <= x)
	{
		line = TOOLBAR_BACKTRACK;
		return true;
	}
	int found(0);
	if (group(m_toolbar_panels_left, 3U, found))
	{
		line = TOOLBAR_LEFT_PANEL + found;
		return true;
	}
	if (group(m_toolbar_main_left, m_is_swlist ? std::size(SW_TOOLBAR_BITMAPS) : std::size(SYS_TOOLBAR_BITMAPS), found))
	{
		line = found;
		return true;
	}
	return false;
}


//-------------------------------------------------
//  draw_toolbar - draw the buttons at the sides of the header
//-------------------------------------------------

void menu_select_launch::draw_toolbar(u32 flags)
{
	// work out which buttons we're going to draw
	bool const have_parent(!is_special_main_menu());
	auto const *const toolbar_bitmaps(m_is_swlist ? SW_TOOLBAR_BITMAPS.data() : SYS_TOOLBAR_BITMAPS.data());
	unsigned const toolbar_count(m_is_swlist ? std::size(SW_TOOLBAR_BITMAPS) : std::size(SYS_TOOLBAR_BITMAPS));

	// a note needs to be above the buttons for pen/touch to avoid being obscured; for the mouse it goes below the
	// header, over the panels
	float note_pos;
	switch (pointer_type())
	{
	case ui_event::pointer::PEN:
	case ui_event::pointer::TOUCH:
		note_pos = m_toolbar_button_vbounds.first - (0.5F * line_height()) - tb_border();
		break;
	default:
		note_pos = m_toolbar_button_vbounds.second + line_height() + tb_border();
		break;
	}

	// under the pointer, or while it is pressed, an icon takes the colour of selected text; the header stays as it is
	// under it
	rgb_t const ink(ui().colors().icon_color(ui().colors().selection_toolbar_color()));
	rgb_t const ink_selected(ui().colors().selected_color());

	auto const draw_button = [this, ink, ink_selected, note_pos, flags] (float left, int line, ui::icon which, char const *note, bool enabled)
	{
		bool const tracked((pointer_action::TOOLBAR_TRACK == m_pointer_action) && (line == m_clicked_line));
		int at(0);
		bool const hovered(toolbar_button_at(pointer_location().first, pointer_location().second, at) && (line == at));
		bool const active(tracked || (enabled && hovered && !(flags & PROCESS_NOINPUT) && pointer_idle()));
		if (active)
			ui().draw_hint_box(target(), note, text_layout::text_justify::CENTER, left + (0.5F * m_toolbar_button_width), note_pos, m_toolbar_hbounds);
		rgb_t const colour(enabled ? (active ? ink_selected : ink) : rgb_t(ink).set_a(ink.a() / 3));
		draw_toolbar_icon(which, left, m_toolbar_icon_top, colour);
	};

	// the button that leaves the launcher
	draw_button(
			m_toolbar_backtrack_left, TOOLBAR_BACKTRACK,
			have_parent ? ui::icon::PREVMENU : ui::icon::EXIT,
			have_parent ? _("Return to Previous Menu") : _("Exit"), true);

	draw_button(m_toolbar_panels_left, TOOLBAR_LEFT_PANEL, show_left_panel() ? ui::icon::LEFT_PANEL : ui::icon::LEFT_PANEL_HIDDEN, show_left_panel() ? _("Hide left panel") : _("Show left panel"), true);
	draw_button(m_toolbar_panels_left + m_toolbar_button_spacing, TOOLBAR_BOTTOM_PANEL, show_bottom_panel() ? ui::icon::BOTTOM_PANEL : ui::icon::BOTTOM_PANEL_HIDDEN, show_bottom_panel() ? _("Hide system info") : _("Show system info"), true);
	draw_button(m_toolbar_panels_left + (2.0F * m_toolbar_button_spacing), TOOLBAR_RIGHT_PANEL, show_right_panel() ? ui::icon::RIGHT_PANEL : ui::icon::RIGHT_PANEL_HIDDEN, show_right_panel() ? _("Hide right panel") : _("Show right panel"), true);

	for (int z = 0; toolbar_count > z; ++z)
	{
		auto const [bitmap, action, need_selection] = toolbar_bitmaps[z];
		draw_button(m_toolbar_main_left + (float(z) * m_toolbar_button_spacing), z, bitmap, _(hover_msg[unsigned(bitmap)]), !need_selection || get_selection_ptr());
	}
}


//-------------------------------------------------
//  draw_toolbar_icon - draw one of the icons the interface draws itself, a line of text high
//-------------------------------------------------

void menu_select_launch::draw_toolbar_icon(ui::icon which, float x0, float y0, rgb_t color)
{
	if (color.a())
	{
		s32 const pix_size(s32(std::ceil((std::max)(glyph_width() * target().width(), line_height() * target().height()))));
		container().add_quad(
				x0, y0, x0 + glyph_width(), y0 + line_height(),
				color, &ui().icons().texture(which, pix_size),
				PRIMFLAG_BLENDMODE(BLENDMODE_ALPHA) | PRIMFLAG_PACKABLE);
	}
}


//-------------------------------------------------
//  draw_row_glyphs - draw the signs at the right of a row of the list
//-------------------------------------------------

void menu_select_launch::draw_row_glyphs(int linenum, void *itemref, float text_y, rgb_t color, bool live)
{
	// whether the pointer is on a sign of the row, and may act on it: the sign then takes the colour of selected text
	int glyph(-1);
	bool const on_row(live && pointer_in_rect(m_primary_items_hbounds.first, text_y, m_primary_items_right, text_y + line_height()));
	if (on_row || ((pointer_action::MAIN_TRACK_GLYPH == m_pointer_action) && (linenum == m_clicked_line)))
	{
		float const x(pointer_location().first);
		if ((favorite_left() <= x) && (x < (favorite_left() + glyph_width())))
			glyph = 0;
		else if ((info_left() <= x) && (x < (info_left() + glyph_width())))
			glyph = 1;
	}

	// the star of the favourites is filled where the item is a favourite, in the colour of selected text, and faint
	// where it is not
	bool const favorite(item_is_favorite(itemref));
	rgb_t const faint(rgb_t(color).set_a(color.a() / 3));
	draw_toolbar_icon(
			favorite ? ui::icon::FAVORITE_SET : ui::icon::FAVORITE,
			favorite_left(), text_y,
			favorite ? ui().colors().selected_color() : ((live && (0 == glyph)) ? ui().colors().selected_color() : faint));

	// the sign of the information takes the colour of the row where there is information on the item, and is faint
	// where there is none
	if (2U < uintptr_t(itemref))
	{
		bool const found(item_has_info(itemref));
		draw_toolbar_icon(ui::icon::INFO, info_left(), text_y, (live && (1 == glyph)) ? ui().colors().selected_color() : (found ? color : faint));
	}
}


//-------------------------------------------------
//  draw icons
//-------------------------------------------------

void menu_select_launch::draw_icon(int linenum, void *selectedref, float x0, float y0)
{
	render_texture *const icon(get_icon_texture(linenum, selectedref));
	if (icon)
	{
		float const x1 = x0 + ud_arrow_width();
		float const y1 = y0 + line_height();
		container().add_quad(x0, y0, x1, y1, rgb_t::white(), icon, PRIMFLAG_BLENDMODE(BLENDMODE_ALPHA));
	};
}


//-------------------------------------------------
//  get title and search path for right panel
//-------------------------------------------------

std::string menu_select_launch::get_arts_searchpath()
{
	std::string searchstr;

	// get search path
	std::string addpath;
	if (m_image_view == SNAPSHOT_VIEW)
	{
		emu_options moptions;
		searchstr = machine().options().value(std::get<2>(ARTS_INFO[m_image_view]));
		addpath = moptions.value(std::get<2>(ARTS_INFO[m_image_view]));
	}
	else
	{
		ui_options moptions;
		searchstr = ui().options().value(std::get<2>(ARTS_INFO[m_image_view]));
		addpath = moptions.value(std::get<2>(ARTS_INFO[m_image_view]));
	}

	std::string tmp(searchstr);
	path_iterator path(tmp);
	path_iterator path_iter(addpath);
	std::string c_path, curpath;

	// iterate over path and add path for zipped formats
	while (path.next(curpath))
	{
		path_iter.reset();
		while (path_iter.next(c_path))
			searchstr.append(";").append(curpath).append(PATH_SEPARATOR).append(c_path);
	}

	return searchstr;
}


//-------------------------------------------------
//  handle UI input events for main menu
//-------------------------------------------------

bool menu_select_launch::handle_events(u32 flags, event &ev)
{
	// loop while we have interesting events
	bool stop(false), need_update(false), search_changed(false);
	ui_event local_menu_event;
	while (!stop && machine().ui_input().pop_event(&local_menu_event))
	{
		switch (local_menu_event.event_type)
		{
		// deal with pointer-like input (mouse, pen, touch, etc.)
		case ui_event::type::POINTER_UPDATE:
			{
				auto const [key, redraw] = handle_pointer_update(flags, local_menu_event);
				need_update = need_update || redraw;
				if (IPT_INVALID != key)
				{
					ev.iptkey = key;
					stop = true;
				}
			}
			break;

		// pointer left the normal way, possibly releasing buttons
		case ui_event::type::POINTER_LEAVE:
			{
				auto const [key, redraw] = handle_pointer_leave(flags, local_menu_event);
				need_update = need_update || redraw;
				if (IPT_INVALID != key)
				{
					ev.iptkey = key;
					stop = true;
				}
			}
			break;

		// pointer left in some abnormal way - cancel any associated actions
		case ui_event::type::POINTER_ABORT:
			{
				auto const [key, redraw] = handle_pointer_abort(flags, local_menu_event);
				need_update = need_update || redraw;
				if (IPT_INVALID != key)
				{
					ev.iptkey = key;
					stop = true;
				}
			}
			break;

		// caught scroll event
		case ui_event::type::MOUSE_WHEEL:
			if ((&target() == local_menu_event.target) && pointer_idle() && !m_ui_error)
			{
				// check whether it's over something scrollable
				float x, y;
				bool const hit(local_menu_event.target->map_point_container(local_menu_event.mouse_x, local_menu_event.mouse_y, container(), x, y));
				if (!hit)
				{
					m_wheel_movement = 0;
					break;
				}
				focused_menu hover;
				if ((x >= m_primary_items_hbounds.first) && (x < m_primary_items_hbounds.second) && (y >= m_primary_items_top) && (y < (m_primary_items_top + (float(m_primary_lines) * row_height()))))
				{
					hover = focused_menu::MAIN;
				}
				else if (show_left_panel() && (x >= m_left_items_hbounds.first) && (x < m_left_items_hbounds.second) && (y >= m_left_items_top) && (y < (m_left_items_top + (float(m_left_visible_lines) * m_left_row_height))))
				{
					hover = focused_menu::LEFT;
				}
				else if (show_right_panel() && (x >= m_right_content_hbounds.first) && (x < m_right_content_hbounds.second) && (y >= m_right_content_vbounds.first) && (y < m_right_content_vbounds.second))
				{
					hover = focused_menu::RIGHTBOTTOM;
				}
				else
				{
					m_wheel_movement = 0;
					break;
				}

				// clear out leftovers if it isn't the last thing to be scrolled
				if (hover != m_wheel_target)
					m_wheel_movement = 0;
				m_wheel_target = hover;

				// the value is scaled to 120 units per "click"
				m_wheel_movement += local_menu_event.zdelta * local_menu_event.num_lines;
				int const lines((m_wheel_movement + ((0 < local_menu_event.zdelta) ? 36 : -36)) / 120);
				if (!lines)
					break;
				m_wheel_movement -= lines * 120;

				switch (hover)
				{
				case focused_menu::MAIN:
					if (lines > 0)
					{
						if ((selected_index() >= m_available_items) || is_first_selected())
							break;
						stop = true;
						ev.iptkey = IPT_CUSTOM; // stop processing events so info can be rebuilt
						set_selected_index(selected_index() - lines);
						if (selected_index() < (top_line + 1))
							top_line -= lines;
					}
					else
					{
						if (selected_index() >= (m_available_items - 1))
							break;
						stop = true;
						ev.iptkey = IPT_CUSTOM; // stop processing events so info can be rebuilt
						set_selected_index(std::min(selected_index() - lines, m_available_items - 1));
						if (selected_index() >= (top_line + m_visible_lines - 1))
							top_line -= lines;
					}
					break;
				case focused_menu::LEFT:
					{
						m_left_visible_top = std::clamp(m_left_visible_top - lines, 0, m_left_item_count - m_left_visible_lines);
						m_filter_highlight = std::clamp(m_filter_highlight - lines, 0, m_left_item_count - 1);
					}
					break;
				case focused_menu::RIGHTBOTTOM:
					if (RP_INFOS == m_right_panel)
						m_topline_datsview -= lines;
					break;
				case focused_menu::RIGHTTOP:
					break; // never gets here
				}
			}
			break;

		// text input goes to the search field unless there's an error message displayed
		case ui_event::type::IME_CHAR:
			if (have_pointer() && !pointer_idle())
				break;

			if (exclusive_input_pressed(ev.iptkey, IPT_UI_FOCUS_NEXT, 0) || exclusive_input_pressed(ev.iptkey, IPT_UI_FOCUS_PREV, 0))
			{
				stop = true;
			}
			else if (m_ui_error)
			{
				ev.iptkey = IPT_CUSTOM;
				stop = true;
			}
			else if (accept_search())
			{
				if (input_character(m_search, local_menu_event.ch, uchar_is_printable))
					search_changed = true;
			}
			break;

		// ignore everything else
		default:
			break;
		}

		// need to update search before processing certain kinds of events, but others don't matter
		if (search_changed)
		{
			switch (machine().ui_input().peek_event_type())
			{
			case ui_event::type::MOUSE_WHEEL:
			case ui_event::type::POINTER_UPDATE:
			case ui_event::type::POINTER_LEAVE:
			case ui_event::type::POINTER_ABORT:
				stop = true;
				break;
			case ui_event::type::NONE:
			case ui_event::type::WINDOW_FOCUS:
			case ui_event::type::WINDOW_DEFOCUS:
			case ui_event::type::IME_CHAR:
				break;
			}
		}
	}

	//  deal with repeating info view arrows
	if (pointer_action::RIGHT_TRACK_ARROW == m_pointer_action)
	{
		float const left(m_clicked_line ? (m_right_content_hbounds.second - lr_border() - lr_arrow_width()) : (m_right_content_hbounds.first + lr_border()));
		float const right(m_clicked_line ? (m_right_content_hbounds.second - lr_border()) : (m_right_content_hbounds.first + lr_border() + lr_arrow_width()));
		if (pointer_in_rect(left, right_arrows_top(), right, right_arrows_bottom()))
		{
			if (std::chrono::steady_clock::now() >= m_scroll_repeat)
			{
				m_scroll_repeat += std::chrono::milliseconds(200);
				if (!(m_clicked_line ? next_right_panel_view() : previous_right_panel_view()).second)
					m_pointer_action = pointer_action::NONE;
				need_update = true;
			}
		}
	}

	// a pointer held on the track of a scrollbar keeps paging towards where it is
	need_update = repeat_scrollbar_click() || need_update;

	if (search_changed)
		reset(reset_options::SELECT_FIRST);

	return need_update;
}


//-------------------------------------------------
//  handle keys for main menu
//-------------------------------------------------

bool menu_select_launch::handle_keys(u32 flags, int &iptkey)
{
	// bail if no items
	if (item_count() == 0)
		return false;

	// if we hit select, return true or pop the stack, depending on the item
	if (exclusive_input_pressed(iptkey, IPT_UI_SELECT, 0))
	{
		if (m_ui_error)
		{
			// dismiss error
		}
		else if (m_focus == focused_menu::LEFT)
		{
			filter_selected(m_filter_highlight);
		}
		return false;
	}

	if (exclusive_input_pressed(iptkey, IPT_UI_BACK, 0))
	{
		if (m_ui_error)
		{
			// dismiss error
			return false;
		}
		else if (!is_special_main_menu() && m_search.empty())
		{
			// pop the stack if this isn't the root session menu
			stack_pop();
			return false;
		}
	}

	if (exclusive_input_pressed(iptkey, IPT_UI_CANCEL, 0))
	{
		if (m_ui_error)
		{
			// dismiss error
		}
		else if (!m_search.empty())
		{
			// escape pressed with non-empty search text clears it
			m_search.clear();
			reset(reset_options::REMEMBER_REF);
		}
		else if (is_special_main_menu())
		{
			// this is the root session menu, exit
			stack_pop();
			machine().schedule_exit();
		}
		return false;
	}

	// validate the current selection
	validate_selection(1);
	bool updated(false);

	// accept left/right keys as-is with repeat
	if (exclusive_input_pressed(iptkey, IPT_UI_LEFT, (flags & PROCESS_LR_REPEAT) ? 6 : 0))
	{
		if (m_ui_error)
		{
			// dismiss error
			return false;
		}
		else if (m_focus == focused_menu::RIGHTTOP)
		{
			// Swap the right panel and swallow it
			iptkey = IPT_INVALID;
			if (right_panel() != RP_IMAGES)
			{
				m_right_panel = RP_IMAGES;
				updated = true;
			}
		}
		else if (show_right_panel())
		{
			// Swap the right panel page and swallow it
			if (right_panel() == RP_IMAGES)
			{
				iptkey = IPT_INVALID;
				if (previous_image_view().first)
					updated = true;
			}
			else if (right_panel() == RP_INFOS)
			{
				iptkey = IPT_INVALID;
				if (previous_info_view().first)
					updated = true;
			}
		}
	}

	// swallow left/right keys if they are not appropriate
	if (exclusive_input_pressed(iptkey, IPT_UI_RIGHT, (flags & PROCESS_LR_REPEAT) ? 6 : 0))
	{
		if (m_ui_error)
		{
			// dismiss error
			return false;
		}
		else if (m_focus == focused_menu::RIGHTTOP)
		{
			// Swap the right panel and swallow it
			iptkey = IPT_INVALID;
			if (right_panel() != RP_INFOS)
			{
				m_right_panel = RP_INFOS;
				updated = true;
			}
		}
		else if (show_right_panel())
		{
			// Swap the right panel page and swallow it
			if (right_panel() == RP_IMAGES)
			{
				iptkey = IPT_INVALID;
				if (next_image_view().first)
					updated = true;
			}
			else if (right_panel() == RP_INFOS)
			{
				iptkey = IPT_INVALID;
				if (next_info_view().first)
					updated = true;
			}
		}
	}

	// up backs up by one item
	if (exclusive_input_pressed(iptkey, IPT_UI_UP, 6))
	{
		if (m_focus == focused_menu::LEFT)
		{
			// swallow it
			iptkey = IPT_INVALID;
			if (m_filter_highlight)
			{
				--m_filter_highlight;
				updated = true;
			}
		}
		else if ((m_focus == focused_menu::RIGHTTOP) || (m_focus == focused_menu::RIGHTBOTTOM))
		{
			// swallow it
			iptkey = IPT_INVALID;
			if (m_topline_datsview)
			{
				m_topline_datsview--;
				updated = true;
			}
		}
		else if (selected_index() == m_available_items + 1 || is_first_selected() || m_ui_error)
		{
			return updated;
		}
		else
		{
			set_selected_index(selected_index() - 1);
			if (selected_index() == top_line && top_line != 0)
				top_line--;
		}
	}

	// down advances by one item
	if (exclusive_input_pressed(iptkey, IPT_UI_DOWN, 6))
	{
		if (m_focus == focused_menu::LEFT)
		{
			// swallow it
			iptkey = IPT_INVALID;
			if ((m_left_item_count - 1) > m_filter_highlight)
			{
				++m_filter_highlight;
				updated = true;
			}
		}
		else if ((m_focus == focused_menu::RIGHTTOP) || (m_focus == focused_menu::RIGHTBOTTOM))
		{
			// swallow it
			iptkey = IPT_INVALID;
			updated = true;
			m_topline_datsview++;
		}
		else if (is_last_selected() || selected_index() == m_available_items - 1 || m_ui_error)
		{
			return updated;
		}
		else
		{
			set_selected_index(selected_index() + 1);
			if ((selected_index() == (top_line + m_visible_lines - 1)) && ((top_line + m_visible_lines) < m_available_items))
				top_line++;
		}
	}

	if (exclusive_input_pressed(iptkey, IPT_UI_PAGE_UP, 6))
	{
		if (m_focus == focused_menu::LEFT)
		{
			// Filters - swallow it
			iptkey = IPT_INVALID;
			if (!left_at_top())
			{
				updated = true;
				m_left_visible_top -= std::min(std::max(m_left_visible_lines - 1, 1), m_left_visible_top);
				m_filter_highlight = std::min(m_left_visible_top + m_left_visible_lines - 2, m_filter_highlight);
			}
		}
		else if ((m_focus == focused_menu::RIGHTTOP) || (m_focus == focused_menu::RIGHTBOTTOM))
		{
			// Infos - swallow it
			iptkey = IPT_INVALID;
			updated = true;
			m_topline_datsview -= std::max(m_right_visible_lines - 1, 1);
		}
		else if (selected_index() < m_available_items && !m_ui_error)
		{
			set_selected_index(std::max(selected_index() - m_visible_lines, 0));

			top_line -= m_visible_lines;
		}
	}

	if (exclusive_input_pressed(iptkey, IPT_UI_PAGE_DOWN, 6))
	{
		if (m_focus == focused_menu::LEFT)
		{
			// Filters - swallow it
			iptkey = IPT_INVALID;
			if (!left_at_bottom())
			{
				updated = true;
				m_left_visible_top += std::min(std::max(m_left_visible_lines - 1, 1), m_left_item_count - m_left_visible_lines - m_left_visible_top);
				m_filter_highlight = std::max(m_left_visible_top + 1, m_filter_highlight);
			}
		}
		else if ((m_focus == focused_menu::RIGHTTOP) || (m_focus == focused_menu::RIGHTBOTTOM))
		{
			// Infos - swallow it
			iptkey = IPT_INVALID;
			updated = true;
			m_topline_datsview += std::max(m_right_visible_lines - 1, 1);
		}
		else if (selected_index() < m_available_items && !m_ui_error)
		{
			set_selected_index(std::min(selected_index() + m_visible_lines - 2 + (selected_index() == 0), m_available_items - 1));

			top_line += m_visible_lines - 2;
		}
	}

	// home goes to the start
	if (exclusive_input_pressed(iptkey, IPT_UI_HOME, 0))
	{
		if (m_focus == focused_menu::LEFT)
		{
			// Filters - swallow it
			iptkey = IPT_INVALID;
			if (m_filter_highlight)
			{
				updated = true;
				m_left_visible_top = 0;
				m_filter_highlight = 0;
			}
		}
		else if ((m_focus == focused_menu::RIGHTTOP) || (m_focus == focused_menu::RIGHTBOTTOM))
		{
			// Infos - swallow it
			iptkey = IPT_INVALID;
			if (m_topline_datsview)
				updated = true;
			m_topline_datsview = 0;
		}
		else if (selected_index() < m_available_items && !m_ui_error)
		{
			select_first_item();
		}
	}

	// end goes to the last
	if (exclusive_input_pressed(iptkey, IPT_UI_END, 0))
	{
		if (m_focus == focused_menu::LEFT)
		{
			// Filters - swallow it
			iptkey = IPT_INVALID;
			if ((m_left_item_count - 1) != m_filter_highlight)
			{
				updated = true;
				if (!left_at_bottom())
					m_left_visible_top = m_left_item_count - m_left_visible_lines;
				m_filter_highlight = m_left_item_count - 1;
			}
		}
		else if ((m_focus == focused_menu::RIGHTTOP) || (m_focus == focused_menu::RIGHTBOTTOM))
		{
			// Infos - swallow it
			iptkey = IPT_INVALID;
			updated = true;
			m_topline_datsview = m_total_lines;
		}
		else if (selected_index() < m_available_items && !m_ui_error)
		{
			set_selected_index(top_line = m_available_items - 1);
		}
	}

	// focus next rotates throw targets forward
	if (exclusive_input_pressed(iptkey, IPT_UI_FOCUS_NEXT, 12))
	{
		if (!m_ui_error)
		{
			rotate_focus(1);
			updated = true;
		}
	}

	// focus next rotates throw targets forward
	if (exclusive_input_pressed(iptkey, IPT_UI_FOCUS_PREV, 12))
	{
		if (!m_ui_error)
		{
			rotate_focus(-1);
			updated = true;
		}
	}

	// handle a toggle cheats request
	if (!m_ui_error && machine().ui_input().pressed_repeat(IPT_UI_TOGGLE_CHEAT, 0))
		mame_machine_manager::instance()->cheat().set_enable(!mame_machine_manager::instance()->cheat().enabled(), true);

	// handle pasting text into the search
	if (exclusive_input_pressed(iptkey, IPT_UI_PASTE, 0))
	{
		if (!m_ui_error && accept_search())
		{
			if (paste_text(m_search, uchar_is_printable))
				reset(reset_options::SELECT_FIRST);
		}
	}

	// see if any other UI keys are pressed
	if (iptkey == IPT_INVALID)
	{
		for (int code = IPT_UI_FIRST + 1; code < IPT_UI_LAST; code++)
		{
			if (m_ui_error)
				continue;

			switch (code)
			{
			case IPT_UI_FOCUS_NEXT:
			case IPT_UI_FOCUS_PREV:
			case IPT_UI_PAUSE:
				continue;
			}

			if (exclusive_input_pressed(iptkey, code, 0))
				break;
		}
	}
	return updated;
}


//-------------------------------------------------
//  handle pointer input for main menu
//-------------------------------------------------

pointer_result menu_select_launch::custom_pointer_updated(bool changed, ui_event const &uievt)
{
	if (ui_event::type::POINTER_ABORT == uievt.event_type)
		return std::make_tuple(IPT_INVALID, false, false);

	// if nothing's happening, check for clicks
	if (pointer_idle())
	{
		if ((uievt.pointer_pressed & 0x01) && !(uievt.pointer_buttons & ~u32(0x01)))
			return handle_primary_down(changed, uievt);
		else if ((uievt.pointer_pressed & 0x02) && !(uievt.pointer_buttons & ~u32(0x02)))
			return handle_right_down(changed, uievt);
		else if ((uievt.pointer_pressed & 0x04) && !(uievt.pointer_buttons & ~u32(0x04)))
			return handle_middle_down(changed, uievt);
		else
			return std::make_tuple(IPT_INVALID, false, false);
	}

	// handle in-progress actions
	switch (m_pointer_action)
	{
	case pointer_action::NONE:
		break;
	case pointer_action::MAIN_TRACK_LINE:
		return update_main_track_line(changed, uievt);
	case pointer_action::MAIN_TRACK_GLYPH:
		return update_main_track_glyph(changed, uievt);
	case pointer_action::MAIN_TRACK_RBUTTON:
		return update_main_track_rbutton(changed, uievt);
	case pointer_action::MAIN_DRAG:
		return update_main_drag(changed, uievt);
	case pointer_action::LEFT_TRACK_LINE:
		return update_left_track_line(changed, uievt);
	case pointer_action::LEFT_DRAG:
		return update_left_drag(changed, uievt);
	case pointer_action::RIGHT_TRACK_TAB:
		return update_right_track_tab(changed, uievt);
	case pointer_action::RIGHT_TRACK_ARROW:
		return update_right_track_arrow(changed, uievt);
	case pointer_action::RIGHT_SWITCH:
		return update_right_switch(changed, uievt);
	case pointer_action::RIGHT_DRAG:
		return update_right_drag(changed, uievt);
	case pointer_action::TOOLBAR_TRACK:
		return update_toolbar_track(changed, uievt);
	}
	return std::make_tuple(IPT_INVALID, false, false);
}


//-------------------------------------------------
//  handle primary click
//-------------------------------------------------

pointer_result menu_select_launch::handle_primary_down(bool changed, ui_event const &uievt)
{
	if (m_ui_error)
	{
		m_ui_error = false;
		m_error_text.clear();
		return std::make_tuple(IPT_INVALID, true, true);
	}

	auto const [x, y] = pointer_location();

	// check main item list
	if ((x >= m_primary_items_hbounds.first) && (x < m_primary_items_hbounds.second) && (y > m_primary_items_top))
	{
		int const line((y - m_primary_items_top) / row_height());
		if (line < (m_primary_lines + m_skip_main_items))
		{
			// a sign of a row takes the press of its own: the star in front of its text, or the sign of its information
			// at its end
			int glyph(-1);
			if ((m_primary_lines > line) && is_selectable(item(top_line + line)))
			{
				void *const itemref(item(top_line + line).ref());
				if (2U < uintptr_t(itemref))
				{
					if ((favorite_left() <= x) && (x < (favorite_left() + glyph_width())))
						glyph = 0;
					else if ((info_left() <= x) && (x < (info_left() + glyph_width())))
						glyph = 1;
				}
			}
			if (0 <= glyph)
			{
				m_pointer_action = pointer_action::MAIN_TRACK_GLYPH;
				m_base_pointer = m_last_pointer = std::make_pair(x, y);
				m_clicked_line = line;
				m_clicked_glyph = glyph;
				return std::make_tuple(IPT_INVALID, true, true);
			}
			m_pointer_action = pointer_action::MAIN_TRACK_LINE;
			m_base_pointer = m_last_pointer = std::make_pair(x, y);
			m_clicked_line = line;
			return std::make_tuple(IPT_INVALID, true, true);
		}
	}

	// check filter list
	if (show_left_panel() && (x >= m_left_items_hbounds.first) && (x < m_left_items_hbounds.second) && (y >= m_left_items_top))
	{
		int const line((y - m_left_items_top) / m_left_row_height);
		if (line < m_left_visible_lines)
		{
			m_pointer_action = pointer_action::LEFT_TRACK_LINE;
			m_base_pointer = m_last_pointer = std::make_pair(x, y);
			m_clicked_line = line;
			return std::make_tuple(IPT_INVALID, true, true);
		}
	}

	// check right panel content
	if (show_right_panel())
	{
		// check right tabs
		if ((x >= right_panel_left()) && (x < right_panel_right()) && (y >= m_primary_vbounds.first) && (y < m_right_tabs_bottom))
		{
			int const tab((x - right_panel_left()) / right_tab_width());
			if (tab != m_right_panel)
			{
				m_pointer_action = pointer_action::RIGHT_TRACK_TAB;
				m_clicked_line = tab;
			}
			return std::make_tuple(IPT_INVALID, true, pointer_action::NONE != m_pointer_action);
		}

		if ((x >= m_right_content_hbounds.first) && (x < m_right_content_hbounds.second))
		{
			// check right panel heading arrows
			if ((ui_event::pointer::TOUCH != uievt.pointer_type) && (y >= right_arrows_top()) && (y < right_arrows_bottom()))
			{
				if ((x >= (m_right_content_hbounds.first + lr_border())) && (x < (m_right_content_hbounds.first + lr_border() + lr_arrow_width())))
				{
					auto const [updated, notend] = previous_right_panel_view();
					if (notend)
					{
						m_pointer_action = pointer_action::RIGHT_TRACK_ARROW;
						m_scroll_repeat = std::chrono::steady_clock::now() + std::chrono::milliseconds(600);
						m_base_pointer = m_last_pointer = std::make_pair(x, y);
						m_clicked_line = 0;
					}
					return std::make_tuple(IPT_INVALID, true, updated);
				}
				else if ((x >= (m_right_content_hbounds.second - lr_border() - lr_arrow_width())) && (x < (m_right_content_hbounds.second - lr_border())))
				{
					auto const [updated, notend] = next_right_panel_view();
					if (notend)
					{
						m_pointer_action = pointer_action::RIGHT_TRACK_ARROW;
						m_scroll_repeat = std::chrono::steady_clock::now() + std::chrono::milliseconds(600);
						m_base_pointer = m_last_pointer = std::make_pair(x, y);
						m_clicked_line = 1;
					}
					return std::make_tuple(IPT_INVALID, true, updated);
				}
			}

			// check right panel heading touch swipe
			if ((ui_event::pointer::TOUCH == uievt.pointer_type) && (y >= m_right_heading_top) && (y < (m_right_heading_top + line_height())))
			{
				m_pointer_action = pointer_action::RIGHT_SWITCH;
				m_base_pointer = m_last_pointer = std::make_pair(x, y);
				m_clicked_line = 0;
				if (right_panel() == RP_IMAGES)
				{
					m_clicked_line = m_image_view;
				}
				else if (right_panel() == RP_INFOS)
				{
					ui_software_info const *software;
					ui_system_info const *system;
					get_selection(software, system);
					if (software && !software->startempty)
						m_clicked_line = ui_globals::cur_sw_dats_view;
					else if (system || (software && software->driver))
						m_clicked_line = ui_globals::curdats_view;
				}
				return std::make_tuple(IPT_INVALID, true, true);
			}

			if ((RP_INFOS == m_right_panel) && (ui_event::pointer::TOUCH == uievt.pointer_type) && (y >= m_right_content_vbounds.first) && (y < (m_right_content_vbounds.first + (float(m_right_visible_lines) * m_right_row_height))))
			{
				m_base_pointer = m_last_pointer = std::make_pair(x, y);
				m_pointer_action = pointer_action::RIGHT_DRAG;
				m_clicked_line = m_topline_datsview;
				return std::make_tuple(IPT_INVALID, true, false);
			}
		}
	}

	// check toolbar
	int button(0);
	if (toolbar_button_at(x, y, button))
	{
		m_pointer_action = pointer_action::TOOLBAR_TRACK;
		m_clicked_line = button;
		return std::make_tuple(IPT_INVALID, true, true);
	}

	return std::make_tuple(IPT_INVALID, false, false);
}


//-------------------------------------------------
//  handle right click
//-------------------------------------------------

pointer_result menu_select_launch::handle_right_down(bool changed, ui_event const &uievt)
{
	if (m_ui_error)
		return std::make_tuple(IPT_INVALID, false, false);

	// check main item list
	auto const [x, y] = pointer_location();
	if ((x >= m_primary_items_hbounds.first) && (x < m_primary_items_hbounds.second) && (y > m_primary_items_top))
	{
		int const line((y - m_primary_items_top) / row_height());
		if (line < m_primary_lines)
		{
			m_pointer_action = pointer_action::MAIN_TRACK_RBUTTON;
			m_base_pointer = m_last_pointer = std::make_pair(x, y);
			m_clicked_line = line;
			return std::make_tuple(IPT_INVALID, true, true);
		}
	}

	return std::make_tuple(IPT_INVALID, false, false);
}


//-------------------------------------------------
//  handle middle click
//-------------------------------------------------

pointer_result menu_select_launch::handle_middle_down(bool changed, ui_event const &uievt)
{
	if (m_ui_error)
		return std::make_tuple(IPT_INVALID, false, false);

	auto const [x, y] = pointer_location();
	if ((y >= m_primary_vbounds.first) && (y < m_primary_vbounds.second))
	{
		if ((x >= main_panel_left()) && (x < main_panel_right()))
		{
			// main list
			if (m_skip_main_items && (y >= (m_primary_items_top + ((float(m_primary_lines) + ((item(m_available_items).type() == menu_item_type::SEPARATOR) ? 0.5F : 0.0F)) * row_height()))))
			{
				if (selected_index() < m_available_items)
				{
					m_prev_selected = get_selection_ref();
					set_selected_index(m_available_items + 1);
				}
			}
			else
			{
				if ((get_focus() != focused_menu::MAIN) || (selected_index() > m_available_items))
					select_prev();
			}
			set_focus(focused_menu::MAIN);
		}
		else if ((x >= left_panel_left()) && (x < left_panel_right()))
		{
			// left panel
			assert(show_left_panel());
			if ((get_focus() == focused_menu::MAIN) && (selected_index() < m_available_items))
				m_prev_selected = get_selection_ref();
			set_focus(focused_menu::LEFT);
			return std::make_tuple(IPT_INVALID, true, true);
		}
		else if ((x >= right_panel_left()) && (x < right_panel_right()))
		{
			// right panel
			assert(show_right_panel());
			if ((get_focus() == focused_menu::MAIN) && (selected_index() < m_available_items))
				m_prev_selected = get_selection_ref();
			set_focus((y < m_right_tabs_bottom) ? focused_menu::RIGHTTOP : focused_menu::RIGHTBOTTOM);
			return std::make_tuple(IPT_INVALID, true, true);
		}
	}

	return std::make_tuple(IPT_INVALID, false, false);
}


//-------------------------------------------------
//  track click on main item
//-------------------------------------------------

pointer_result menu_select_launch::update_main_track_line(bool changed, ui_event const &uievt)
{
	auto const [x, y] = pointer_location();
	float const itemtop(m_primary_items_top + (float(m_clicked_line) * row_height()));
	float const itembottom(m_primary_items_top + (float(m_clicked_line + 1) * row_height()));
	int key(IPT_INVALID);

	// check for conversion to touch scroll
	if (ui_event::pointer::TOUCH == uievt.pointer_type)
	{
		auto const [h, v] = check_drag_conversion(x, y, m_base_pointer.first, m_base_pointer.second, row_height());
		if (h || (v && (m_clicked_line >= m_primary_lines)))
		{
			m_pointer_action = pointer_action::NONE;
			return std::make_tuple(IPT_INVALID, false, true);
		}
		else if (v)
		{
			m_pointer_action = pointer_action::MAIN_DRAG;
			m_last_pointer = m_base_pointer;
			m_clicked_line = top_line;
			return update_main_drag(changed, uievt);
		}
	}

	// check to see if they released over the item
	if (uievt.pointer_released & 0x01)
	{
		m_pointer_action = pointer_action::NONE;
		if ((0 < uievt.pointer_clicks) || ((x >= m_primary_items_hbounds.first) && (x < m_primary_items_hbounds.second) && (y >= itemtop) && (y < itembottom)))
		{
			if (m_clicked_line < m_visible_lines)
			{
				// systems or software items are always selectable
				if (2 == uievt.pointer_clicks)
					key = IPT_UI_SELECT;
				else if (selected_index() != (m_clicked_line + top_line))
					key = IPT_CUSTOM;
				set_selected_index(m_clicked_line + top_line);
				set_focus(focused_menu::MAIN);
			}
			else if ((m_clicked_line >= m_primary_lines) && (m_clicked_line < (m_primary_lines + m_skip_main_items)))
			{
				// need to ensure this is a selectable item
				int const itemnum(m_available_items + m_clicked_line - m_primary_lines);
				if (is_selectable(item(itemnum)))
				{
					if (selected_index() < m_available_items)
						m_prev_selected = get_selection_ref();
					set_selected_index(itemnum);
					set_focus(focused_menu::MAIN);
					if (2 == uievt.pointer_clicks)
						key = IPT_UI_SELECT;
				}
			}
		}
		return std::make_tuple(key, false, true);
	}

	// stop tracking if the primary button is released or another button is pressed
	if ((uievt.pointer_released & 0x01) || (uievt.pointer_pressed & ~u32(0x01)))
		m_pointer_action = pointer_action::NONE;
	if (pointer_action::NONE != m_pointer_action)
		m_last_pointer = std::make_pair(x, y);
	return std::make_tuple(key, pointer_action::NONE != m_pointer_action, false);
}


//-------------------------------------------------
//  update_main_track_glyph - track the click on a sign at the right of a row of the list
//-------------------------------------------------

pointer_result menu_select_launch::update_main_track_glyph(bool changed, ui_event const &uievt)
{
	auto const [x, y] = pointer_location();

	if (ui_event::pointer::TOUCH == uievt.pointer_type)
	{
		auto const [h, v] = check_drag_conversion(x, y, m_base_pointer.first, m_base_pointer.second, row_height());
		if (h || v)
		{
			m_pointer_action = pointer_action::NONE;
			return std::make_tuple(IPT_INVALID, false, true);
		}
	}

	// the sign acts when the press is released on it: it selects its row, as a press on the row would, and then takes
	// the key of what it stands for
	if (uievt.pointer_released & 0x01)
	{
		m_pointer_action = pointer_action::NONE;
		float const row_top(m_primary_items_top + (float(m_clicked_line) * row_height()));
		float const sign_left((0 == m_clicked_glyph) ? favorite_left() : info_left());
		if ((m_clicked_line < m_visible_lines)
				&& (x >= sign_left) && (x < (sign_left + glyph_width()))
				&& (y >= row_top) && (y < (row_top + row_height())))
		{
			set_selected_index(m_clicked_line + top_line);
			set_focus(focused_menu::MAIN);
			return std::make_tuple((0 == m_clicked_glyph) ? IPT_UI_FAVORITES : IPT_UI_DATS, false, true);
		}
		return std::make_tuple(IPT_INVALID, false, true);
	}

	// stop tracking if another button is pressed
	if (uievt.pointer_pressed & ~u32(0x01))
		m_pointer_action = pointer_action::NONE;
	return std::make_tuple(IPT_INVALID, pointer_action::NONE != m_pointer_action, false);
}

//-------------------------------------------------
//  track right click
//-------------------------------------------------

pointer_result menu_select_launch::update_main_track_rbutton(bool changed, ui_event const &uievt)
{
	// see if it was released inside the line
	if (uievt.pointer_released & 0x02)
	{
		m_pointer_action = pointer_action::NONE;
		auto const [x, y] = pointer_location();
		float const linetop(m_primary_items_top + (float(m_clicked_line) * row_height()));
		float const linebottom(m_primary_items_top + (float(m_clicked_line + 1) * row_height()));
		if ((x >= m_primary_items_hbounds.first) && (x < m_primary_items_hbounds.second) && (y >= linetop) && (y < linebottom))
		{
			show_config_menu(m_clicked_line + top_line);
			return std::make_tuple(IPT_CUSTOM, false, false); // return IPT_CUSTOM to stop processing events
		}
	}

	// stop tracking if another button is pressed
	if (uievt.pointer_pressed & ~u32(0x02))
		m_pointer_action = pointer_action::NONE;
	return std::make_tuple(IPT_INVALID, pointer_action::NONE != m_pointer_action, pointer_action::MAIN_TRACK_RBUTTON != m_pointer_action);
}


//-------------------------------------------------
//  track main touch drag scroll
//-------------------------------------------------

pointer_result menu_select_launch::update_main_drag(bool changed, ui_event const &uievt)
{
	auto const newtop(drag_scroll(
			pointer_location().second, m_base_pointer.second, m_last_pointer.second, -row_height(),
			m_clicked_line, 0, m_available_items - m_primary_lines));
	bool const moved(newtop != top_line);
	int key(IPT_INVALID);
	if (moved)
	{
		// scroll and move the selection if necessary to keep it in the visible range
		top_line = newtop;
		if (main_force_visible_selection())
			key = IPT_CUSTOM;
	}

	// stop tracking if the primary button is released or another button is pressed
	if ((uievt.pointer_released & 0x01) || (uievt.pointer_pressed & ~u32(0x01)))
		m_pointer_action = pointer_action::NONE;
	return std::make_tuple(key, pointer_action::NONE != m_pointer_action, moved);
}


//-------------------------------------------------
//  track click on left panel item
//-------------------------------------------------

pointer_result menu_select_launch::update_left_track_line(bool changed, ui_event const &uievt)
{
	auto const [x, y] = pointer_location();
	float const itemtop(m_left_items_top + (float(m_clicked_line) * m_left_row_height));
	float const itembottom(m_left_items_top + (float(m_clicked_line + 1) * m_left_row_height));

	// check for conversion to touch scroll
	if (ui_event::pointer::TOUCH == uievt.pointer_type)
	{
		auto const [h, v] = check_drag_conversion(x, y, m_base_pointer.first, m_base_pointer.second, m_info_line_height);
		if (h)
		{
			m_pointer_action = pointer_action::NONE;
			return std::make_tuple(IPT_INVALID, false, true);
		}
		else if (v)
		{
			m_pointer_action = pointer_action::LEFT_DRAG;
			m_last_pointer = m_base_pointer;
			m_clicked_line = m_left_visible_top;
			return update_left_drag(changed, uievt);
		}
	}

	// this is a filter - check to see if they released over the item
	if ((uievt.pointer_released & 0x01) && (x >= m_left_items_hbounds.first) && (x < m_left_items_hbounds.second) && (y >= itemtop) && (y < itembottom))
	{
		m_pointer_action = pointer_action::NONE;
		filter_selected(m_left_visible_top + m_clicked_line);
		return std::make_tuple(IPT_CUSTOM, false, true);
	}

	// stop tracking if the primary button is released or another button is pressed
	if ((uievt.pointer_released & 0x01) || (uievt.pointer_pressed & ~u32(0x01)))
		m_pointer_action = pointer_action::NONE;
	if (pointer_action::NONE != m_pointer_action)
		m_last_pointer = std::make_pair(x, y);
	return std::make_tuple(IPT_INVALID, pointer_action::NONE != m_pointer_action, false);
}


//-------------------------------------------------
//  track left panel touch drag scroll
//-------------------------------------------------

pointer_result menu_select_launch::update_left_drag(bool changed, ui_event const &uievt)
{
	auto const newtop(drag_scroll(
			pointer_location().second, m_base_pointer.second, m_last_pointer.second, -m_left_row_height,
			m_clicked_line, 0, m_left_item_count - m_left_visible_lines));
	bool const moved(newtop != m_left_visible_top);
	if (moved)
	{
		// scroll and move the highlight if necessary to keep it in the visible range
		m_left_visible_top = newtop;
		int const first(newtop ? (newtop + 1) : 0);
		int const last(newtop + m_left_visible_lines - (left_at_bottom() ? 1 : 2));
		m_filter_highlight = std::clamp(m_filter_highlight, first, last);
	}

	// stop tracking if the primary button is released or another button is pressed
	if ((uievt.pointer_released & 0x01) || (uievt.pointer_pressed & ~u32(0x01)))
		m_pointer_action = pointer_action::NONE;
	return std::make_tuple(IPT_INVALID, pointer_action::NONE != m_pointer_action, moved);
}


//-------------------------------------------------
//  track click on right panel tab
//-------------------------------------------------

pointer_result menu_select_launch::update_right_track_tab(bool changed, ui_event const &uievt)
{
	// see if it was released inside the tab
	if (uievt.pointer_released & 0x01)
	{
		m_pointer_action = pointer_action::NONE;
		auto const [x, y] = pointer_location();
		float const left(right_panel_left() + (float(m_clicked_line) * right_tab_width()));
		float const right(right_panel_left() + (float(m_clicked_line + 1) * right_tab_width()));
		if ((x >= left) && (x < right) && (y >= m_primary_vbounds.first) && (y < m_right_tabs_bottom))
		{
			m_right_panel = m_clicked_line;
			return std::make_tuple(IPT_CUSTOM, false, true);
		}
	}

	// stop tracking if another button is pressed
	if (uievt.pointer_pressed & ~u32(0x01))
		m_pointer_action = pointer_action::NONE;
	return std::make_tuple(IPT_INVALID, pointer_action::NONE != m_pointer_action, pointer_action::RIGHT_TRACK_TAB != m_pointer_action);
}


//-------------------------------------------------
//  track right panel heading left/right arrows
//-------------------------------------------------

pointer_result menu_select_launch::update_right_track_arrow(bool changed, ui_event const &uievt)
{
	auto const [x, y] = pointer_location();
	float const left(m_clicked_line ? (m_right_content_hbounds.second - lr_border() - lr_arrow_width()) : (m_right_content_hbounds.first + lr_border()));
	float const right(m_clicked_line ? (m_right_content_hbounds.second - lr_border()) : (m_right_content_hbounds.first + lr_border() + lr_arrow_width()));

	// check for reentry
	bool redraw(false);
	bool const reentered(reentered_rect(m_last_pointer.first, m_last_pointer.second, x, y, left, right_arrows_top(), right, right_arrows_bottom()));
	if (reentered)
	{
		auto const now(std::chrono::steady_clock::now());
		if (now >= m_scroll_repeat)
		{
			m_scroll_repeat = std::chrono::steady_clock::now() + std::chrono::milliseconds(200);
			bool notend;
			std::tie(redraw, notend) = m_clicked_line ? next_right_panel_view() : previous_right_panel_view();
			if (!notend)
				m_pointer_action = pointer_action::NONE;
		}
	}

	// stop tracking if the primary button is released or another button is pressed
	if ((uievt.pointer_released & 0x01) || (uievt.pointer_pressed & ~u32(0x01)))
		m_pointer_action = pointer_action::NONE;
	if (pointer_action::NONE != m_pointer_action)
		m_last_pointer = std::make_pair(x, y);
	return std::make_tuple(IPT_INVALID, pointer_action::NONE != m_pointer_action, redraw);
}


//-------------------------------------------------
//  track panel heading touch drag switch
//-------------------------------------------------

pointer_result menu_select_launch::update_right_switch(bool changed, ui_event const &uievt)
{
	// get new page
	ui_software_info const *software;
	ui_system_info const *system;
	get_selection(software, system);
	int const min((RP_IMAGES == m_right_panel) ? FIRST_VIEW : 0);
	int const max(
			(RP_IMAGES == m_right_panel) ? LAST_VIEW :
			(software && !software->startempty) ? (ui_globals::cur_sw_dats_total - 1) :
			(system || (software && software->driver)) ? (ui_globals::curdats_total - 1) :
			0);
	auto const newpage(drag_scroll(
			pointer_location().first, m_base_pointer.first, m_last_pointer.first, 0.125F * (m_right_content_hbounds.first - m_right_content_hbounds.second),
			m_clicked_line, min, max));

	// switch page
	u8 dummy(newpage);
	u8 &current(
			(RP_IMAGES == m_right_panel) ? m_image_view :
			(software && !software->startempty) ? ui_globals::cur_sw_dats_view :
			(system || (software && software->driver)) ? ui_globals::curdats_view :
			dummy);
	bool const redraw(newpage != current);
	if (redraw)
	{
		current = newpage;
		if (RP_IMAGES == m_right_panel)
			set_switch_image();
		else
			m_topline_datsview = 0;
	}

	// stop tracking if the primary button is released or another button is pressed
	if ((uievt.pointer_released & 0x01) || (uievt.pointer_pressed & ~u32(0x01)))
		m_pointer_action = pointer_action::NONE;
	return std::make_tuple(IPT_INVALID, pointer_action::NONE != m_pointer_action, redraw);
}


//-------------------------------------------------
//  track right panel touch drag scroll
//-------------------------------------------------

pointer_result menu_select_launch::update_right_drag(bool changed, ui_event const &uievt)
{
	auto const newtop(drag_scroll(
			pointer_location().second, m_base_pointer.second, m_last_pointer.second, -m_right_row_height,
			m_clicked_line, 0, m_total_lines - m_right_visible_lines));
	bool const moved(newtop != m_topline_datsview);
	m_topline_datsview = newtop;

	// stop tracking if the primary button is released or another button is pressed
	if ((uievt.pointer_released & 0x01) || (uievt.pointer_pressed & ~u32(0x01)))
		m_pointer_action = pointer_action::NONE;
	return std::make_tuple(IPT_INVALID, pointer_action::NONE != m_pointer_action, moved);
}


//-------------------------------------------------
//  track click on toolbar button
//-------------------------------------------------

pointer_result menu_select_launch::update_toolbar_track(bool changed, ui_event const &uievt)
{
	// see if it was released inside the button
	if (uievt.pointer_released & 0x01)
	{
		m_pointer_action = pointer_action::NONE;
		auto const [x, y] = pointer_location();
		int released_on(TOOLBAR_BACKTRACK);
		if (toolbar_button_at(x, y, released_on) && (m_clicked_line == released_on))
		{
			if (TOOLBAR_BACKTRACK == m_clicked_line)
			{
				// backtrack button
				stack_pop();
				if (is_special_main_menu())
					machine().schedule_exit();
				return std::make_tuple(IPT_UI_BACK, false, true);
			}
			else if (0 > m_clicked_line)
			{
				// the buttons that show and hide the panels
				switch (m_clicked_line)
				{
				case TOOLBAR_LEFT_PANEL:   toggle_left_panel();   break;
				case TOOLBAR_BOTTOM_PANEL: toggle_bottom_panel(); break;
				default:                   toggle_right_panel();  break;
				}
				return std::make_tuple(IPT_CUSTOM, false, true);
			}
			else
			{
				// main buttons
				auto const *const toolbar_bitmaps(m_is_swlist ? SW_TOOLBAR_BITMAPS.data() : SYS_TOOLBAR_BITMAPS.data());
				auto const [bitmap, action, need_selection] = toolbar_bitmaps[m_clicked_line];
				switch (action)
				{
				case IPT_UI_EXPORT:
					inkey_export();
					break;
				case IPT_UI_DATS:
					inkey_dats();
					break;
				default:
					return std::make_tuple(action, false, true);
				}
				return std::make_tuple(IPT_CUSTOM, false, true);
			}
		}
	}

	// stop tracking if another button is pressed
	if (uievt.pointer_pressed & ~u32(0x01))
		m_pointer_action = pointer_action::NONE;
	return std::make_tuple(IPT_INVALID, pointer_action::NONE != m_pointer_action, pointer_action::TOOLBAR_TRACK != m_pointer_action);
}


//-------------------------------------------------
//  move selection to visible range
//-------------------------------------------------

bool menu_select_launch::main_force_visible_selection()
{
	int const first(top_line);
	int const last((std::min)(top_line + m_visible_lines, m_available_items) - 1);
	if (selected_index() < m_available_items)
	{
		int const restricted(std::clamp(selected_index(), first, last));
		if (selected_index() != restricted)
		{
			set_selected_index(restricted);
			return true;
		}
	}
	else if (m_prev_selected)
	{
		int selection(0);
		while ((m_available_items > selection) && (item(selection).ref() != m_prev_selected))
			++selection;
		auto const ref(item(std::clamp(selection, first, last)).ref());
		if (ref != m_prev_selected)
		{
			m_prev_selected = ref;
			return true;
		}
	}
	return false;
}


//-------------------------------------------------
//  draw main menu
//-------------------------------------------------

void menu_select_launch::draw(u32 flags)
{
	// recompute height of primary menu area if necessary
	if (m_primary_vbounds.first >= m_primary_vbounds.second)
	{
		// the panels get the menu's padding and its margin from the screen edges; the header above and the info below
		// are reserved with their gaps to the panels
		float const pixelheight(target_size().second);
		float const panel_tb_border(2.0F * tb_border());
		float const margin(2.0F * tb_border());
		float const available(1.0F - (2.0F * (margin + panel_tb_border)) - get_customtop() - get_custombottom());
		// the list shows as many rows as fit what the header and the info leave, the fixed items after them among them;
		// the rows are counted free of rounding, so that they are as many at every size of the target
		float const fitting(std::floor(available / ui().target_row_height()));
		set_row_height(ui().target_row_height());
		m_rows_leftover_quarter = 0.25F * (available - (row_height() * fitting));
		auto const on_pixels = [&pixelheight] (float value) { return std::round(value * pixelheight) / pixelheight; };
		float const lines((std::max)(0.0F, fitting));
		float const panels_top(on_pixels(margin + get_customtop() + (2.0F * m_rows_leftover_quarter)));
		m_primary_items_top = on_pixels(panels_top + panel_tb_border);
		m_primary_vbounds = std::make_pair(
				on_pixels(m_primary_items_top - panel_tb_border),
				on_pixels(m_primary_items_top + (row_height() * lines) + panel_tb_border));
		m_primary_lines = int(lines) - m_skip_main_items;

		// the header is a line of text in a box of its padding above the panels, and the info four lines in as many
		// rows in a box of its padding below them
		m_header_vbounds = std::make_pair(
				on_pixels(panels_top - tb_border() - m_rows_leftover_quarter - row_height() - (2.0F * tb_border())),
				on_pixels(panels_top - tb_border() - m_rows_leftover_quarter));
		m_footer_vbounds = std::make_pair(
				on_pixels(m_primary_vbounds.second + tb_border() + m_rows_leftover_quarter),
				on_pixels(m_primary_vbounds.second + tb_border() + m_rows_leftover_quarter + (4.0F * row_height()) + (2.0F * tb_border())));
	}

	// ensure the selection is visible
	m_available_items = item_count() - m_skip_main_items;
	m_visible_lines = (std::min)(m_primary_lines, m_available_items);
	int selection;
	if (selected_index() < m_available_items)
	{
		selection = selected_index();
	}
	else
	{
		selection = 0;
		while ((m_available_items > selection) && (item(selection).ref() != m_prev_selected))
			++selection;
	}
	if (top_line < 0 || !selection)
	{
		top_line = 0;
	}
	else if (selection < m_available_items)
	{
		if ((selection >= (top_line + m_visible_lines)) || (selection < top_line))
			top_line = (std::max)(selection - (m_visible_lines / 2), 0);
		if ((top_line + m_visible_lines) >= m_available_items)
			top_line = m_available_items - m_visible_lines;
	}
	if ((m_focus == focused_menu::MAIN) && (selected_index() < m_available_items))
		m_prev_selected = nullptr;

	if (!show_left_panel())
		m_left_scrollbar.hide();
	if (!show_right_panel() || (RP_INFOS != m_right_panel))
		m_info_scrollbar.hide();

	draw_background();

	// the shadows of the header and of the info go first, under the panels, which let what is under them show, and so
	// does the shadow of the list, under the panels at its sides
	ui().painter().shadow(container(), left_panel_left(), m_header_vbounds.first, right_panel_right(), m_header_vbounds.second, ui().box_radius());
	if (show_bottom_panel())
		ui().painter().shadow(container(), left_panel_left(), m_footer_vbounds.first, right_panel_right(), m_footer_vbounds.second, ui().box_radius());
	if (0.0F <= m_left_panel_width)
		ui().painter().shadow(container(), main_panel_left(), m_primary_vbounds.first, main_panel_right(), m_primary_vbounds.second, ui().box_radius());

	draw_left_panel(flags);
	draw_right_panel(flags);
	ui().draw_outlined_box(
			container(),
			main_panel_left(), m_primary_vbounds.first, main_panel_right(), m_primary_vbounds.second,
			ui().colors().background_color(), false);

	// calculate horizontal geometry of main item list, a panel border inside the panel; the list gives up a column at
	// its right for its scrollbar when it scrolls
	m_primary_items_hbounds = std::make_pair(main_panel_left() + (2.0F * lr_border()), main_panel_right() - (2.0F * lr_border()));
	float const scroll_right(m_primary_items_hbounds.second - lr_border());
	float const scroll_column((m_available_items > m_visible_lines) ? (ui().scrollbar_column() * x_aspect()) : 0.0F);
	m_primary_items_right = scroll_right - scroll_column;
	m_main_scrollbar.layout(
			m_primary_items_right, m_primary_items_top, scroll_right, m_primary_items_top + (float(m_visible_lines) * row_height()),
			m_available_items, m_visible_lines, top_line);
	m_main_scrollbar.draw(container(), scrollbar_active(m_main_scrollbar));
	float const item_pill_left(m_primary_items_hbounds.first + (0.5F * lr_border()));
	float const item_pill_right(m_primary_items_right - (0.5F * lr_border()));

	// keep dividers faint so they don't compete with the selection ring
	rgb_t separator(ui().colors().text_color());
	separator.set_a(0x40);
	float const item_text_left(m_primary_items_hbounds.first + gutter_width());
	// the text of a row starts after its star, and after the icon of its item where the rows have icons, and ends a
	// border before the sign of its information
	float const icon_offset(m_has_icons ? (1.5F * ud_arrow_width()) : 0.0F);
	float const item_text_width(row_text_right() - row_text_left() - gutter_width() - icon_offset);
	float const item_full_width(m_primary_items_right - item_text_left - gutter_width());
	float const signs_live(!m_ui_error && !(flags & PROCESS_NOINPUT) && pointer_idle());

	// draw main scrolling items
	for (int linenum = 0; linenum < m_visible_lines; linenum++)
	{
		int const itemnum(top_line + linenum);
		menu_item const &pitem(item(itemnum));
		std::string_view const itemtext(pitem.text());
		float const linetop(m_primary_items_top + (float(linenum) * row_height()));
		float const linebottom(linetop + row_height());
		float const text_y(linetop + text_offset());

		// work out colours
		rgb_t fgcolor = ui().colors().text_color();
		rgb_t bgcolor = ui().colors().text_bg_color();
		rgb_t fgcolor_clone = ui().colors().clone_color();
		bool const hovered(is_selectable(pitem) && pointer_in_rect(m_primary_items_hbounds.first, linetop, m_primary_items_right, linebottom));
		bool const pointerline(((pointer_action::MAIN_TRACK_LINE == m_pointer_action) || (pointer_action::MAIN_TRACK_GLYPH == m_pointer_action)) && (linenum == m_clicked_line));
		bool const rclickline((pointer_action::MAIN_TRACK_RBUTTON == m_pointer_action) && (linenum == m_clicked_line));
		if (!rclickline && is_selected(itemnum) && (get_focus() == focused_menu::MAIN))
		{
			// if we're selected, draw with a different background
			fgcolor = fgcolor_clone = ui().colors().selected_color();
			bgcolor = ui().colors().selected_bg_color();
			highlight(item_pill_left, linetop, item_pill_right, linebottom, bgcolor.set_a(0xff));
			focus_ring(item_pill_left, linetop, item_pill_right, linebottom);
		}
		else if ((pointerline || rclickline) && hovered)
		{
				// draw selected highlight for tracked item
				fgcolor = fgcolor_clone = ui().colors().selected_color();
				bgcolor = ui().colors().selected_bg_color();
				highlight(item_pill_left, linetop, item_pill_right, linebottom, bgcolor);
		}
		else if (pointerline || rclickline || (!m_ui_error && !(flags & PROCESS_NOINPUT) && hovered && pointer_idle()))
		{
				// draw hover highlight when hovered over or dragged off
				fgcolor = fgcolor_clone = ui().colors().mouseover_color();
				bgcolor = ui().colors().mouseover_bg_color();
				highlight(item_pill_left, linetop, item_pill_right, linebottom, bgcolor);
		}
		else if (pitem.ref() == m_prev_selected)
		{
			fgcolor = fgcolor_clone = ui().colors().mouseover_color();
			bgcolor = ui().colors().mouseover_bg_color();
			highlight(item_pill_left, linetop, item_pill_right, linebottom, bgcolor);
		}

		if (pitem.type() == menu_item_type::SEPARATOR)
		{
			// if we're just a divider, draw a line
			container().add_line(
					item_pill_left, linetop + (0.5F * row_height()),
					item_pill_right, linetop + (0.5F * row_height()),
					line_width(), separator, PRIMFLAG_BLENDMODE(BLENDMODE_ALPHA));
		}
		else
		{
			bool const item_deemphasize(pitem.flags() & FLAG_DEEMPHASIZE);
			if (is_selectable(pitem))
				draw_row_glyphs(linenum, pitem.ref(), text_y, item_deemphasize ? fgcolor_clone : fgcolor, signs_live);
			if (m_has_icons)
				draw_icon(linenum, pitem.ref(), row_text_left(), text_y);
			if (pitem.subtext().empty())
			{
				// draw the item left-aligned
				ui().draw_text_full(
						target(),
						itemtext,
						row_text_left() + icon_offset, text_y, item_text_width,
						text_layout::text_justify::LEFT, text_layout::word_wrapping::TRUNCATE,
						mame_ui_manager::NORMAL, item_deemphasize ? fgcolor_clone : fgcolor, bgcolor,
						nullptr, nullptr,
						line_height());
			}
			else
			{
				// compute right space for subitem
				std::string_view const subitem_text(pitem.subtext());
				float const subitem_width(get_string_width(subitem_text) + gutter_width());

				// draw the item left-aligned
				float item_width;
				ui().draw_text_full(
						target(),
						itemtext,
						row_text_left() + icon_offset, text_y, item_text_width - subitem_width,
						text_layout::text_justify::LEFT, text_layout::word_wrapping::TRUNCATE,
						mame_ui_manager::NORMAL, item_deemphasize ? fgcolor_clone : fgcolor, bgcolor,
						&item_width, nullptr,
						line_height());

				// draw the subitem right-aligned
				ui().draw_text_full(
						target(),
						subitem_text,
						row_text_left() + icon_offset + item_width, text_y, item_text_width - item_width,
						text_layout::text_justify::RIGHT, text_layout::word_wrapping::NEVER,
						mame_ui_manager::NORMAL, item_deemphasize ? fgcolor_clone : fgcolor, bgcolor,
						nullptr, nullptr,
						line_height());
			}
		}
	}

	// draw extra fixed items
	for (size_t linenum = 0; linenum < m_skip_main_items; linenum++)
	{
		int const itemnum(m_available_items + linenum);
		menu_item const &pitem(item(itemnum));
		std::string_view const itemtext(pitem.text());
		float const linetop(m_primary_items_top + (float(m_primary_lines + linenum) * row_height()));
		float const linebottom(linetop + row_height());
		float const text_y(linetop + text_offset());

		// work out colours
		rgb_t fgcolor = ui().colors().text_color();
		rgb_t bgcolor = ui().colors().text_bg_color();
		if (is_selected(itemnum) && (get_focus() == focused_menu::MAIN))
		{
			// if we're selected, draw with a different background
			fgcolor = ui().colors().selected_color();
			bgcolor = ui().colors().selected_bg_color();
			highlight(item_pill_left, linetop, item_pill_right, linebottom, bgcolor.set_a(0xff));
			focus_ring(item_pill_left, linetop, item_pill_right, linebottom);
		}
		else if (is_selectable(pitem))
		{
			bool const hovered(pointer_in_rect(m_primary_items_hbounds.first, linetop, m_primary_items_right, linebottom));
			bool const pointerline((pointer_action::MAIN_TRACK_LINE == m_pointer_action) && ((m_primary_lines + linenum) == m_clicked_line));
			if (pointerline && hovered)
			{
					// draw selected highlight for tracked item
					fgcolor = ui().colors().selected_color();
					bgcolor = ui().colors().selected_bg_color();
					highlight(item_pill_left, linetop, item_pill_right, linebottom, bgcolor);
			}
			else if (pointerline || (!m_ui_error && !(flags & PROCESS_NOINPUT) && hovered && pointer_idle()))
			{
					// draw hover highlight when hovered over or dragged off
					fgcolor = ui().colors().mouseover_color();
					bgcolor = ui().colors().mouseover_bg_color();
					highlight(item_pill_left, linetop, item_pill_right, linebottom, bgcolor);
			}
		}

		if (pitem.type() == menu_item_type::SEPARATOR)
		{
			// if we're just a divider, draw a line
			container().add_line(
					item_pill_left, linetop + (0.5F * row_height()),
					item_pill_right, linetop + (0.5F * row_height()),
					line_width(), separator, PRIMFLAG_BLENDMODE(BLENDMODE_ALPHA));
		}
		else
		{
			// draw the item centred
			ui().draw_text_full(
					target(),
					itemtext,
					item_text_left, text_y, item_full_width,
					text_layout::text_justify::CENTER, text_layout::word_wrapping::TRUNCATE,
					mame_ui_manager::NORMAL, fgcolor, bgcolor,
					nullptr, nullptr,
					line_height());
		}
	}

	// if there is something special to add, do it by calling the virtual method
	custom_render(
			flags,
			get_selection_ref(),
			get_customtop(), get_custombottom(),
			left_panel_left(), m_primary_vbounds.first, right_panel_right(), m_primary_vbounds.second);

	// show error text if necessary
	if (m_ui_error)
	{
		container().add_rect(0.0F, 0.0F, 1.0F, 1.0F, ui().colors().overlay_color(), PRIMFLAG_BLENDMODE(BLENDMODE_ALPHA));
		ui().draw_text_box(target(), m_error_text, text_layout::text_justify::CENTER, 0.5f, 0.5f, ui().colors().status_error_color());
	}
}


//-------------------------------------------------
//  draw right panel
//-------------------------------------------------

void menu_select_launch::draw_right_panel(u32 flags)
{
	if (show_right_panel())
	{
		m_right_panel_width = 0.3F;

		// the panel is filled whole and outlined by its tabs: they draw the outline from the top down to the line under
		// them, and it goes on from their sides at the edges of the panel
		ui().painter().shadow(
				container(), right_panel_left(), m_primary_vbounds.first, right_panel_right(), m_primary_vbounds.second,
				ui().box_radius());
		ui().painter().fill(
				container(), right_panel_left(), m_primary_vbounds.first, right_panel_right(), m_primary_vbounds.second,
				ui().box_radius(), ui().colors().background_color());
		draw_right_box_tabs(flags);

		if (0.0F >= m_right_heading_top)
		{
			float const pixelheight(target_size().second);
			auto const on_pixels = [&pixelheight] (float value) { return std::round(value * pixelheight) / pixelheight; };
			// under the tabs the heading is a line of text with the padding of the box above and below it, ended by a
			// rule across the panel
			m_right_heading_top = on_pixels(m_right_tabs_bottom + tb_border());
			m_right_content_vbounds = std::make_pair(on_pixels(right_heading_rule() + (2.0F * tb_border())), on_pixels(m_primary_vbounds.second - (2.0F * tb_border())));
			m_right_content_hbounds = std::make_pair(right_panel_left() + (2.0F * lr_border()), right_panel_right() - (2.0F * lr_border()));

			// the lines that fit below the tabs and the heading are counted free of rounding, so that they are as many
			// at every size of the target
			int const lines(int(((m_primary_vbounds.second - m_primary_vbounds.first) - (2.0F * line_height()) - (8.0F * ui().box_tb_border()))
					/ (ui().target_row_height() * ui().options().infos_size())));
			if (0 < lines)
				set_side_row(m_right_row_height, m_right_text_offset, (m_right_content_vbounds.second - m_right_content_vbounds.first) / float(lines), m_info_line_height, pixelheight);
		}

		if (m_right_panel == RP_IMAGES)
			arts_render(flags);
		else
			infos_render(flags);
	}
	else
	{
		m_right_panel_width = 0.0F;
	}
}


//-------------------------------------------------
//  draw right box tabs
//-------------------------------------------------

void menu_select_launch::draw_right_box_tabs(u32 flags)
{
	// the tabs are the top of the panel itself, outlined as part of its border, round at the top as the panel is at its
	// other corners; the tab shown is open at the bottom, where the panel lies under it
	float const base(panel_header_rule(m_primary_vbounds.first));
	float const tabs_top(m_primary_vbounds.first);
	m_right_tabs_bottom = base;
	float const tab_bottom(base + (0.5F * line_width()));
	float const radius(ui().box_radius());

	float const x1(right_panel_left());
	float const x2(right_panel_right());
	float const tabwidth = right_tab_width();
	rgb_t const rule(ui().rule_color());

	std::string const buffer[RP_LAST + 1] = { _(RIGHT_PANEL_NAMES[0].second), _(RIGHT_PANEL_NAMES[1].second) };

	// check size
	float text_size = 1.0f;
	for (auto & elem : buffer)
	{
		auto textlen = get_string_width(elem) + 0.01f;
		float tmp_size = (textlen > tabwidth) ? (tabwidth / textlen) : 1.0f;
		text_size = std::min(text_size, tmp_size);
	}

	for (int cells = RP_FIRST; cells <= RP_LAST; ++cells)
	{
		float const tableft(x1 + (float(cells - RP_FIRST) * tabwidth));
		float const tab_right((RP_LAST == cells) ? x2 : (x1 + (float(cells - RP_FIRST + 1) * tabwidth)));

		rgb_t fgcolor = ui().colors().text_color();
		rgb_t bgcolor = ui().colors().text_bg_color();
		bool filled(false), focused(false);
		if ((focused_menu::RIGHTTOP == m_focus) && (cells == m_right_panel))
		{
			// draw primary highlight if keyboard focus is here
			fgcolor = ui().colors().selected_color();
			bgcolor = ui().colors().selected_bg_color();
			filled = focused = true;
		}
		else if (cells != m_right_panel)
		{
			bool const hovered(pointer_in_rect(tableft, m_primary_vbounds.first, tableft + tabwidth, m_right_tabs_bottom));
			bool const pointertab((pointer_action::RIGHT_TRACK_TAB == m_pointer_action) && (cells == m_clicked_line));
			if (pointertab && hovered)
			{
				// draw selected highlight for tracked item
				fgcolor = ui().colors().selected_color();
				bgcolor = ui().colors().selected_bg_color();
				filled = true;
			}
			else if (pointertab || (!m_ui_error && !(flags & PROCESS_NOINPUT) && hovered && pointer_idle()))
			{
					// draw hover highlight when hovered over or dragged off
					fgcolor = ui().colors().mouseover_color();
					bgcolor = ui().colors().mouseover_bg_color();
					filled = true;
			}
			else
			{
				// dim unselected tab title
				fgcolor = ui().colors().clone_color();
			}
		}

		// a tab filled in takes the shape of its outline, with round top corners; the outlines are drawn once all the
		// tabs are filled, as the outline of the tab shown lies over the fill of the tab next to it
		if (filled)
			highlight(tableft, tabs_top, tab_right, tab_bottom, focused ? bgcolor.set_a(0xff) : bgcolor, box_corners::TOP);
		if (focused)
			focus_ring(tableft, tabs_top, tab_right, tab_bottom, box_corners::TOP);

		ui().draw_text_full(
				target(),
				buffer[cells],
				tableft, tabs_top + tb_border() + (0.5F * (line_height() - (line_height() * text_size))), tab_right - tableft,
				text_layout::text_justify::CENTER, text_layout::word_wrapping::NEVER,
				mame_ui_manager::NORMAL, fgcolor, bgcolor, nullptr, nullptr,
				line_height() * text_size);
	}

	// the tabs are outlined above the line under them; the outline of the panel goes on from their sides at its edges,
	// down from the line under them to its bottom
	ui().painter().tabs(container(), x1, x2, tabs_top, tab_bottom, RP_LAST - RP_FIRST + 1, int(m_right_panel) - RP_FIRST, radius, rule);
	uint8_t const below_tabs(uint8_t(box_sides::BOTTOM) | uint8_t(box_sides::LEFT) | uint8_t(box_sides::RIGHT));
	ui().painter().border(
			container(), x1, tab_bottom, x2, m_primary_vbounds.second, radius, rule, box_corners::BOTTOM,
			box_sides(below_tabs));

	// the heading under the tabs ends in a rule across the panel; a line takes the pixels its ends fall in, so that its
	// ends lie next to those of the borders, which lie on the pixels of the target
	float const pixels(float(target_size().first));
	float const rule_left((std::round(x1 * pixels) + 1.0F) / pixels);
	float const rule_right((std::round(x2 * pixels) - 2.0F) / pixels);
	container().add_line(
			rule_left, right_heading_rule(), rule_right, right_heading_rule(),
			line_width(), rule, PRIMFLAG_BLENDMODE(BLENDMODE_ALPHA));
}


//-------------------------------------------------
//  draw right box heading
//-------------------------------------------------

void menu_select_launch::draw_right_box_heading(u32 flags, bool larrow, bool rarrow, std::string_view text)
{
	float const text_left(m_right_content_hbounds.first + (2.0F * lr_border()) + lr_arrow_width());
	float const text_width(m_right_content_hbounds.second - m_right_content_hbounds.first - (4.0F * lr_border()) - (2.0F * lr_arrow_width()));

	rgb_t fgcolor(ui().colors().text_color());
	rgb_t bgcolor(ui().colors().text_bg_color());
	float const pill_left(m_right_content_hbounds.first + (0.5F * lr_border()));
	float const pill_right(m_right_content_hbounds.second - (0.5F * lr_border()));
	if (pointer_action::RIGHT_SWITCH == m_pointer_action)
	{
		// touch swipe to switch
		fgcolor = ui().colors().selected_color();
		bgcolor = ui().colors().selected_bg_color();
		highlight(pill_left, m_right_heading_top, pill_right, m_right_heading_top + line_height(), bgcolor);
	}
	else if (focused_menu::RIGHTBOTTOM == m_focus)
	{
		// keyboard focus
		fgcolor = ui().colors().selected_color();
		bgcolor = ui().colors().selected_bg_color();
		highlight(pill_left, m_right_heading_top, pill_right, m_right_heading_top + line_height(), bgcolor.set_a(0xff));
		focus_ring(pill_left, m_right_heading_top, pill_right, m_right_heading_top + line_height());
	}

	ui().draw_text_full(
			target(),
			text, text_left, m_right_heading_top, text_width,
			text_layout::text_justify::CENTER, text_layout::word_wrapping::TRUNCATE, mame_ui_manager::NORMAL, fgcolor, bgcolor,
			nullptr, nullptr,
			line_height());

	if (larrow)
	{
		// not using the selected colour here because the background isn't changed
		float const left(m_right_content_hbounds.first + lr_border());
		float const right(m_right_content_hbounds.first + lr_border() + lr_arrow_width());
		bool const hovered(pointer_in_rect(left, right_arrows_top(), right, right_arrows_bottom()));
		bool const tracked((pointer_action::RIGHT_TRACK_ARROW == m_pointer_action) && !m_clicked_line);
		rgb_t fg(fgcolor);
		if ((focused_menu::RIGHTBOTTOM != m_focus) && (tracked || (!m_ui_error && !(flags & PROCESS_NOINPUT) && pointer_idle() && hovered)))
			fg = ui().colors().mouseover_color();
		draw_arrow(left, right_arrows_top(), right, right_arrows_bottom(), fg, ROT90 ^ ORIENTATION_FLIP_X);
	}

	if (rarrow)
	{
		// not using the selected colour here because the background isn't changed
		float const left(m_right_content_hbounds.second - lr_border() - lr_arrow_width());
		float const right(m_right_content_hbounds.second - lr_border());
		bool const hovered(pointer_in_rect(left, right_arrows_top(), right, right_arrows_bottom()));
		bool const tracked((pointer_action::RIGHT_TRACK_ARROW == m_pointer_action) && m_clicked_line);
		rgb_t fg(fgcolor);
		if ((focused_menu::RIGHTBOTTOM != m_focus) && (tracked || (!m_ui_error && !(flags & PROCESS_NOINPUT) && pointer_idle() && hovered)))
			fg = ui().colors().mouseover_color();
		draw_arrow(left, right_arrows_top(), right, right_arrows_bottom(), fg, ROT90);
	}
}


//-------------------------------------------------
//  perform our special rendering
//-------------------------------------------------

void menu_select_launch::arts_render(u32 flags)
{
	// draw the heading
	draw_right_box_heading(flags, FIRST_VIEW < m_image_view, LAST_VIEW > m_image_view, _("selmenu-artwork", std::get<1>(ARTS_INFO[m_image_view])));

	ui_software_info const *software;
	ui_system_info const *system;
	get_selection(software, system);

	if (software && (!software->startempty || !system))
	{
		m_cache.set_snapx_driver(nullptr);

		// loads the image if necessary
		if (!m_cache.snapx_software_is(software) || !snapx_set() || m_switch_image)
		{
			emu_file snapfile(get_arts_searchpath(), OPEN_FLAG_READ);
			bitmap_argb32 tmp_bitmap;

			if (software->startempty == 1)
			{
				// Load driver snapshot
				load_driver_image(tmp_bitmap, snapfile, *software->driver);
			}
			else
			{
				// First attempt from name list
				load_image(tmp_bitmap, snapfile, util::path_concat(software->listname, software->shortname));

				// Second attempt from driver name + part name
				if (!tmp_bitmap.valid())
					load_image(tmp_bitmap, snapfile, util::path_concat(software->driver->name + software->part, software->shortname));
			}

			m_cache.set_snapx_software(software);
			m_switch_image = false;
			arts_render_images(std::move(tmp_bitmap));
		}

		// if the image is available, loaded and valid, display it
		draw_snapx();
	}
	else if (system)
	{
		m_cache.set_snapx_software(nullptr);

		// loads the image if necessary
		if (!m_cache.snapx_driver_is(system->driver) || !snapx_set() || m_switch_image)
		{
			emu_file snapfile(get_arts_searchpath(), OPEN_FLAG_READ);
			bitmap_argb32 tmp_bitmap;
			load_driver_image(tmp_bitmap, snapfile, *system->driver);

			m_cache.set_snapx_driver(system->driver);
			m_switch_image = false;
			arts_render_images(std::move(tmp_bitmap));
		}

		// if the image is available, loaded and valid, display it
		draw_snapx();
	}
}


//-------------------------------------------------
//  perform rendering of image
//-------------------------------------------------

void menu_select_launch::arts_render_images(bitmap_argb32 &&tmp_bitmap)
{
	float const panel_width(m_right_content_hbounds.second - m_right_content_hbounds.first);
	float const panel_height(m_right_content_vbounds.second - m_right_content_vbounds.first);

	auto [screen_width, screen_height] = target_size();
	if (target().orientation() & ORIENTATION_SWAP_XY)
	{
		using std::swap;
		swap(screen_height, screen_width);
	}

	int const panel_width_pixel(panel_width * screen_width);
	int const panel_height_pixel(panel_height * screen_height);
	bitmap_argb32 &snapx_bitmap(m_cache.snapx_bitmap());

	// where there is no image, a transparent bitmap of the size of the panel is kept for the menus that show the image
	// under this one, as they are drawn before it in the same frame
	m_cache.set_no_image(!tmp_bitmap.valid());
	if (!tmp_bitmap.valid())
	{
		snapx_bitmap.allocate(panel_width_pixel, panel_height_pixel);
		snapx_bitmap.fill(0);
		m_cache.snapx_texture()->set_bitmap(snapx_bitmap, snapx_bitmap.cliprect(), TEXFORMAT_ARGB32);
		return;
	}

	// Calculate resize ratios for resizing
	auto const ratioW(float(panel_width_pixel) / float(tmp_bitmap.width()));
	auto const ratioH(float(panel_height_pixel) / float(tmp_bitmap.height()));
	auto const ratioI(float(tmp_bitmap.height()) / float(tmp_bitmap.width()));

	auto dest_xPixel(tmp_bitmap.width());
	auto dest_yPixel(tmp_bitmap.height());
	if (ui().options().forced_4x3_snapshot() && (ratioI < 0.75F) && (m_image_view == SNAPSHOT_VIEW))
	{
		// force 4:3 ratio min
		dest_yPixel = tmp_bitmap.width() * 0.75F;
		float const ratio = std::min(ratioW, float(panel_height_pixel) / float(dest_yPixel));
		dest_xPixel = tmp_bitmap.width() * ratio;
		dest_yPixel *= ratio;
	}
	else if ((ratioW < 1.0F) || (ratioH < 1.0F) || ui().options().enlarge_snaps())
	{
		// resize the bitmap if necessary
		float const ratio(std::min(ratioW, ratioH));
		dest_xPixel = tmp_bitmap.width() * ratio;
		dest_yPixel = tmp_bitmap.height() * ratio;
	}


	// resample if necessary
	bitmap_argb32 dest_bitmap;
	if ((dest_xPixel != tmp_bitmap.width()) || (dest_yPixel != tmp_bitmap.height()))
	{
		dest_bitmap.allocate(dest_xPixel, dest_yPixel);
		render_resample_argb_bitmap_hq(dest_bitmap, tmp_bitmap, render_color{ 1.0F, 1.0F, 1.0F, 1.0F }, true);
	}
	else
	{
		dest_bitmap = std::move(tmp_bitmap);
	}

	snapx_bitmap.allocate(panel_width_pixel, panel_height_pixel);
	int x1(0.5F * (float(panel_width_pixel) - float(dest_xPixel)));
	int y1(0.5F * (float(panel_height_pixel) - float(dest_yPixel)));

	for (int x = 0; x < dest_xPixel; x++)
		for (int y = 0; y < dest_yPixel; y++)
			snapx_bitmap.pix(y + y1, x + x1) = dest_bitmap.pix(y, x);

	// apply bitmap
	m_cache.snapx_texture()->set_bitmap(snapx_bitmap, snapx_bitmap.cliprect(), TEXFORMAT_ARGB32);
}


//-------------------------------------------------
//  draw snapshot
//-------------------------------------------------

void menu_select_launch::draw_snapx()
{
	if (m_cache.no_image())
	{
		draw_no_image();
	}
	else if (snapx_valid())
	{
		container().add_quad(
				m_right_content_hbounds.first, m_right_content_vbounds.first, m_right_content_hbounds.second, m_right_content_vbounds.second,
				rgb_t::white(), m_cache.snapx_texture(), PRIMFLAG_BLENDMODE(BLENDMODE_ALPHA));
	}
}


//-------------------------------------------------
//  draw_no_image - draw the sign of a missing image in the middle of the panel of the images
//-------------------------------------------------

void menu_select_launch::draw_no_image()
{
	draw_missing_content(
			m_right_content_hbounds.first, m_right_content_vbounds.first, m_right_content_hbounds.second, m_right_content_vbounds.second,
			ui::icon::NO_IMAGE, _("No image available"));
}


char const *menu_select_launch::right_panel_config_string() const
{
	assert(std::size(RIGHT_PANEL_NAMES) > m_right_panel);
	return RIGHT_PANEL_NAMES[m_right_panel].first;
}

char const *menu_select_launch::right_image_config_string() const
{
	assert(std::size(ARTS_INFO) > m_image_view);
	return std::get<0>(ARTS_INFO[m_image_view]);
}

void menu_select_launch::set_right_panel(u8 index)
{
	assert(std::size(RIGHT_PANEL_NAMES) > index);
	m_right_panel = index;
}

void menu_select_launch::set_right_image(u8 index)
{
	assert(std::size(ARTS_INFO) > index);
	if (index != m_image_view)
	{
		m_image_view = index;
		set_switch_image();
	}
}

void menu_select_launch::set_right_panel(std::string_view value)
{
	auto const found = std::find_if(
			std::begin(RIGHT_PANEL_NAMES),
			std::end(RIGHT_PANEL_NAMES),
			[&value] (auto const &that) { return value == that.first; });
	if (std::end(RIGHT_PANEL_NAMES) != found)
		m_right_panel = found - std::begin(RIGHT_PANEL_NAMES);
}

void menu_select_launch::set_right_image(std::string_view value)
{
	auto const found = std::find_if(
			std::begin(ARTS_INFO),
			std::end(ARTS_INFO),
			[&value] (auto const &that) { return value == std::get<0>(that); });
	if (std::end(ARTS_INFO) != found)
		m_image_view = found - std::begin(ARTS_INFO);
}


std::string menu_select_launch::make_system_audit_fail_text(media_auditor const &auditor, media_auditor::summary summary)
{
	std::ostringstream str;
	if (!auditor.records().empty())
	{
		str << "System media audit failed:\n";
		auditor.summarize(nullptr, &str);
		osd_printf_info(std::move(str).str());
		str.str("");
	}
	if ((media_auditor::NOTFOUND != summary) && !auditor.records().empty())
		str << _("The following ROM/disk images required for the selected system are missing or incorrect:\n\n");
	else
		str << _("Required ROM/disk images for the selected system are missing or incorrect.\n\n");
	make_audit_fail_text(str, auditor, summary);
	return std::move(str).str();
}


std::string menu_select_launch::make_software_audit_fail_text(media_auditor const &auditor, media_auditor::summary summary)
{
	std::ostringstream str;
	if (!auditor.records().empty())
	{
		str << "Software media audit failed:\n";
		auditor.summarize(nullptr, &str);
		osd_printf_info(std::move(str).str());
		str.str("");
	}
	if ((media_auditor::NOTFOUND != summary) && !auditor.records().empty())
		str << _("The following ROM/disk images required for the selected software are missing or incorrect:\n\n");
	else
		str << _("Required ROM/disk images for the selected software are missing or incorrect.\n\n");
	make_audit_fail_text(str, auditor, summary);
	return std::move(str).str();
}


void menu_select_launch::make_audit_fail_text(std::ostream &str, media_auditor const &auditor, media_auditor::summary summary)
{
	if ((media_auditor::NOTFOUND != summary) && !auditor.records().empty())
	{
		char const *message = nullptr;
		for (media_auditor::audit_record const &record : auditor.records())
		{
			switch (record.substatus())
			{
			case media_auditor::audit_substatus::FOUND_BAD_CHECKSUM:
				message = _("incorrect checksum");
				break;
			case media_auditor::audit_substatus::FOUND_WRONG_LENGTH:
				message = _("incorrect length");
				break;
			case media_auditor::audit_substatus::NOT_FOUND:
				message = _("not found");
				break;
			case media_auditor::audit_substatus::GOOD:
			case media_auditor::audit_substatus::GOOD_NEEDS_REDUMP:
			case media_auditor::audit_substatus::FOUND_NODUMP:
			case media_auditor::audit_substatus::NOT_FOUND_NODUMP:
			case media_auditor::audit_substatus::NOT_FOUND_OPTIONAL:
			case media_auditor::audit_substatus::UNVERIFIED:
				continue;
			}
			if (record.shared_device())
				util::stream_format(str, _("%1$s (%2$s) - %3$s\n"), record.name(), record.shared_device()->shortname(), message);
			else
				util::stream_format(str, _("%1$s - %2$s\n"), record.name(), message);
		}
		str << '\n';
	}
	str << _("Press any key to continue.");
}


//-------------------------------------------------
//  get bios count
//-------------------------------------------------

bool menu_select_launch::has_multiple_bios(ui_software_info const &swinfo, s_bios &biosname)
{
	return has_multiple_bios(*swinfo.driver, biosname);
}

bool menu_select_launch::has_multiple_bios(game_driver const &driver, s_bios &biosname)
{
	if (!driver.rom)
		return false;

	char const *default_name(nullptr);
	for (tiny_rom_entry const *rom = driver.rom; !ROMENTRY_ISEND(rom); ++rom)
	{
		if (ROMENTRY_ISDEFAULT_BIOS(rom))
			default_name = rom->name;
	}

	for (romload::system_bios const &bios : romload::entries(driver.rom).get_system_bioses())
	{
		std::string name(bios.get_description());
		u32 const bios_flags(bios.get_value());

		if (default_name && !std::strcmp(bios.get_name(), default_name))
		{
			name.append(_(" (default)"));
			biosname.emplace(biosname.begin(), std::move(name), bios_flags - 1);
		}
		else
		{
			biosname.emplace_back(std::move(name), bios_flags - 1);
		}
	}
	return biosname.size() > 1U;
}


//-------------------------------------------------
//  scroll_list - show the list a scrollbar belongs to from the given line on
//-------------------------------------------------

void menu_select_launch::scroll_list(mame_ui_manager::scrollbar const &bar, int top)
{
	if (&bar == &m_main_scrollbar)
	{
		top_line = top;
		main_force_visible_selection();
	}
	else if (&bar == &m_left_scrollbar)
	{
		m_left_visible_top = top;
		m_filter_highlight = std::clamp(m_filter_highlight, top ? (top + 1) : 0, (top + m_left_visible_lines) - (left_at_bottom() ? 1 : 2));
	}
	else
	{
		m_topline_datsview = top;
	}
}


//-------------------------------------------------
//  draw infos
//-------------------------------------------------

void menu_select_launch::infos_render(u32 flags)
{
	std::string_view first;
	ui_software_info const *software;
	ui_system_info const *system;
	int total;
	get_selection(software, system);

	if (software && !software->startempty)
	{
		m_info_driver = nullptr;
		first = _("Software List Info");

		if ((m_info_software != software) || (m_info_view != ui_globals::cur_sw_dats_view))
		{
			m_info_buffer.clear();
			m_info_layout = std::nullopt;
			if (software == m_info_software)
			{
				m_info_view = ui_globals::cur_sw_dats_view;
			}
			else
			{
				m_info_view = 0;
				m_info_software = software;
				ui_globals::cur_sw_dats_view = 0;

				m_items_list.clear();
				mame_machine_manager::instance()->lua()->call_plugin("data_list", info_set_name(*software), m_items_list);
				ui_globals::cur_sw_dats_total = m_items_list.size() + 1;
			}

			if (m_info_view == 0)
			{
				m_info_buffer = software->infotext;
			}
			else
			{
				m_info_buffer.clear();
				mame_machine_manager::instance()->lua()->call_plugin("data", m_info_view - 1, m_info_buffer);
			}
		}
		total = ui_globals::cur_sw_dats_total;
	}
	else if (system || (software && software->driver))
	{
		game_driver const &driver(system ? *system->driver : *software->driver);
		m_info_software = nullptr;
		first = _("General Info");

		if (&driver != m_info_driver || ui_globals::curdats_view != m_info_view)
		{
			m_info_buffer.clear();
			m_info_layout = std::nullopt;
			if (&driver == m_info_driver)
			{
				m_info_view = ui_globals::curdats_view;
			}
			else
			{
				m_info_driver = &driver;
				m_info_view = 0;
				ui_globals::curdats_view = 0;

				m_items_list.clear();
				mame_machine_manager::instance()->lua()->call_plugin("data_list", driver.name, m_items_list);
				ui_globals::curdats_total = m_items_list.size() + 1;
			}

			if (m_info_view == 0)
			{
				general_info(system, driver, m_info_buffer);
			}
			else
			{
				m_info_buffer.clear();
				mame_machine_manager::instance()->lua()->call_plugin("data", m_info_view - 1, m_info_buffer);
			}
		}
		total = ui_globals::curdats_total;
	}
	else
	{
		m_info_scrollbar.hide();
		return;
	}

	// draw the heading
	std::string_view const snaptext(m_info_view ? std::string_view(m_items_list[m_info_view - 1]) : first);
	draw_right_box_heading(flags, 0 < m_info_view, (total - 1) > m_info_view, snaptext);

	// the text keeps clear of the column the info gives up for its scrollbar when it scrolls
	float const scroll_column(ui().scrollbar_column() * x_aspect());
	float const scroll_right(m_right_content_hbounds.second - lr_border());
	float const text_left(right_panel_left() + gutter_width());
	float const text_right(scroll_right - scroll_column);
	float const sc(text_right - text_left);
	if (!m_info_layout || (m_info_layout->width() != sc))
	{
		m_info_layout.emplace(
				*ui().get_font(),
				x_aspect() * m_info_line_height, m_info_line_height,
				sc,
				text_layout::text_justify::LEFT, text_layout::word_wrapping::WORD);
		menu_dats_view::add_info_text(*m_info_layout, m_info_buffer, ui().colors().text_color());
		m_total_lines = m_info_layout->lines();
	}

	m_right_visible_lines = floor((m_right_content_vbounds.second - m_right_content_vbounds.first) / m_right_row_height);
	if (m_total_lines < m_right_visible_lines)
		m_right_visible_lines = m_total_lines;
	if (m_topline_datsview < 0)
		m_topline_datsview = 0;
	if ((m_topline_datsview + m_right_visible_lines) >= m_total_lines)
		m_topline_datsview = m_total_lines - m_right_visible_lines;

	m_info_scrollbar.layout(
			text_right, m_right_content_vbounds.first, scroll_right,
			m_right_content_vbounds.first + (float(m_right_visible_lines) * m_right_row_height),
			m_total_lines, m_right_visible_lines, m_topline_datsview);
	m_info_scrollbar.draw(container(), scrollbar_active(m_info_scrollbar));

	float const text_top(m_right_content_vbounds.first + m_right_text_offset);
	for (int line = 0; m_right_visible_lines > line; ++line)
		m_info_layout->emit(container(), m_topline_datsview + line, 1, text_left, text_top + (float(line) * m_right_row_height));
}


//-------------------------------------------------
//  generate general info
//-------------------------------------------------

void menu_select_launch::general_info(ui_system_info const *system, game_driver const &driver, std::string &buffer)
{
	system_flags const &flags(get_system_flags(driver));
	std::ostringstream str;

	str << "#j2\n";

	if (system)
		str << system->description;
	else
		str << driver.type.fullname();
	str << "\t\n\n";

	util::stream_format(str, _("Short Name\t%1$s\n"), driver.name);
	util::stream_format(str, _("Year\t%1$s\n"), driver.year);
	util::stream_format(str, _("Manufacturer\t%1$s\n"), driver.manufacturer);

	int cloneof = driver_list::non_bios_clone(driver);
	if (0 <= cloneof)
	{
		util::stream_format(
				str,
				_("System is Clone of\t%1$s\n"),
				system ? std::string_view(system->parent) : std::string_view(driver_list::driver(cloneof).type.fullname()));
	}
	else
	{
		str << _("System is Parent\t\n");
	}

	if (flags.has_analog())
		str << _("Analog Controls\tYes\n");
	if (flags.has_keyboard())
		str << _("Keyboard Inputs\tYes\n");

	if (flags.emulation_flags() & device_t::flags::NOT_WORKING)
		str << _("Overall\tNOT WORKING\n");
	else if ((flags.unemulated_features() | flags.imperfect_features()) & device_t::feature::PROTECTION)
		str << _("Overall\tUnemulated Protection\n");
	else
		str << _("Overall\tWorking\n");

	if (flags.unemulated_features() & device_t::feature::GRAPHICS)
		str << _("Graphics\tUnimplemented\n");
	else if (flags.unemulated_features() & device_t::feature::PALETTE)
		str << _("Graphics\tWrong Colors\n");
	else if (flags.imperfect_features() & device_t::feature::PALETTE)
		str << _("Graphics\tImperfect Colors\n");
	else if (flags.imperfect_features() & device_t::feature::GRAPHICS)
		str << _("Graphics\tImperfect\n");
	else
		str << _("Graphics\tOK\n");

	if (flags.machine_flags() & machine_flags::NO_SOUND_HW)
		str << _("Sound\tNone\n");
	else if (flags.unemulated_features() & device_t::feature::SOUND)
		str << _("Sound\tUnimplemented\n");
	else if (flags.imperfect_features() & device_t::feature::SOUND)
		str << _("Sound\tImperfect\n");
	else
		str << _("Sound\tOK\n");

	if (flags.unemulated_features() & device_t::feature::CAPTURE)
		str << _("Capture\tUnimplemented\n");
	else if (flags.imperfect_features() & device_t::feature::CAPTURE)
		str << _("Capture\tImperfect\n");

	if (flags.unemulated_features() & device_t::feature::CAMERA)
		str << _("Camera\tUnimplemented\n");
	else if (flags.imperfect_features() & device_t::feature::CAMERA)
		str << _("Camera\tImperfect\n");

	if (flags.unemulated_features() & device_t::feature::MICROPHONE)
		str << _("Microphone\tUnimplemented\n");
	else if (flags.imperfect_features() & device_t::feature::MICROPHONE)
		str << _("Microphone\tImperfect\n");

	if (flags.unemulated_features() & device_t::feature::CONTROLS)
		str << _("Controls\tUnimplemented\n");
	else if (flags.imperfect_features() & device_t::feature::CONTROLS)
		str << _("Controls\tImperfect\n");

	if (flags.unemulated_features() & device_t::feature::KEYBOARD)
		str << _("Keyboard\tUnimplemented\n");
	else if (flags.imperfect_features() & device_t::feature::KEYBOARD)
		str << _("Keyboard\tImperfect\n");

	if (flags.unemulated_features() & device_t::feature::MOUSE)
		str << _("Mouse\tUnimplemented\n");
	else if (flags.imperfect_features() & device_t::feature::MOUSE)
		str << _("Mouse\tImperfect\n");

	if (flags.unemulated_features() & device_t::feature::MEDIA)
		str << _("Media\tUnimplemented\n");
	else if (flags.imperfect_features() & device_t::feature::MEDIA)
		str << _("Media\tImperfect\n");

	if (flags.unemulated_features() & device_t::feature::DISK)
		str << _("Disk\tUnimplemented\n");
	else if (flags.imperfect_features() & device_t::feature::DISK)
		str << _("Disk\tImperfect\n");

	if (flags.unemulated_features() & device_t::feature::PRINTER)
		str << _("Printer\tUnimplemented\n");
	else if (flags.imperfect_features() & device_t::feature::PRINTER)
		str << _("Printer\tImperfect\n");

	if (flags.unemulated_features() & device_t::feature::TAPE)
		str << _("Mag. Tape\tUnimplemented\n");
	else if (flags.imperfect_features() & device_t::feature::TAPE)
		str << _("Mag. Tape\tImperfect\n");

	if (flags.unemulated_features() & device_t::feature::PUNCH)
		str << _("Punch Tape\tUnimplemented\n");
	else if (flags.imperfect_features() & device_t::feature::PUNCH)
		str << _("Punch Tape\tImperfect\n");

	if (flags.unemulated_features() & device_t::feature::DRUM)
		str << _("Mag. Drum\tUnimplemented\n");
	else if (flags.imperfect_features() & device_t::feature::DRUM)
		str << _("Mag. Drum\tImperfect\n");

	if (flags.unemulated_features() & device_t::feature::ROM)
		str << _("(EP)ROM\tUnimplemented\n");
	else if (flags.imperfect_features() & device_t::feature::ROM)
		str << _("(EP)ROM\tImperfect\n");

	if (flags.unemulated_features() & device_t::feature::COMMS)
		str << _("Communications\tUnimplemented\n");
	else if (flags.imperfect_features() & device_t::feature::COMMS)
		str << _("Communications\tImperfect\n");

	if (flags.unemulated_features() & device_t::feature::LAN)
		str << _("LAN\tUnimplemented\n");
	else if (flags.imperfect_features() & device_t::feature::LAN)
		str << _("LAN\tImperfect\n");

	if (flags.unemulated_features() & device_t::feature::WAN)
		str << _("WAN\tUnimplemented\n");
	else if (flags.imperfect_features() & device_t::feature::WAN)
		str << _("WAN\tImperfect\n");

	if (flags.unemulated_features() & device_t::feature::TIMING)
		str << _("Timing\tUnimplemented\n");
	else if (flags.imperfect_features() & device_t::feature::TIMING)
		str << _("Timing\tImperfect\n");

	str << ((flags.machine_flags() & machine_flags::MECHANICAL)           ? _("Mechanical System\tYes\n")          : _("Mechanical System\tNo\n"));
	str << ((flags.machine_flags() & machine_flags::REQUIRES_ARTWORK)     ? _("Requires Artwork\tYes\n")           : _("Requires Artwork\tNo\n"));
	if (flags.machine_flags() & machine_flags::NO_COCKTAIL)
		str << _("Support Cocktail\tNo\n");
	str << ((flags.machine_flags() & machine_flags::IS_BIOS_ROOT)         ? _("System is BIOS\tYes\n")             : _("System is BIOS\tNo\n"));
	str << ((flags.emulation_flags() & device_t::flags::SAVE_UNSUPPORTED) ? _("Support Save\tNo\n")                : _("Support Save\tYes\n"));
	str << ((flags.machine_flags() & ORIENTATION_SWAP_XY)                 ? _("Screen Orientation\tVertical\n")    : _("Screen Orientation\tHorizontal\n"));
	bool found = false;
	for (romload::region const &region : romload::entries(driver.rom).get_regions())
	{
		if (region.is_diskdata())
		{
			found = true;
			break;
		}
	}
	str << (found ? _("Requires CHD\tYes\n") : _("Requires CHD\tNo\n"));

	// audit the game first to see if we're going to work
	if (ui().options().info_audit())
	{
		driver_enumerator enumerator(machine().options(), driver);
		enumerator.next();
		media_auditor auditor(enumerator);
		media_auditor::summary summary = auditor.audit_media(AUDIT_VALIDATE_FAST);
		media_auditor::summary summary_samples = auditor.audit_samples();

		// if everything looks good, schedule the new driver
		if (audit_passed(summary))
			str << _("Media Audit Result\tOK\n");
		else
			str << _("Media Audit Result\tBAD\n");

		if (summary_samples == media_auditor::NONE_NEEDED)
			str << _("Samples Audit Result\tNone Needed\n");
		else if (audit_passed(summary_samples))
			str << _("Samples Audit Result\tOK\n");
		else
			str << _("Samples Audit Result\tBAD\n");
	}
	else
	{
		str << _("Media Audit\tDisabled\nSamples Audit\tDisabled\n");
	}

	util::stream_format(str, _("Source File\t%1$s\n"), info_xml_creator::format_sourcefile(driver.type.source()));

	buffer = std::move(str).str();
}

} // namespace ui
