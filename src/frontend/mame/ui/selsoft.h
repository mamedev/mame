// license:BSD-3-Clause
// copyright-holders:Maurizio Petrarota, Vas Crabb
/***************************************************************************

    ui/selsoft.h

    UI software menu.

***************************************************************************/
#ifndef MAME_FRONTEND_UI_SELSOFT_H
#define MAME_FRONTEND_UI_SELSOFT_H

#pragma once

#include "ui/selmenu.h"
#include "ui/utils.h"

#include "lrucache.h"

#include <map>
#include <memory>
#include <string>
#include <vector>


namespace ui {

// Menu Class
class menu_select_software : public menu_select_launch
{
public:
	menu_select_software(mame_ui_manager &mui, render_target &target, ui_system_info const &system);
	virtual ~menu_select_software() override;

protected:
	virtual void recompute_metrics(uint32_t width, uint32_t height, float aspect) override;

	virtual void menu_deactivated() override;

private:
	using filter_map = std::map<software_filter::type, software_filter::ptr>;
	using icon_cache = texture_lru<ui_software_info const *>;

	struct search_item;
	class machine_data;

	virtual void populate() override;
	virtual bool handle(event const *ev) override;

	// drawing
	virtual void draw_left_panel(u32 flags) override;
	virtual render_texture *get_icon_texture(int linenum, void *selectedref) override;

	// get selected software and/or driver
	virtual void get_selection(ui_software_info const *&software, ui_system_info const *&system) const override;
	virtual void show_config_menu(int index) override;

	// text for the header, and for the info under the list
	virtual void make_topbox_text(std::string &title, std::string &filter) const override;
	virtual std::string make_software_description(ui_software_info const &software, ui_system_info const *system) const override;
	// the signs at the right of a row of the list
	virtual bool item_is_favorite(void *itemref) const override;
	virtual bool item_has_info(void *itemref) override;

	// filter navigation
	virtual void filter_selected(int index) override;

	// toolbar
	virtual void inkey_export() override { throw false; }

	// handlers
	bool inkey_select(const event *menu_event);

	std::map<std::string, std::string>  m_icon_paths;
	ui_system_info const                &m_system;
	std::shared_ptr<machine_data>       m_data;

	std::vector<std::reference_wrapper<ui_software_info const> > m_displaylist;

	// what was found about the information on the items of the list, by item
	util::lru_cache_map<void const *, bool> m_has_info;
};

} // namespace ui

#endif // MAME_FRONTEND_UI_SELSOFT_H
