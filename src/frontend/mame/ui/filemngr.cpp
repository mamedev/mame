// license:BSD-3-Clause
// copyright-holders:Nathan Woods
/*********************************************************************

    ui/filemngr.cpp

    MESS's clunky built-in file manager

    TODO
        - Restrict directory listing by file extension

*********************************************************************/

#include "emu.h"
#include "ui/filemngr.h"

#include "ui/filesel.h"
#include "ui/floppycntrl.h"
#include "ui/imgcntrl.h"
#include "ui/prscntrl.h"
#include "ui/miscmenu.h"
#include "ui/ui.h"

#include "softlist.h"

#include <string_view>
#include <unordered_set>
#include <utility>


namespace ui {

/***************************************************************************
    FILE MANAGER
***************************************************************************/

//-------------------------------------------------
//  ctor
//-------------------------------------------------

menu_file_manager::menu_file_manager(mame_ui_manager &mui, render_target &target, std::string &&warnings)
	: menu(mui, target)
	, m_warnings(std::move(warnings))
	, m_selected_device(nullptr)
{
	// The warning string is used when accessing from the force_file_manager call, i.e.
	// when the file manager is loaded top front in the case of mandatory image devices
	set_heading(_("Media Control"));
}


//-------------------------------------------------
//  dtor
//-------------------------------------------------

menu_file_manager::~menu_file_manager()
{
}


//-------------------------------------------------
//  recompute_metrics - recompute metrics
//-------------------------------------------------

void menu_file_manager::recompute_metrics(uint32_t width, uint32_t height, float aspect)
{
	menu::recompute_metrics(width, height, aspect);

	if (!m_warnings.empty())
	{
		m_warnings_layout.reset();

		float const max_width(1.0F - (4.0F * lr_border()));
		m_warnings_layout.emplace(create_layout(max_width, text_layout::text_justify::LEFT));
		m_warnings_layout->add_text(m_warnings, ui().colors().text_color());

		set_custom_space(0.0F, 0.0F, float(m_warnings_layout->lines() + 3), 6.0F);
	}
	else
	{
		set_custom_space(0.0F, 0.0F, 3.0F, 3.0F);
	}
}


//-------------------------------------------------
//  custom_render - perform our special rendering
//-------------------------------------------------

void menu_file_manager::custom_render(uint32_t flags, void *selectedref, float top, float bottom, float origx1, float origy1, float origx2, float origy2)
{
	// access the path
	if (m_selected_device && m_selected_device->exists())
	{
		if (m_selected_device->has_preset_images_selection())
		{
			extra_text_render(
					top, (3.0F * tb_border()) + line_height(), origx1, origy1, origx2, origy2,
					std::string_view(),
					util::string_format(_("%1$s preset %2$u"), m_selected_device->filename(), m_selected_device->current_preset_image_id() + 1));
		}
		else if (!m_selected_device->loaded_through_softlist())
		{
			extra_text_render(
					top, (3.0F * tb_border()) + line_height(), origx1, origy1, origx2, origy2,
					std::string_view(),
					m_selected_device->filename());
		}
		else
		{
			software_info const &swinfo(*m_selected_device->software_entry());
			unsigned const lines((swinfo.supported() == software_support::SUPPORTED) ? 2 : 3);
			std::string const line2(util::string_format(_("%1$s, %2$s"), swinfo.publisher(), swinfo.year()));
			std::string_view text[3];
			text[0] = swinfo.longname();
			text[1] = line2;
			switch (swinfo.supported())
			{
			case software_support::UNSUPPORTED:
				text[2] = _("Not supported");
				break;
			case software_support::PARTIALLY_SUPPORTED:
				text[2] = _("Partially supported");
				break;
			case software_support::SUPPORTED:
				break;
			}
			draw_text_box(
					std::begin(text), std::next(std::begin(text), lines),
					origx1, origx2, origy2 + tb_border(), origy2 + (lines * line_height()) + (3.0F * tb_border()),
					text_layout::text_justify::CENTER, text_layout::word_wrapping::NEVER, false,
					ui().colors().text_color(), ui().colors().background_color());
		}
	}

	// show the warnings if any
	if (m_warnings_layout)
	{
		float const warnings_x1(((1.0F - m_warnings_layout->actual_width()) * 0.5F) - lr_border());
		float const warnings_x2(((1.0F + m_warnings_layout->actual_width()) * 0.5F) + lr_border());
		float const warnings_y(origy2 + (4.0F * tb_border()) + line_height());
		draw_shadow(warnings_x1, warnings_y, warnings_x2, origy2 + bottom);
		ui().draw_outlined_box(
				container(),
				warnings_x1, warnings_y, warnings_x2, origy2 + bottom,
				ui().colors().background_color(), false);
		m_warnings_layout->emit(
				container(),
				(1.0F - m_warnings_layout->actual_width()) * 0.5F,
				origy2 + (5.0F * tb_border()) + line_height());
	}

}


void menu_file_manager::fill_image_line(device_image_interface &img, std::string &instance, std::string &filename)
{
	// get the image type/id
	instance = string_format("%s (%s)", img.instance_name(), img.brief_instance_name());

	if (!img.basename())
	{
		filename = "---";
	}
	else if (!img.loaded_through_softlist())
	{
		filename = img.basename();
	}
	else
	{
		// if the image has been loaded through softlist, also show the loaded part
		// also check if this part has a specific part_id (e.g. "Map Disc", "Bonus Disc", etc.)
		software_part const *const part = img.part_entry();
		auto const partid = img.get_feature("part_id");
		if (partid)
			filename = string_format(_("%1$s:%2$s (%3$s)"), img.basename(), part->name(), partid);
		else
			filename = string_format(_("%1$s:%2$s"), img.basename(), part->name());
	}
}

//-------------------------------------------------
//  populate
//-------------------------------------------------

void menu_file_manager::populate()
{
	m_notifiers.clear();

	// cycle through all devices for this system
	bool missing_mandatory = false;
	std::string tmp_inst, tmp_name;
	device_t *prev_parent = nullptr;
	for (device_t &dev : device_enumerator(machine().root_device()))
	{
		// check whether it owns an image interface
		for (device_image_interface &scan : image_interface_enumerator(dev, 1))
		{
			if ((&scan.device() == &dev) || (!scan.has_preset_images_selection() && !scan.user_loadable()))
				continue;

			// check whether we already had some devices with the same owner: if not, output the owner tag!
			if (&dev != prev_parent)
			{
				item_append(string_format(_("[root%1$s]"), dev.tag()), FLAG_UI_HEADING | FLAG_DISABLE, nullptr);
				prev_parent = &dev;
			}

			if (scan.has_preset_images_selection())
			{
				int const index = item_append(scan.image_type_name(), scan.preset_images_list()[scan.current_preset_image_id()], 0, (void *)&scan);
				m_notifiers.emplace_back(scan.add_media_change_notifier(
						[this, index, &scan] (device_image_interface::media_change_event ev)
						{
							item(index).set_subtext(scan.preset_images_list()[scan.current_preset_image_id()]);
						}));
			}
			else if (scan.user_loadable())
			{
				if (!scan.basename() && scan.must_be_loaded())
					missing_mandatory = true;

				// finally, append the image interface to the menu
				fill_image_line(scan, tmp_inst, tmp_name);
				int const index = item_append(std::move(tmp_inst), std::move(tmp_name), 0, (void *)&scan);
				m_notifiers.emplace_back(scan.add_media_change_notifier(
						[this, index, &scan] (device_image_interface::media_change_event ev)
						{
							std::string text, subtext;
							fill_image_line(scan, text, subtext);
							item(index).set_subtext(std::move(subtext));
						}));
			}
		}
	}
	item_append(menu_item_type::SEPARATOR);

	if (m_warnings.empty() || !missing_mandatory)
		item_append(m_warnings.empty() ? _("Reset System") : _("Start System"), 0, (void *)1);
}


//-------------------------------------------------
//  handle
//-------------------------------------------------

bool menu_file_manager::handle(event const *ev)
{
	bool result = false;

	if (ev)
	{
		if (uintptr_t(ev->itemref) == 1)
		{
			if (m_selected_device)
			{
				m_selected_device = nullptr;
				result = true;
			}

			if (IPT_UI_SELECT == ev->iptkey)
				machine().schedule_hard_reset();
		}
		else
		{
			if (ev->itemref != m_selected_device)
			{
				m_selected_device = (device_image_interface *)ev->itemref;
				result = true;
			}

			if (m_selected_device && (IPT_UI_SELECT == ev->iptkey))
			{
				if (m_selected_device->has_preset_images_selection())
				{
					menu::stack_push<menu_control_device_preset>(ui(), target(), *m_selected_device);
				}
				else
				{
					floppy_image_device *floppy_device = dynamic_cast<floppy_image_device *>(m_selected_device);
					if (floppy_device)
						menu::stack_push<menu_control_floppy_image>(ui(), target(), *floppy_device);
					else
						menu::stack_push<menu_control_device_image>(ui(), target(), *m_selected_device);
				}
			}
		}
	}
	else
	{
		auto const selected = get_selection_ref();
		if (selected && (uintptr_t(selected) != 1) && (selected != m_selected_device))
		{
			m_selected_device = (device_image_interface *)selected;
			result = true;
		}
	}

	return result;
}

// force file manager menu
void menu_file_manager::force_file_manager(mame_ui_manager &mui, render_target &target, std::string &&warnings)
{
	// drop any existing menus and start the file manager
	menu::stack_reset(mui);
	menu::stack_push_special_main<menu_file_manager>(mui, target, std::move(warnings));
	mui.show_menu(target);

	// make sure MAME is paused
	mui.machine().pause();
}

} // namespace ui
