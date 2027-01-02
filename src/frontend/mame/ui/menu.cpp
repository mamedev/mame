// license:BSD-3-Clause
// copyright-holders:Nicola Salmoria, Aaron Giles, Nathan Woods, Maurizio Petrarota
/*********************************************************************

    ui/menu.cpp

    Internal MAME menus for the user interface.

*********************************************************************/

#include "emu.h"
#include "ui/menu.h"

#include "ui/ui.h"

#include "cheat.h"
#include "mame.h"

#include "corestr.h"
#include "drivenum.h"
#include "fileio.h"
#include "rendutil.h"
#include "uiinput.h"

#include "osdepend.h"

#include <cassert>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <type_traits>


namespace ui {

/***************************************************************************
    INLINE FUNCTIONS
***************************************************************************/

menu::global_state &menu::get_global_state(mame_ui_manager &ui)
{
	return ui.get_session_data<menu, global_state_wrapper>(ui);
}

//-------------------------------------------------
//  exclusive_input_pressed - return true if the
//  given key is pressed and we haven't already
//  reported a key
//-------------------------------------------------

bool menu::exclusive_input_pressed(int &iptkey, int key, int repeat)
{
	if ((iptkey == IPT_INVALID) && machine().ui_input().pressed_repeat(key, repeat))
	{
		iptkey = key;
		return true;
	}
	else
	{
		return false;
	}
}



/***************************************************************************
    CORE SYSTEM MANAGEMENT
***************************************************************************/

menu::global_state::global_state(mame_ui_manager &ui)
	: widgets_manager(ui.machine().render())
	, m_ui(ui)
	, m_bgrnd_bitmap()
	, m_bgrnd_texture(nullptr, ui.machine().render())
	, m_stack()
	, m_free()
	, m_hide(false)
	, m_target(nullptr)
	, m_current_pointer(-1)
	, m_pointer_type(ui_event::pointer::UNKNOWN)
	, m_pointer_buttons(0U)
	, m_pointer_x(-1.0F)
	, m_pointer_y(-1.0F)
	, m_pointer_hit(false)
{
	render_manager &render(ui.machine().render());

	// create a texture for main menu background
	m_bgrnd_texture.reset(render.texture_alloc(render_texture::hq_scale));
	if (ui.options().use_background_image() && (&ui.machine().system() == &GAME_NAME(___empty)))
	{
		m_bgrnd_bitmap = std::make_unique<bitmap_argb32>(0, 0);
		emu_file backgroundfile(".", OPEN_FLAG_READ);
		if (!backgroundfile.open("background.jpg"))
		{
			render_load_jpeg(*m_bgrnd_bitmap, backgroundfile);
			backgroundfile.close();
		}

		if (!m_bgrnd_bitmap->valid() && !backgroundfile.open("background.png"))
		{
			render_load_png(*m_bgrnd_bitmap, backgroundfile);
			backgroundfile.close();
		}

		if (m_bgrnd_bitmap->valid())
			m_bgrnd_texture->set_bitmap(*m_bgrnd_bitmap, m_bgrnd_bitmap->cliprect(), TEXFORMAT_ARGB32);
		else
			m_bgrnd_bitmap->reset();
	}
}


menu::global_state::~global_state()
{
	stack_reset();
	clear_free_list();
}


void menu::global_state::stack_push(std::unique_ptr<menu> &&menu)
{
	if (m_stack && m_stack->is_active())
	{
		m_stack->m_active = false;
		m_stack->menu_deactivated();
	}
	menu->m_parent = std::move(m_stack);
	m_stack = std::move(menu);

	ui_event uievt;
	while (m_stack->machine().ui_input().pop_event(&uievt))
	{
		switch (uievt.event_type)
		{
		case ui_event::type::POINTER_UPDATE:
		case ui_event::type::POINTER_LEAVE:
		case ui_event::type::POINTER_ABORT:
			use_pointer(m_stack->target(), m_stack->container(), uievt);
			break;
		default:
			break;
		}
	}
	m_stack->machine().ui_input().reset();
}


void menu::global_state::stack_pop()
{
	if (m_stack)
	{
		if (m_stack->is_one_shot())
			m_hide = true;
		if (m_stack->is_active())
		{
			m_stack->m_active = false;
			m_stack->menu_deactivated();
		}
		m_stack->menu_dismissed();
		std::unique_ptr<menu> menu(std::move(m_stack));
		m_stack = std::move(menu->m_parent);
		menu->m_parent = std::move(m_free);
		m_free = std::move(menu);

		ui_event uievt;
		while (m_free->machine().ui_input().pop_event(&uievt))
		{
			switch (uievt.event_type)
			{
			case ui_event::type::POINTER_UPDATE:
			case ui_event::type::POINTER_LEAVE:
			case ui_event::type::POINTER_ABORT:
				use_pointer(m_free->target(), m_free->container(), uievt);
				break;
			default:
				break;
			}
		}
		m_free->machine().ui_input().reset();
	}
}


void menu::global_state::stack_reset()
{
	while (m_stack)
		stack_pop();
}


void menu::global_state::clear_free_list()
{
	// free stack is in reverse order - unwind it properly
	std::unique_ptr<menu> reversed;
	while (m_free)
	{
		std::unique_ptr<menu> menu(std::move(m_free));
		m_free = std::move(menu->m_parent);
		menu->m_parent = std::move(reversed);
		reversed = std::move(menu);
	}
	while (reversed)
		reversed = std::move(reversed->m_parent);
}


bool menu::global_state::stack_has_special_main_menu() const
{
	for (auto menu = m_stack.get(); menu != nullptr; menu = menu->m_parent.get())
	{
		if (menu->is_special_main_menu())
			return true;
	}
	return false;
}


uint32_t menu::global_state::ui_handler()
{
	while (true)
	{
		// ensure topmost menu is active - need a loop because it could push another menu
		while (m_stack && !m_stack->is_active())
		{
			assert(m_target);
			m_stack->activate_menu(*m_target);
			if (m_stack && m_stack->is_active())
			{
				// menu activated - draw it to ensure it's on-screen before it can process input
				m_stack->check_metrics();
				m_stack->do_rebuild();
				m_stack->validate_selection(1);
				m_stack->do_draw_menu();
				assert(m_stack);
				assert(m_stack->is_active());

				// display pointer if appropriate
				mame_ui_manager::display_pointer pointers[1]{ { m_stack->target(), m_pointer_type, m_pointer_x, m_pointer_y } };
				if ((0 <= m_current_pointer) && (ui_event::pointer::TOUCH != m_pointer_type))
					m_ui.set_pointers(std::begin(pointers), std::end(pointers));
				else
					m_ui.set_pointers(std::begin(pointers), std::begin(pointers));

				return mame_ui_manager::HANDLER_UPDATE;
			}
		}

		// update the menu state
		m_hide = false;
		bool need_update(m_stack && m_stack->do_handle());

		// clear up anything pending being released
		clear_free_list();

		// if the menus are to be hidden, return a cancel here
		if (m_ui.is_menu_active() && (m_hide || !m_stack))
		{
			if (m_stack)
			{
				if (m_stack->is_one_shot())
				{
					stack_pop();
				}
				else if (m_stack->is_active())
				{
					m_stack->m_active = false;
					m_stack->menu_deactivated();
				}
			}

			// forget about pointers while menus aren't handling events
			m_current_pointer = -1;
			m_pointer_type = ui_event::pointer::UNKNOWN;
			m_pointer_buttons = 0U;
			m_pointer_x = -1.0F;
			m_pointer_y = -1.0F;
			m_pointer_hit = false;

			return mame_ui_manager::HANDLER_CANCEL;
		}

		// if the menu is still active, draw it, otherwise try again
		if (m_stack->is_active())
		{
			m_stack->do_draw_menu();

			// display pointer if appropriate
			mame_ui_manager::display_pointer pointers[1]{ { m_stack->target(), m_pointer_type, m_pointer_x, m_pointer_y } };
			if ((0 <= m_current_pointer) && (ui_event::pointer::TOUCH != m_pointer_type))
				m_ui.set_pointers(std::begin(pointers), std::end(pointers));
			else
				m_ui.set_pointers(std::begin(pointers), std::begin(pointers));

			return need_update ? mame_ui_manager::HANDLER_UPDATE : 0;
		}
	}
}


std::pair<bool, bool> menu::global_state::use_pointer(render_target &target, render_container &container, ui_event const &uievt)
{
	if (&target != uievt.target)
		return std::make_pair(false, false);

	switch (uievt.event_type)
	{
	case ui_event::type::POINTER_UPDATE:
		// if it's our current pointer, just update it
		if (uievt.pointer_id == m_current_pointer)
		{
			assert(uievt.pointer_type == m_pointer_type);
			assert(uievt.pointer_buttons == ((m_pointer_buttons & ~uievt.pointer_released) | uievt.pointer_pressed));

			m_pointer_buttons = uievt.pointer_buttons;
			m_pointer_hit = target.map_point_container(
					uievt.pointer_x,
					uievt.pointer_y,
					container,
					m_pointer_x,
					m_pointer_y);
			return std::make_pair(true, false);
		}

		// don't change if the current pointer has buttons pressed and this one doesn't
		if ((0 > m_current_pointer) || (!m_pointer_buttons && (!m_pointer_hit || uievt.pointer_pressed)))
		{
			float x, y;
			bool const hit(target.map_point_container(uievt.pointer_x, uievt.pointer_y, container, x, y));
			if ((0 > m_current_pointer) || uievt.pointer_pressed || (!m_pointer_hit && hit))
			{
				m_current_pointer = uievt.pointer_id;
				m_pointer_type = uievt.pointer_type;
				m_pointer_buttons = uievt.pointer_buttons;
				m_pointer_x = x;
				m_pointer_y = y;
				m_pointer_hit = hit;
				return std::make_pair(true, true);
			}
		}

		// keep current pointer
		return std::make_pair(false, false);

	case ui_event::type::POINTER_LEAVE:
	case ui_event::type::POINTER_ABORT:
		// irrelevant if it isn't our current pointer
		if (uievt.pointer_id != m_current_pointer)
			return std::make_pair(false, false);

		assert(uievt.pointer_type == m_pointer_type);
		assert(uievt.pointer_released == m_pointer_buttons);

		// keep the coordinates where we lost the pointer
		m_current_pointer = -1;
		m_pointer_buttons = 0U;
		m_pointer_hit = target.map_point_container(
				uievt.pointer_x,
				uievt.pointer_y,
				container,
				m_pointer_x,
				m_pointer_y);
		return std::make_pair(true, false);

	default:
		std::abort();
	}
}



/***************************************************************************
    CORE MENU MANAGEMENT
***************************************************************************/

//-------------------------------------------------
//  menu - menu constructor
//-------------------------------------------------

menu::menu(mame_ui_manager &mui, render_target &target)
	: m_global_state(get_global_state(mui))
	, m_ui(mui)
	, m_target(&target)
	, m_parent()
	, m_heading()
	, m_items()
	, m_rebuilding(false)
	, m_last_size(0, 0)
	, m_last_aspect(0.0F)
	, m_last_epoch(0U)
	, m_line_height(0.0F)
	, m_line_width(0.0F)
	, m_row_height(0.0F)
	, m_text_offset(0.0F)
	, m_gutter_width(0.0F)
	, m_tb_border(0.0F)
	, m_lr_border(0.0F)
	, m_lr_arrow_width(0.0F)
	, m_ud_arrow_width(0.0F)
	, m_items_left(0.0F)
	, m_items_right(0.0F)
	, m_items_top(0.0F)
	, m_items_bottom(0.0F)
	, m_adjust_top(0.0F)
	, m_adjust_bottom(0.0F)
	, m_decrease_left(0.0F)
	, m_increase_left(0.0F)
	, m_scrollbar(mui)
	, m_scrollbars()
	, m_scrollbar_hit(nullptr)
	, m_scroll_drag(false)
	, m_items_drawn(false)
	, m_pointer_state(track_pointer::IDLE)
	, m_pointer_down(0.0F, 0.0F)
	, m_pointer_updated(0.0F, 0.0F)
	, m_pointer_line(0)
	, m_pointer_repeat(std::chrono::steady_clock::time_point::min())
	, m_accumulated_wheel(0)
	, m_process_flags(0)
	, m_selected(0)
	, m_special_main_menu(false)
	, m_one_shot(false)
	, m_needs_prev_menu_item(true)
	, m_active(false)
	, m_resetpos(0)
	, m_resetref(nullptr)
{
	assert(target.ui_container());

	reset(reset_options::SELECT_FIRST);

	top_line = 0;
	m_visible_lines = 0;

	// the items of the menu are the first of the lists it shows that may scroll
	m_scrollbars.push_back(&m_scrollbar);
}


//-------------------------------------------------
//  ~menu - menu destructor
//-------------------------------------------------

menu::~menu()
{
}


//-------------------------------------------------
//  reset - free all items in the menu
//-------------------------------------------------

void menu::reset(reset_options options)
{
	// don't accept pointer input until the menu has been redrawn
	m_items_drawn = false;
	if (track_pointer::IDLE != m_pointer_state)
		m_pointer_state = track_pointer::COMPLETED;

	// based on the reset option, set the reset info
	m_resetpos = 0;
	m_resetref = nullptr;
	if (options == reset_options::REMEMBER_POSITION)
		m_resetpos = m_selected;
	else if (options == reset_options::REMEMBER_REF)
		m_resetref = get_selection_ref();

	// reset the item count back to 0
	m_items.clear();
	m_selected = 0;
}


//-------------------------------------------------
//  set_special_main_menu - set whether the
//  menu has special needs
//-------------------------------------------------

void menu::set_special_main_menu(bool special)
{
	m_special_main_menu = special;
}


//-------------------------------------------------
//  item_append - append a new item to the
//  end of the menu
//-------------------------------------------------

int menu::item_append(menu_item_type type, uint32_t flags)
{
	assert(menu_item_type::SEPARATOR == type);
	if (type == menu_item_type::SEPARATOR)
		return item_append(MENU_SEPARATOR_ITEM, flags, nullptr, menu_item_type::SEPARATOR);
	else
		return -1;
}

//-------------------------------------------------
//  item_append - append a new item to the
//  end of the menu
//-------------------------------------------------

int menu::item_append(std::string &&text, std::string &&subtext, uint32_t flags, void *ref, menu_item_type type, menu_item_color_state color_state)
{
	assert(m_rebuilding);

	// allocate a new item and populate it
	menu_item pitem(type, ref, flags);
	pitem.set_text(std::move(text));
	pitem.set_subtext(std::move(subtext));
	pitem.set_color_state(color_state);

	// append to array
	auto index = m_items.size();
	if (!m_items.empty() && m_needs_prev_menu_item)
	{
		m_items.emplace(m_items.end() - 1, std::move(pitem));
		--index;
	}
	else
	{
		m_items.emplace_back(std::move(pitem));
	}

	// update the selection if we need to
	if ((m_resetpos == index) || (m_resetref && (m_resetref == ref)))
		m_selected = index;
	if (m_resetpos == (m_items.size() - 1))
		m_selected = m_items.size() - 1;

	return int(std::make_signed_t<decltype(index)>(index));
}


//-------------------------------------------------
//  item_append_on_off - append a new "On"/"Off"
//  item to the end of the menu
//-------------------------------------------------

int menu::item_append_on_off(const std::string &text, bool state, uint32_t flags, void *ref, menu_item_type type)
{
	if (flags & FLAG_DISABLE)
		ref = nullptr;
	else
		flags |= state ? FLAG_LEFT_ARROW : FLAG_RIGHT_ARROW;

	return item_append(std::string(text), state ? _("On") : _("Off"), flags, ref, type, state ? menu_item_color_state::ON : menu_item_color_state::OFF);
}


//-------------------------------------------------
//  set_custom_space - set space required for
//  custom rendering above and below menu
//-------------------------------------------------

void menu::set_custom_space(float top_lines, float top_borders, float bottom_lines, float bottom_borders, bool top_on_box)
{
	m_custom_rows = false;
	m_customtop_lines = top_lines;
	m_customtop_borders = top_borders;
	m_custombottom_lines = bottom_lines;
	m_custombottom_borders = bottom_borders;
	m_customtop_on_box = top_on_box;
}


//-------------------------------------------------
//  set_custom_rows - the same for lines that each take a row
//-------------------------------------------------

void menu::set_custom_rows(float top_rows, float top_borders, float bottom_rows, float bottom_borders)
{
	set_custom_space(top_rows, top_borders, bottom_rows, bottom_borders);
	m_custom_rows = true;
}


//-------------------------------------------------
//  set_selection - changes the index
//  of the currently selected menu item
//-------------------------------------------------

void menu::set_selection(void *selected_itemref)
{
	m_selected = -1;
	for (int itemnum = 0; itemnum < m_items.size(); itemnum++)
	{
		if (m_items[itemnum].ref() == selected_itemref)
		{
			m_selected = itemnum;
			break;
		}
	}
}



/***************************************************************************
    INTERNAL MENU PROCESSING
***************************************************************************/

//-------------------------------------------------
//  do_draw_menu - draw a menu
//-------------------------------------------------

void menu::do_draw_menu()
{
	// if we're not running the emulation, draw parent menus in the background
	auto const draw_parent =
			[] (auto &self, menu *parent) -> bool
			{
				if (!parent || !(parent->is_special_main_menu() || self(self, parent->m_parent.get())))
					return false;
				else
				{
					// it may have missed a change of the font size or the padding made below it
					parent->check_metrics();
					parent->draw_box_shadows();
					parent->draw(PROCESS_NOINPUT);
				}
				return true;
			};
	if (draw_parent(draw_parent, m_parent.get()))
		container().add_rect(0.0F, 0.0F, 1.0F, 1.0F, ui().colors().overlay_color(), PRIMFLAG_BLENDMODE(BLENDMODE_ALPHA));

	// the shadows of the boxes drawn last go first, under everything
	draw_box_shadows();
	draw(m_process_flags);
}

//-------------------------------------------------
//  deemphasis_color - resolve the color for
//  deemphasized item text in the current context
//-------------------------------------------------

rgb_t menu::deemphasis_color(uint32_t flags) const
{
	if (menu_color_context::SELECTION == color_context())
		return ui().colors().clone_color();
	else if (flags & FLAG_DISABLE)
		return ui().colors().unavailable_color();
	else
		return ui().colors().config_deemphasized_color();
}

//-------------------------------------------------
//  draw - draw the menu itself
//-------------------------------------------------

void menu::draw(uint32_t flags)
{
	bool const customonly = (flags & PROCESS_CUSTOM_ONLY);
	float const panel_lr_border = 2.0F * lr_border();
	float const panel_tb_border = 2.0F * tb_border();
	float const max_width = 1.0F - ((panel_lr_border + (x_aspect() * line_width())) * 2.0F);

	if (is_special_main_menu())
		draw_background();

	// compute the width and height of the full menu, its height in the rows its items take
	int const item_count(int(m_items.size()));
	int const total_rows(item_rows(item_count));
	float visible_width = 0;
	float visible_main_menu_height = m_row_height * total_rows;
	for (auto const &pitem : m_items)
	{
		// compute width of left hand side
		float total_width = gutter_width() + get_string_width(pitem.text()) + gutter_width();

		// a value that is adjusted leaves room for the arrow at the end of the line whether it has one or not, so that
		// the menu and the value stay where they are; the arrow on the left of a value stands in the gutter between the
		// value and the text
		if (!pitem.subtext().empty())
		{
			total_width += 2.0F * gutter_width() + get_string_width(pitem.subtext());
			if (pitem.flags() & (FLAG_LEFT_ARROW | FLAG_RIGHT_ARROW))
				total_width += lr_arrow_width() + (0.5F * gutter_width());
		}
		else if (pitem.flags() & FLAG_UI_HEADING)
			total_width += 4.0F * ud_arrow_width();

		// track the maximum
		visible_width = std::max(total_width, visible_width);
	}

	// lay out the heading if present
	std::optional<text_layout> heading_layout;
	if (m_heading)
	{
		// what a scrollbar would take is left out, so that the heading keeps clear of it if the list scrolls
		heading_layout.emplace(create_layout(max_width - (ui().scrollbar_column() * x_aspect()) - (gutter_width() * 2.0F), text_layout::text_justify::CENTER));
		heading_layout->add_text(*m_heading, ui().colors().colored_text_color());

		// readjust visible width if heading width exceeds that of the menu
		visible_width = std::max(gutter_width() + heading_layout->actual_width() + gutter_width(), visible_width);
	}

	// the lines that fit are counted from the sizes free of rounding, so that they are as many at every size of the
	// target
	float const heading_height(heading_layout ? (heading_layout->actual_height() + (tb_border() * 2.0F)) : 0.0F);
	float const on_box(heading_height + (customtop_on_box() ? get_customtop() : 0.0F));
	float const top_extra_menu_height = get_customtop() + heading_height;
	float const visible_extra_menu_height = top_extra_menu_height + get_custombottom();
	float const exact_top_extra(exact_customtop() + (heading_layout ? (float(heading_layout->lines()) * ui().target_font_height()) + (2.0F * ui().box_tb_border()) : 0.0F));
	float const exact_visible_extra(exact_top_extra + exact_custombottom());

	// if the menu and extra menu won't fit, take away part of the regular menu, it will scroll
	// (leaving a margin for TVs that overscan)
	float const exact_available_height = 1.0F - 2.0F * (0.04F + (2.0F * ui().box_tb_border()));
	float const exact_row(ui().target_row_height());
	float const exact_main_height(exact_row * float(total_rows));
	m_visible_lines = std::min(
			int((exact_main_height + exact_visible_extra > exact_available_height)
					? std::floor((exact_available_height - exact_visible_extra) / exact_row)
					: float(total_rows)),
			total_rows);
	visible_main_menu_height = float(m_visible_lines) * m_row_height;

	// a list that scrolls gives up a column at its right for its scrollbar
	float const scroll_column((total_rows > m_visible_lines) ? (ui().scrollbar_column() * x_aspect()) : 0.0F);

	// add a little bit of slop for rounding
	visible_width += 0.01F;
	visible_main_menu_height += 0.01F;

	// if we are too wide or too tall, clamp it down, the column of the scrollbar included
	visible_width = std::min(visible_width, max_width - scroll_column) + scroll_column;

	// compute top/left of inner menu area by centering
	float const visible_left = (1.0F - visible_width) * 0.5F;
	m_items_top = ((1.0F - visible_main_menu_height - visible_extra_menu_height) * 0.5F) + top_extra_menu_height;
	if (m_last_size.second != 0)
		m_items_top = std::round(m_items_top * float(m_last_size.second)) / float(m_last_size.second);

	// first add us a box
	float const x1 = visible_left - panel_lr_border;
	float const y1 = m_items_top - panel_tb_border;
	float const x2 = visible_left + visible_width + panel_lr_border;
	float const y2 = m_items_top + visible_main_menu_height + panel_tb_border;
	m_items_bottom = y2;
	if (!customonly)
	{
		// the shadow of the pile goes first, so that it lies under no box
		float const pile_top(y1 - on_box);
		ui().painter().shadow(container(), x1, pile_top, x2, y2, ui().box_radius());
		if (heading_layout)
		{
			draw_title_box(x1, pile_top, x2, heading_layout->actual_height() + tb_border(), ui().colors().accent_color(), box_corners::TOP);
			heading_layout->emit(container(), (1.0F - heading_layout->width()) * 0.5F, pile_top + tb_border());
		}

		// the corners in which what lies on the box joins it are square
		ui().draw_outlined_box(
				container(),
				x1, y1,
				x2, y2,
				ui().colors().background_color(), false,
				on_box ? box_corners::BOTTOM : box_corners::ALL);
	}

	int const last_top(std::max(total_rows - m_visible_lines, 0));
	if (item_count)
	{
		int const selected_row(item_rows(m_selected + 1) - 1);
		if ((selected_row >= (top_line + m_visible_lines)) || (selected_row < top_line))
			top_line = selected_row - (m_visible_lines / 2);
		if ((top_line < 0) || is_first_selected())
			top_line = 0;
		else if ((last_top <= top_line) || is_last_selected())
			top_line = last_top;
	}
	else
	{
		top_line = 0;
	}

	// determine effective positions, clear of the column of the scrollbar
	float const effective_width = visible_width - (2.0F * gutter_width()) - scroll_column;
	float const effective_left = visible_left + gutter_width();

	// loop over visible lines
	bool selected_subitem_too_big = false;
	// the scrollbar takes the right of the column the list gives up for it, next to the border of the box
	float const scroll_right(x2 - lr_border());
	m_items_left = x1 + lr_border();
	m_items_right = scroll_right - scroll_column;
	if (customonly)
	{
		m_items_drawn = false;
		switch (m_pointer_state)
		{
		case track_pointer::IDLE:
		case track_pointer::IGNORED:
		case track_pointer::COMPLETED:
		case track_pointer::CUSTOM:
			break;
		case track_pointer::TRACK_LINE:
		case track_pointer::SCROLL:
		case track_pointer::ADJUST:
		case track_pointer::SCROLLBAR:
			m_pointer_state = track_pointer::COMPLETED;
		}
	}
	else
	{
		m_adjust_top = 1.0F;
		m_adjust_bottom = 0.0F;
		m_decrease_left = -1.0F;
		m_increase_left = -1.0F;
		m_items_drawn = true;

		// the scrollbar of the items takes the column the list gives up for it
		m_scrollbar.layout(
				m_items_right, m_items_top, scroll_right, m_items_top + (float(m_visible_lines) * m_row_height),
				total_rows, m_visible_lines, top_line);
		m_scrollbar.draw(container(), scrollbar_active(m_scrollbar));

		// keep dividers faint so they don't compete with the selection ring
		rgb_t separator(ui().colors().text_color());
		separator.set_a(0x40);
		for (int linenum = 0; linenum < m_visible_lines; linenum++)
		{
			int const rownum(top_line + linenum);
			int const itemnum(row_item(rownum));
			menu_item const &pitem = m_items[itemnum];
			std::string_view const itemtext = pitem.text();
			ui_colors::color_pair const &normal(ui().colors().normal());
			float const line_y0 = m_items_top + (float(linenum) * m_row_height);
			float const line_y1 = line_y0 + m_row_height;
			float const line_mid = line_y0 + (0.5F * m_row_height);
			float const text_y = line_y0 + m_text_offset;

			// the row over a heading is empty
			if (is_heading_gap(itemnum, rownum))
				continue;

			// work out what we're dealing with
			bool const hovered = have_pointer() && pointer_in_rect(m_items_left, line_y0, m_items_right, line_y1);

			// highlight if necessary - the foreground/background pair is selected
			// atomically: selected wins over everything, then pointer adjustment,
			// then tracking/hover
			ui_colors::color_pair const *pair(&normal);
			if (is_selected(itemnum))
			{
				// if we're selected, draw with a different background
				pair = &ui().colors().selected();
			}
			else if (is_selectable(pitem))
			{
				bool pointerline(linenum == m_pointer_line);
				if ((track_pointer::ADJUST == m_pointer_state) && pointerline)
				{
					// use the pressed colors if an adjust gesture is attempted on an item that isn't selected
					pair = &ui().colors().mousedown();
				}
				else if (hovered)
				{
					if ((track_pointer::TRACK_LINE == m_pointer_state) && pointerline)
					{
						// use the selected colors for an item being selected
						pair = &ui().colors().selected();
					}
					else if (track_pointer::IDLE == m_pointer_state)
					{
						// else if the pointer is over this item, draw with a different background
						pair = &ui().colors().mouseover();
					}
				}
				else if ((track_pointer::TRACK_LINE == m_pointer_state) && pointerline)
				{
					// use the hover colors if the pointer moved out of the tracked item
					pair = &ui().colors().mouseover();
				}
			}

			// subitem and deemphasized text colors only differ from the row pair
			// in the normal state
			rgb_t const fgcolor(pair->foreground);
			rgb_t const bgcolor(pair->background);
			bool const row_state(&normal != pair);
			rgb_t fgcolor2(row_state ? fgcolor : ui().colors().subitem_color());
			rgb_t fgcolor3(row_state ? fgcolor : deemphasis_color(pitem.flags()));

			// if we have some background hilighting to do, add a quad behind everything else
			float const pill_left = m_items_left + (0.5F * lr_border());
			float const pill_right = m_items_right - (0.5F * lr_border());
			if (is_selected(itemnum))
			{
				rgb_t pillcolor(bgcolor);
				highlight(pill_left, line_y0, pill_right, line_y1, pillcolor.set_a(0xff));
				focus_ring(pill_left, line_y0, pill_right, line_y1);
			}
			else if (bgcolor != normal.background)
			{
				highlight(pill_left, line_y0, pill_right, line_y1, bgcolor);
			}

			if (pitem.type() == menu_item_type::SEPARATOR)
			{
				// if we're just a divider, draw a line
				container().add_line(visible_left, line_mid, visible_left + visible_width, line_mid, line_width(), separator, PRIMFLAG_BLENDMODE(BLENDMODE_ALPHA));
			}
			else if (pitem.subtext().empty())
			{
				// if we don't have a subitem, just draw the string centered
				bool const item_deemphasize(pitem.flags() & FLAG_DEEMPHASIZE);
				if (pitem.flags() & FLAG_UI_HEADING)
					draw_heading_rules(effective_left, effective_left + effective_width, line_mid, get_string_width(itemtext), ui().colors().text_color());
				ui().draw_text_full(
						target(),
						itemtext,
						effective_left, text_y, effective_width,
						text_layout::text_justify::CENTER, text_layout::word_wrapping::TRUNCATE,
						mame_ui_manager::NORMAL, item_deemphasize ? fgcolor3 : fgcolor, bgcolor,
						nullptr, nullptr,
						line_height());
			}
			else
			{
				// otherwise, draw the item on the left and the subitem text on the right
				bool const subitem_deemphasize(pitem.flags() & FLAG_DEEMPHASIZE);
				bool const item_deemphasize(subitem_deemphasize && (pitem.flags() & FLAG_DISABLE));
				bool const adjustable(0 != (pitem.flags() & (FLAG_LEFT_ARROW | FLAG_RIGHT_ARROW)));
				float const subitem_right(effective_left + effective_width - (adjustable ? (lr_arrow_width() + (0.5F * gutter_width())) : 0.0F));
				float item_width, subitem_width;

				// draw the left-side text
				ui().draw_text_full(
						target(),
						itemtext,
						effective_left, text_y, effective_width,
						text_layout::text_justify::LEFT, text_layout::word_wrapping::TRUNCATE,
						mame_ui_manager::NORMAL, item_deemphasize ? fgcolor3 : fgcolor, bgcolor,
						&item_width, nullptr,
						line_height());

				if (pitem.flags() & FLAG_COLOR_BOX)
				{
					rgb_t color = rgb_t((uint32_t)strtoul(pitem.subtext().c_str(), nullptr, 16));

					// give 2 spaces worth of padding
					subitem_width = get_string_width("FF00FF00");

					ui().draw_outlined_box(
							container(),
							effective_left + effective_width - subitem_width, text_y + (2.0F * line_width()),
							effective_left + effective_width, text_y + line_height() - (2.0F * line_width()),
							color, false);
				}
				else
				{
					std::string_view subitem_text(pitem.subtext());

					// give 2 spaces worth of padding
					item_width += (2.0F * gutter_width());

					// if the subitem doesn't fit here, display dots
					if (get_string_width(subitem_text) > subitem_right - (effective_left + item_width))
					{
						subitem_text = "...";
						if (is_selected(itemnum))
							selected_subitem_too_big = true;
					}

					// apply semantic value state color to subitem text; never on the
					// selected row, where the selected pair takes precedence, and
					// never when the subitem is deemphasized
					if (!is_selected(itemnum))
					{
						switch (pitem.color_state())
						{
						case menu_item_color_state::ON:
							fgcolor2 = ui().colors().status_good_color();
							break;
						case menu_item_color_state::OFF:
							fgcolor2 = ui().colors().status_error_color();
							break;
						case menu_item_color_state::AUTO:
							fgcolor2 = ui().colors().status_warning_color();
							break;
						case menu_item_color_state::NORMAL:
							break;
						}
					}

					// right-justified text reports the width of the room it was laid out in, so the width of the text
					// itself is measured for the arrow
					ui().draw_text_full(
							target(),
							subitem_text,
							effective_left + item_width, text_y, subitem_right - (effective_left + item_width),
							text_layout::text_justify::RIGHT, text_layout::word_wrapping::TRUNCATE,
							mame_ui_manager::NORMAL, subitem_deemphasize ? fgcolor3 : fgcolor2, bgcolor,
							nullptr, nullptr,
							line_height());
					subitem_width = get_string_width(subitem_text);
				}

				// apply arrows
				bool const adjustarrows = is_selectable(pitem) && (pitem.flags() & (FLAG_LEFT_ARROW | FLAG_RIGHT_ARROW));
				bool const arrows_active(adjustarrows && (is_selected(itemnum) || (hovered && (track_pointer::IDLE == m_pointer_state))));
				if (arrows_active)
				{
					float const t = text_y + (0.1F * line_height());
					float const b = text_y + (0.9F * line_height());
					if (hovered)
					{
						m_adjust_top = t;
						m_adjust_bottom = b;
					}
					// an arrow with nothing left to adjust is shown on the selected row only, at a third of its text's alpha
					rgb_t const faint(rgb_t(fgcolor).set_a(fgcolor.a() / 3));
					bool const faint_shown(is_selected(itemnum));
					{
						float const l = subitem_right + (0.5F * gutter_width());
						float const r = l + lr_arrow_width();
						bool const right(0 != (pitem.flags() & FLAG_RIGHT_ARROW));
						if (right || faint_shown)
							draw_arrow(l, t, r, b, right ? fgcolor : faint, ROT90);
						if (hovered && right)
							m_increase_left = l;
					}
					{
						bool const left(0 != (pitem.flags() & FLAG_LEFT_ARROW));
						float const r = subitem_right - subitem_width - (0.5F * gutter_width());
						float const l = r - lr_arrow_width();
						if (left || faint_shown)
							draw_arrow(l, t, r, b, left ? fgcolor : faint, ROT90 ^ ORIENTATION_FLIP_X);
						if (hovered && left)
							m_decrease_left = l;
					}
				}
			}
		}
	}

	// if the selected subitem is too big, display it in a separate offset box
	if (selected_subitem_too_big)
	{
		menu_item const &pitem = selected_item();
		bool const subitem_deemphasize(pitem.flags() & FLAG_DEEMPHASIZE);
		float const linenum = float(item_rows(m_selected + 1) - 1 - top_line);
		float const line_y = m_items_top + linenum * m_row_height;

		// compute the multi-line target width/height
		auto const [target_width, target_height] = get_text_dimensions(
				pitem.subtext(),
				0, 0, visible_width * 0.75F,
				text_layout::text_justify::RIGHT, text_layout::word_wrapping::WORD);

		// determine the target location
		float const target_x = visible_left + visible_width - target_width - lr_border();
		float target_y = line_y + m_row_height + tb_border();
		if (target_y + target_height + tb_border() > visible_main_menu_height)
			target_y = line_y - target_height - tb_border();

		// add a box around that
		ui().draw_outlined_box(
				container(),
				target_x - lr_border(), target_y - tb_border(),
				target_x + target_width + lr_border(), target_y + target_height + tb_border(),
				subitem_deemphasize ? ui().colors().selected_bg_color() : ui().colors().background_color());

		ui().draw_text_full(
				target(),
				pitem.subtext(),
				target_x, target_y, target_width,
				text_layout::text_justify::RIGHT, text_layout::word_wrapping::WORD,
				mame_ui_manager::NORMAL, ui().colors().selected_color(), ui().colors().selected_bg_color(),
				nullptr, nullptr);
	}

	// if there is something special to add, do it by calling the virtual method
	custom_render(flags, get_selection_ref(), get_customtop(), get_custombottom(), x1, y1, x2, y2);
}

void menu::recompute_metrics(uint32_t width, uint32_t height, float aspect)
{
	float const ui_line_height = ui().get_line_height(target());

	// force whole pixels for line height, gutters and borders
	m_line_height = std::floor(ui_line_height * float(height)) / float(height);
	m_line_width = 1.0F / float(height);
	set_row_height(ui().target_row_height());
	m_gutter_width = std::floor(0.5F * ui_line_height * aspect * float(width)) / float(width);
	m_tb_border = std::floor(ui().box_tb_border() * float(height)) / float(height);
	m_lr_border = std::floor(ui().box_lr_border() * aspect * float(width)) / float(width);

	m_lr_arrow_width = 0.4F * m_line_height * aspect;
	m_ud_arrow_width = m_line_height * aspect;

	// don't accept pointer input until the menu has been redrawn
	m_items_drawn = false;
	m_pointer_state = track_pointer::IDLE;
}

void menu::set_row_height(float row_height)
{
	float const height(float(m_last_size.second));
	m_row_height = std::floor(row_height * height) / height;
	m_text_offset = std::floor((m_row_height - m_line_height) * 0.5F * height) / height;
}

void menu::custom_render(uint32_t flags, void *selectedref, float top, float bottom, float origx1, float origy1, float origx2, float origy2)
{
}


//-------------------------------------------------
//  handle_events - generically handle
//  input events for a menu
//-------------------------------------------------

bool menu::handle_events(uint32_t flags, event &ev)
{
	bool need_update = false;
	bool stop = false;
	ui_event local_menu_event;

	// loop while we have interesting events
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
			if ((track_pointer::IDLE == m_pointer_state) || (track_pointer::IGNORED == m_pointer_state))
			{
				// the value is scaled to 120 units per "click"
				m_accumulated_wheel += local_menu_event.zdelta * local_menu_event.num_lines;
				int const lines((m_accumulated_wheel + ((0 < local_menu_event.zdelta) ? 36 : -36)) / 120);
				if (!lines)
					break;
				m_accumulated_wheel -= lines * 120;

				if (!custom_mouse_scroll(-lines) && !(flags & (PROCESS_ONLYCHAR | PROCESS_CUSTOM_NAV)))
				{
					if (lines > 0)
					{
						if (is_first_selected())
						{
							select_last_item();
						}
						else
						{
							m_selected -= lines;
							validate_selection(-1);
						}
					}
					else
					{
						if (is_last_selected())
						{
							select_first_item();
						}
						else
						{
							m_selected -= lines;
							validate_selection(1);
						}
					}
					follow_selection();
				}
			}
			break;

		// translate CHAR events into specials
		case ui_event::type::IME_CHAR:
			if ((track_pointer::IDLE == m_pointer_state) || (track_pointer::IGNORED == m_pointer_state))
			{
				ev.iptkey = IPT_SPECIAL;
				ev.unichar = local_menu_event.ch;
				stop = true;
			}
			break;

		// ignore everything else
		default:
			break;
		}
	}

	// a pointer held on the track of a scrollbar keeps paging towards where it is
	return repeat_scrollbar_click() || need_update;
}


//-------------------------------------------------
//  handle_pointer_update - handle a regular
//  pointer update
//-------------------------------------------------

std::pair<int, bool> menu::handle_pointer_update(uint32_t flags, ui_event const &uievt)
{
	// decide whether to make this our current pointer
	auto const [ours, changed] = m_global_state.use_pointer(target(), container(), uievt);
	if (!ours)
	{
		return std::make_pair(IPT_INVALID, false);
	}
	else if (changed)
	{
		// if the active pointer changed, ignore if any buttons were already down
		if (uievt.pointer_buttons != uievt.pointer_pressed)
		{
			m_pointer_state = track_pointer::IGNORED;
			return std::make_pair(IPT_INVALID, false);
		}
		else
		{
			m_pointer_state = track_pointer::IDLE;
		}
	}
	else if ((track_pointer::IGNORED == m_pointer_state) || (track_pointer::COMPLETED == m_pointer_state))
	{
		// stop ignoring the pointer if all buttons were released
		if (uievt.pointer_buttons == uievt.pointer_pressed)
			m_pointer_state = track_pointer::IDLE;
		else
			return std::make_pair(IPT_INVALID, false);
	}

	// a scrollbar takes the pointer before the menu does: its thumb is dragged, its track pages towards the press and
	// goes on paging while it is held there
	if (track_pointer::SCROLLBAR == m_pointer_state)
	{
		bool const redraw(update_scrollbar_click());

		// treat anything else being pressed as cancelling the click
		if (uievt.pointer_buttons & ~u32(0x01))
			m_pointer_state = track_pointer::COMPLETED;
		else if (!uievt.pointer_buttons)
			m_pointer_state = track_pointer::IDLE;

		return std::make_pair(IPT_INVALID, redraw);
	}
	else if ((track_pointer::IDLE == m_pointer_state) && (uievt.pointer_pressed & 0x01) && !(uievt.pointer_buttons & ~u32(0x01)) && press_scrollbar(pointer_location()))
	{
		return std::make_pair(IPT_INVALID, true);
	}

	// give derived class a chance to handle it
	if ((track_pointer::IDLE == m_pointer_state) || (track_pointer::CUSTOM == m_pointer_state))
	{
		bool const wascustom(track_pointer::CUSTOM == m_pointer_state);
		auto const [key, take, redraw] = custom_pointer_updated(changed, uievt);
		if (take)
		{
			m_pointer_state = track_pointer::CUSTOM;
			return std::make_pair(key, redraw);
		}
		else if (wascustom)
		{
			if (uievt.pointer_buttons)
			{
				m_pointer_state = track_pointer::COMPLETED;
				return std::make_pair(key, redraw);
			}
			else
			{
				m_pointer_state = track_pointer::IDLE;
			}
		}

		if (IPT_INVALID != key)
			return std::make_pair(key, redraw);
	}

	// ignore altogether if menu hasn't been drawn or flags say so
	if (!m_items_drawn || (flags & (PROCESS_CUSTOM_ONLY | PROCESS_ONLYCHAR)))
	{
		if (uievt.pointer_pressed)
		{
			if (track_pointer::IDLE == m_pointer_state)
				m_pointer_state = track_pointer::IGNORED;
		}
		else if (!uievt.pointer_buttons)
		{
			if ((track_pointer::IGNORED == m_pointer_state) || (track_pointer::COMPLETED == m_pointer_state))
				m_pointer_state = track_pointer::IDLE;
		}
		return std::make_pair(IPT_INVALID, false);
	}

	switch (m_pointer_state)
	{
	case track_pointer::IDLE:
		// ignore anything other than left click for now
		if ((uievt.pointer_pressed & 0x01) && !(uievt.pointer_buttons & ~u32(0x1)))
			return handle_primary_down(flags, uievt);
		else if (uievt.pointer_pressed)
			m_pointer_state = track_pointer::IGNORED;
		break;

	case track_pointer::IGNORED:
	case track_pointer::COMPLETED:
	case track_pointer::CUSTOM:
	case track_pointer::SCROLLBAR:
		std::abort(); // won't get here - handled earlier

	case track_pointer::TRACK_LINE:
		{
			auto const result(update_line_click(uievt));

			// treat anything else being pressed as cancelling the click sequence
			if (uievt.pointer_buttons & ~u32(0x01))
				m_pointer_state = track_pointer::COMPLETED;
			else if (!uievt.pointer_buttons)
				m_pointer_state = track_pointer::IDLE;

			return result;
		}

	case track_pointer::SCROLL:
		{
			bool const redraw(update_drag_scroll(uievt));

			// treat anything else being pressed as cancelling the drag
			if (uievt.pointer_buttons & ~u32(0x01))
				m_pointer_state = track_pointer::COMPLETED;
			else if (!uievt.pointer_buttons)
				m_pointer_state = track_pointer::IDLE;

			return std::make_pair(IPT_INVALID, redraw);
		}

	case track_pointer::ADJUST:
		{
			auto const result(update_drag_adjust(uievt));

			// treat anything else being pressed as cancelling the drag
			if (uievt.pointer_buttons & ~u32(0x01))
				m_pointer_state = track_pointer::COMPLETED;
			else if (!uievt.pointer_buttons)
				m_pointer_state = track_pointer::IDLE;

			return result;
		}
	}

	return std::make_pair(IPT_INVALID, false);
}


//-------------------------------------------------
//  handle_pointer_leave - handle a pointer
//  leaving the window
//-------------------------------------------------

std::pair<int, bool> menu::handle_pointer_leave(uint32_t flags, ui_event const &uievt)
{
	// ignore pointer input in windows other than the one that displays the UI
	auto const [ours, changed] = m_global_state.use_pointer(target(), container(), uievt);
	assert(!changed);
	if (!ours)
		return std::make_pair(IPT_INVALID, false);

	int key(IPT_INVALID);
	bool redraw(false);
	switch (m_pointer_state)
	{
	case track_pointer::IDLE:
	case track_pointer::CUSTOM:
		std::tie(key, std::ignore, redraw) = custom_pointer_updated(changed, uievt);
		break;

	case track_pointer::IGNORED:
	case track_pointer::COMPLETED:
	case track_pointer::SCROLLBAR:
		break; // nothing to do

	case track_pointer::TRACK_LINE:
		std::tie(key, redraw) = update_line_click(uievt);
		break;

	case track_pointer::SCROLL:
		redraw = update_drag_scroll(uievt);
		break;

	case track_pointer::ADJUST:
		std::tie(key, redraw) = update_drag_adjust(uievt);
		break;
	}

	m_pointer_state = track_pointer::IDLE;
	return std::make_pair(key, redraw);
}


//-------------------------------------------------
//  handle_pointer_abort - handle a pointer
//  leaving in an abnormal way
//-------------------------------------------------

std::pair<int, bool> menu::handle_pointer_abort(uint32_t flags, ui_event const &uievt)
{
	// ignore pointer input in windows other than the one that displays the UI
	auto const [ours, changed] = m_global_state.use_pointer(target(), container(), uievt);
	assert(!changed);
	if (!ours)
		return std::make_pair(IPT_INVALID, false);

	int key(IPT_INVALID);
	bool redraw(false);
	if (track_pointer::CUSTOM == m_pointer_state)
		std::tie(key, std::ignore, redraw) = custom_pointer_updated(false, uievt);
	else if (track_pointer::TRACK_LINE == m_pointer_state)
		redraw = true;
	m_pointer_state = track_pointer::IDLE;
	return std::make_pair(key, redraw);
}


//-------------------------------------------------
//  handle_primary_down - handle the primary
//  action for a pointer device
//-------------------------------------------------

std::pair<int, bool> menu::handle_primary_down(uint32_t flags, ui_event const &uievt)
{
	// we handle touch differently to mouse or pen
	bool const is_touch(ui_event::pointer::TOUCH == uievt.pointer_type);
	auto const [x, y] = pointer_location(); // FIXME: need starting location for multi-click actions

	// check increase/decrease arrows first
	// FIXME: should repeat if appropriate
	if (!is_touch && (y >= m_adjust_top) && (y < m_adjust_bottom))
	{
		// work out which line/item it is
		auto const lineno(int((y - m_items_top) / m_row_height));
		assert(lineno >= 0);
		assert(lineno < m_visible_lines);
		int const itemno(row_item(lineno + top_line));
		assert(itemno < m_items.size());
		assert(is_selectable(m_items[itemno]));

		if ((x >= m_decrease_left) && (x < (m_decrease_left + lr_arrow_width())))
		{
			m_selected = itemno;
			m_pointer_state = track_pointer::COMPLETED;
			return std::make_pair(IPT_UI_LEFT, false);
		}
		else if ((x >= m_increase_left) && (x < (m_increase_left + lr_arrow_width())))
		{
			m_selected = itemno;
			m_pointer_state = track_pointer::COMPLETED;
			return std::make_pair(IPT_UI_RIGHT, false);
		}
	}

	// work out if we’re pointing at an item
	if ((x < m_items_left) || (x >= m_items_right) || (y < m_items_top) || (y >= (m_items_top + (float(m_visible_lines) * m_row_height))))
	{
		m_pointer_state = track_pointer::IGNORED;
		return std::make_pair(IPT_INVALID, false);
	}
	auto const lineno(int((y - m_items_top) / m_row_height));
	assert(lineno >= 0);
	assert(lineno < m_visible_lines);

	// map to an action
	m_pointer_state = track_pointer::TRACK_LINE;
	m_pointer_down = std::make_pair(x, y);
	m_pointer_updated = m_pointer_down;
	m_pointer_line = lineno;

	// the empty row over a heading is the heading's, and is not selectable
	int const itemno(row_item(lineno + top_line));
	assert(itemno >= 0);
	assert(itemno < m_items.size());
	return std::make_pair(IPT_INVALID, is_selectable(m_items[itemno]) && !is_heading(itemno));
}


//-------------------------------------------------
//  update_line_click - track pointer after
//  clicking a menu line
//-------------------------------------------------

std::pair<int, bool> menu::update_line_click(ui_event const &uievt)
{
	assert(track_pointer::TRACK_LINE == m_pointer_state);
	assert((uievt.pointer_buttons | uievt.pointer_released) & 0x01);

	// check for conversion of a tap to a finger drag
	auto const drag_result(check_touch_drag(uievt));
	if (track_pointer::TRACK_LINE != m_pointer_state)
		return drag_result;

	// only take action if the primary button was released
	if (!(uievt.pointer_released & 0x01))
		return std::make_pair(IPT_INVALID, false);

	// nothing to do if the item isn't selectable, or it is the empty row over a heading
	int const itemno = row_item(m_pointer_line + top_line);
	assert(itemno >= 0);
	assert(itemno < m_items.size());
	if (!is_selectable(m_items[itemno]) || is_heading(itemno))
		return std::make_pair(IPT_INVALID, false);

	// treat multi-click actions as not moving, otherwise check that pointer is still over the line
	if (0 >= uievt.pointer_clicks)
	{
		auto const [x, y] = pointer_location();
		if ((x < m_items_left) || (x >= m_items_right) || (int((y - m_items_top) / m_row_height) != m_pointer_line))
			return std::make_pair(IPT_INVALID, true);
	}

	// anything other than a double-click just selects the item
	m_selected = itemno;
	if (2 != uievt.pointer_clicks)
		return std::make_pair(IPT_INVALID, true);

	// activate regular items by simulating UI Select
	if (!is_last_selected() || !m_needs_prev_menu_item)
		return std::make_pair(IPT_UI_SELECT, true);

	// handle the magic final item that dismisses the menu
	stack_pop();
	if (is_special_main_menu())
		machine().schedule_exit();
	return std::make_pair(IPT_UI_BACK, true);
}


//-------------------------------------------------
//  update_drag_scroll - update menu position in
//  response to a touch drag
//-------------------------------------------------

bool menu::update_drag_scroll(ui_event const &uievt)
{
	assert(track_pointer::SCROLL == m_pointer_state);
	assert((uievt.pointer_buttons | uievt.pointer_released) & 0x01);

	// get target location, as far as the rows of the list go
	int const newtop(drag_scroll(
			pointer_location().second, m_pointer_down.second, m_pointer_updated.second, -m_row_height,
			m_pointer_line, 0, std::max(item_rows(int(m_items.size())) - m_visible_lines, 0)));
	if (newtop == top_line)
		return false;

	// scroll and move the selection if necessary to keep it in the visible range
	top_line = newtop;
	force_visible_selection();
	return true;
}


//-------------------------------------------------
//  update_drag_adjust - adjust value on
//  horizontal drag
//-------------------------------------------------

std::pair<int, bool> menu::update_drag_adjust(ui_event const &uievt)
{
	assert(track_pointer::ADJUST == m_pointer_state);
	assert((uievt.pointer_buttons | uievt.pointer_released) & 0x01);

	// this is ugly because adjustment is implemented by faking keystrokes - can't give a count/distance

	// set thresholds depending on the direction for hysteresis
	int const targetdelta(drag_scroll(
			pointer_location().first, m_pointer_updated.first, m_pointer_updated.first, line_height() * x_aspect(),
			0, std::numeric_limits<int>::min(), std::numeric_limits<int>::max()));

	// ensure the item under the pointer is selected and adjustable
	if (row_item(top_line + m_pointer_line) == m_selected)
	{
		if (0 < targetdelta)
		{
			if (m_items[m_selected].flags() & FLAG_RIGHT_ARROW)
				return std::make_pair(IPT_UI_RIGHT, true);
		}
		else if (0 > targetdelta)
		{
			if (m_items[m_selected].flags() & FLAG_LEFT_ARROW)
				return std::make_pair(IPT_UI_LEFT, true);
		}
	}

	// looks like it wasn't to be
	return std::make_pair(IPT_INVALID, false);
}


//-------------------------------------------------
//  check_touch_drag - check for conversion of a
//  touch to a scroll or adjust slide
//-------------------------------------------------

std::pair<int, bool> menu::check_touch_drag(ui_event const &uievt)
{
	// we handle touch differently to mouse or pen
	if (ui_event::pointer::TOUCH != uievt.pointer_type)
		return std::make_pair(IPT_INVALID, false);

	// check distances
	auto const [x, y] = pointer_location();
	auto const [h, v] = check_drag_conversion(x, y, m_pointer_down.first, m_pointer_down.second, line_height());
	if (h)
	{
		// only the selected line can be adjusted
		if (row_item(top_line + m_pointer_line) == m_selected)
		{
			m_pointer_state = track_pointer::ADJUST;
			return update_drag_adjust(uievt);
		}
		else
		{
			m_pointer_state = track_pointer::COMPLETED;
		}
	}
	else if (v)
	{
		m_pointer_state = track_pointer::SCROLL;
		m_pointer_line = top_line;
		return std::make_pair(IPT_INVALID, update_drag_scroll(uievt));
	}

	// no update needed
	return std::make_pair(IPT_INVALID, false);
}


//-------------------------------------------------
//  handle_keys - generically handle
//  keys for a menu
//-------------------------------------------------

bool menu::handle_keys(uint32_t flags, int &iptkey)
{
	// bail if no items (happens if event handling triggered an item reset)
	if (m_items.empty())
		return false;

	bool const ignorepause = (flags & PROCESS_IGNOREPAUSE) || stack_has_special_main_menu();

	// if we hit select, return true or pop the stack, depending on the item
	if (exclusive_input_pressed(iptkey, IPT_UI_SELECT, 0))
	{
		if (is_last_selected() && m_needs_prev_menu_item)
		{
			iptkey = IPT_INVALID;
			stack_pop();
			if (is_special_main_menu())
				machine().schedule_exit();
		}
		return false;
	}

	// UI configure hides the menus
	if (!(flags & PROCESS_NOKEYS) && exclusive_input_pressed(iptkey, IPT_UI_MENU, 0) && !m_global_state.stack_has_special_main_menu())
	{
		if (is_one_shot())
			stack_pop();
		else
			m_global_state.hide_menu();
		return true;
	}

	// bail out
	if (flags & PROCESS_ONLYCHAR)
		return false;

	// hitting back also pops the stack
	if (exclusive_input_pressed(iptkey, IPT_UI_BACK, 0))
	{
		if (!custom_ui_back())
		{
			iptkey = IPT_INVALID;
			stack_pop();
			if (is_special_main_menu())
				machine().schedule_exit();
		}
		return false;
	}

	// validate the current selection
	validate_selection(1);

	// swallow left/right keys if they are not appropriate
	bool const ignoreleft = !(flags & PROCESS_LR_ALWAYS) && !(selected_item().flags() & FLAG_LEFT_ARROW);
	bool const ignoreright = !(flags & PROCESS_LR_ALWAYS) && !(selected_item().flags() & FLAG_RIGHT_ARROW);

	// accept left/right/prev/next keys as-is with repeat if appropriate
	if (!ignoreleft && exclusive_input_pressed(iptkey, IPT_UI_LEFT, (flags & PROCESS_LR_REPEAT) ? 6 : 0))
		return false;
	if (!ignoreright && exclusive_input_pressed(iptkey, IPT_UI_RIGHT, (flags & PROCESS_LR_REPEAT) ? 6 : 0))
		return false;

	// keep track of whether we changed anything
	bool updated(false);

	// up backs up by one item
	if (exclusive_input_pressed(iptkey, IPT_UI_UP, 6))
	{
		if (flags & PROCESS_CUSTOM_NAV)
		{
			return updated;
		}
		else if (is_first_selected())
		{
			select_last_item();
		}
		else
		{
			--m_selected;
			validate_selection(-1);
		}
		follow_selection();
		updated = true;
	}

	// down advances by one item
	if (exclusive_input_pressed(iptkey, IPT_UI_DOWN, 6))
	{
		if (flags & PROCESS_CUSTOM_NAV)
		{
			return updated;
		}
		else if (is_last_selected())
		{
			select_first_item();
		}
		else
		{
			++m_selected;
			validate_selection(1);
		}
		follow_selection();
		updated = true;
	}

	// page up backs up by m_visible_lines, and so does the list: it is as far as the rows go
	if (exclusive_input_pressed(iptkey, IPT_UI_PAGE_UP, 6))
	{
		if (flags & PROCESS_CUSTOM_NAV)
			return updated;
		m_selected -= m_visible_lines;
		top_line -= m_visible_lines;
		if (m_selected < 0)
			m_selected = 0;
		if (top_line < 0)
			top_line = 0;
		validate_selection(1);
		updated = true;
	}

	// page down advances by m_visible_lines, and so does the list: it is as far as the rows go
	if (exclusive_input_pressed(iptkey, IPT_UI_PAGE_DOWN, 6))
	{
		if (flags & PROCESS_CUSTOM_NAV)
			return updated;
		m_selected += m_visible_lines - 2 + is_first_selected();
		top_line = std::min(top_line + m_visible_lines - 2, std::max(item_rows(int(m_items.size())) - m_visible_lines, 0));

		if (m_selected > m_items.size() - 1)
			m_selected = m_items.size() - 1;
		validate_selection(-1);
		updated = true;
	}

	// home goes to the start
	if (exclusive_input_pressed(iptkey, IPT_UI_HOME, 0))
	{
		if (flags & PROCESS_CUSTOM_NAV)
			return updated;
		select_first_item();
		updated = true;
	}

	// end goes to the last
	if (exclusive_input_pressed(iptkey, IPT_UI_END, 0))
	{
		if (flags & PROCESS_CUSTOM_NAV)
			return updated;
		select_last_item();
		updated = true;
	}

	// pause enables/disables pause
	if (!ignorepause && exclusive_input_pressed(iptkey, IPT_UI_PAUSE, 0))
	{
		if (machine().paused())
			machine().resume();
		else
			machine().pause();
	}

	// see if any other UI keys are pressed
	if (iptkey == IPT_INVALID)
	{
		for (int code = IPT_UI_FIRST + 1; code < IPT_UI_LAST; code++)
		{
			switch (code)
			{
			case IPT_UI_LEFT:
				if (ignoreleft)
					continue;
				break;
			case IPT_UI_RIGHT:
				if (ignoreright)
					continue;
				break;
			case IPT_UI_PAUSE:
				if (ignorepause)
					continue;
				break;
			}
			if (exclusive_input_pressed(iptkey, code, 0))
				break;
		}
	}
	return updated;
}


//-------------------------------------------------
//  default handler implementations
//-------------------------------------------------

bool menu::custom_ui_back()
{
	return false;
}

pointer_result menu::custom_pointer_updated(bool changed, ui_event const &uievt)
{
	return std::make_tuple(IPT_INVALID, false, false);
}

bool menu::custom_mouse_scroll(int lines)
{
	return false;
}

void menu::menu_activated()
{
}

void menu::menu_deactivated()
{
}

void menu::menu_dismissed()
{
}


//-------------------------------------------------
//  select_first_item - select the first item in
//  the menu
//-------------------------------------------------

void menu::select_first_item()
{
	m_selected = top_line = 0;
	validate_selection(1);
}


//-------------------------------------------------
//  select_last_item - select the last item in the
//  menu
//-------------------------------------------------

void menu::select_last_item()
{
	m_selected = m_items.size() - 1;
	top_line = std::max(item_rows(int(m_items.size())) - m_visible_lines, 0);
	validate_selection(-1);
}


//-------------------------------------------------
//  validate_selection - validate the
//  current selection and ensure it is on a
//  correct item
//-------------------------------------------------

void menu::validate_selection(int scandir)
{
	// clamp to be in range
	if (m_selected < 0)
		m_selected = 0;
	else if (m_selected >= m_items.size())
		m_selected = m_items.size() - 1;

	// skip past unselectable items
	while (!is_selectable(m_items[m_selected]))
		m_selected = (m_selected + m_items.size() + scandir) % m_items.size();
}


//-------------------------------------------------
//  activate_menu - handle becoming top of the
//  menu stack
//-------------------------------------------------

void menu::activate_menu(render_target &target)
{
	if (&target != m_target)
	{
		assert(target.ui_container());
		m_target = &target;
		m_last_aspect = 0.0F;
	}
	m_items_drawn = false;
	m_pointer_state = track_pointer::IDLE;
	m_accumulated_wheel = 0;
	m_active = true;
	menu_activated();
}


//-------------------------------------------------
//  check_metrics - recompute metrics if target
//  geometry has changed
//-------------------------------------------------

bool menu::check_metrics()
{
	std::pair<uint32_t, uint32_t> const uisize(target().width(), target().height());
	float const aspect = machine().render().ui_aspect(target());
	// the metrics also derive from the rows, the padding and the font, which the metrics epoch of the UI stands for
	uint32_t const epoch(ui().metrics_epoch());
	if ((uisize == m_last_size) && (std::fabs(1.0F - (aspect / m_last_aspect)) < 1e-6F) && (epoch == m_last_epoch))
		return false;

	m_last_size = uisize;
	m_last_aspect = aspect;
	m_last_epoch = epoch;
	recompute_metrics(uisize.first, uisize.second, aspect);
	return true;
}


//-------------------------------------------------
//  do_rebuild - get the subclass to populate
//  the menu items
//-------------------------------------------------

bool menu::do_rebuild()
{
	if (!m_items.empty())
		return false;

	m_rebuilding = true;
	try
	{
		// add an item to return - this is a really hacky way of doing this
		if (m_needs_prev_menu_item)
			item_append(_("Return to Previous Menu"), 0, nullptr);

		// let implementation add other items
		populate();
	}
	catch (...)
	{
		m_items.clear();
		m_rebuilding = false;
		throw;
	}
	m_rebuilding = false;
	return true;
}


//-------------------------------------------------
//  force_visible_selection - if the selected item
//  is not visible, move the selection it it's
//  within the visible portion of the menu
//-------------------------------------------------

void menu::force_visible_selection()
{
	// the items of the first and of the last of the rows in view
	int const first(row_item(top_line));
	int const last(row_item(top_line + m_visible_lines - 1));
	if (item_rows(m_selected + 1) <= top_line)
	{
		m_selected = first;
		while (!is_selectable(m_items[m_selected]) || is_heading(m_selected))
			++m_selected;
		assert(last > m_selected);
	}
	else if (item_rows(m_selected + 1) > (top_line + m_visible_lines))
	{
		m_selected = last;
		while (!is_selectable(m_items[m_selected]) || is_heading(m_selected))
			--m_selected;
		assert(first <= m_selected);
	}
}



/***************************************************************************
    MENU STACK MANAGEMENT
***************************************************************************/

bool menu::do_handle()
{
	bool need_update = false;

	// let OSD do its thing
	machine().osd().check_osd_inputs();

	// recompute metrics if necessary
	if (check_metrics())
		need_update = true;

	// get the implementation to rebuild the list of items if necessary
	if (do_rebuild())
		need_update = true;
	validate_selection(1);

	// reset the event
	std::optional<event> result;
	result.emplace();
	result->itemref = nullptr;
	result->item = nullptr;
	result->iptkey = IPT_INVALID;

	// process input
	uint32_t flags(m_process_flags);
	if (!(flags & (PROCESS_NOKEYS | PROCESS_NOINPUT)))
	{
		// read events
		if (handle_events(flags, *result))
			need_update = true;

		switch (m_pointer_state)
		{
		case track_pointer::IDLE:
		case track_pointer::IGNORED:
			// handle keys if we don't already have an event and we aren't tracking a pointer action
			if ((IPT_INVALID == result->iptkey) && handle_keys(flags, result->iptkey))
				need_update = true;
			break;
		default:
			// ignore keys pressed while tracking a pointer action
			for (int code = IPT_UI_FIRST + 1; IPT_UI_LAST > code; ++code)
				machine().ui_input().pressed(code);
			break;
		}
	}

	// deal with stack push/pop and rebuild
	if (!is_active())
		return false;
	if (do_rebuild())
	{
		validate_selection(1);
		need_update = true;
	}

	// update the selected item in the event and let the implementation handle it
	if ((result->iptkey != IPT_INVALID) && selection_valid())
	{
		result->itemref = get_selection_ref();
		result->item = &m_items[m_selected];
	}
	else
	{
		result.reset();
	}
	need_update = handle(result ? &*result : nullptr) || need_update;

	// the implementation had another chance to push/pop or rebuild
	if (!is_active())
		return false;
	if (do_rebuild())
	{
		validate_selection(1);
		return true;
	}
	return need_update;
}


/***************************************************************************
    UI SYSTEM INTERACTION
***************************************************************************/

//-------------------------------------------------
//  ui_menu_ui_handler - displays the current menu
//  and calls the menu handler
//-------------------------------------------------

delegate<uint32_t ()> menu::get_ui_handler(mame_ui_manager &mui, render_target &target)
{
	global_state &state(get_global_state(mui));
	state.set_target(target);
	return delegate<uint32_t ()>(&global_state::ui_handler, &state);
}

/***************************************************************************
    MENU HELPERS
***************************************************************************/

//-------------------------------------------------
//  create_layout
//-------------------------------------------------

text_layout menu::create_layout(float width, text_layout::text_justify justify, text_layout::word_wrapping wrap)
{
	return text_layout(*ui().get_font(), line_height() * x_aspect(), line_height(), width, justify, wrap);
}


//-------------------------------------------------
//  highlight
//-------------------------------------------------

void menu::highlight(float x0, float y0, float x1, float y1, rgb_t bgcolor, box_corners round)
{
	ui().painter().fill(container(), x0, y0, x1, y1, ui().target_row_height() * 0.3F, bgcolor, round);
}


//-------------------------------------------------
//  focus_ring - draw the ring that marks what has the focus
//-------------------------------------------------

void menu::focus_ring(float x0, float y0, float x1, float y1, box_corners round)
{
	ui().painter().focus_ring(container(), x0, y0, x1, y1, ui().target_row_height() * 0.3F, ui().colors().focus_outline_color(), round);
}


//-------------------------------------------------
//  is_heading - whether the item is a heading that is not the first of the list
//-------------------------------------------------

bool menu::is_heading(int itemnum) const
{
	assert(0 <= itemnum);
	assert(int(m_items.size()) > itemnum);
	return (0 < itemnum) && (m_items[itemnum].flags() & FLAG_UI_HEADING);
}


//-------------------------------------------------
//  has_heading_gap - whether an empty row stands over the item
//-------------------------------------------------

bool menu::has_heading_gap(int itemnum) const
{
	return is_heading(itemnum) && (menu_item_type::SEPARATOR != m_items[itemnum - 1].type());
}


//-------------------------------------------------
//  item_rows - the rows the first items of the list take
//-------------------------------------------------

int menu::item_rows(int items) const
{
	assert(0 <= items);
	assert(int(m_items.size()) >= items);
	int rows(items);
	for (int itemnum = 1; itemnum < items; ++itemnum)
		rows += int(has_heading_gap(itemnum));
	return rows;
}


//-------------------------------------------------
//  row_item - the item of the row, the empty row over a heading being the heading's
//-------------------------------------------------

int menu::row_item(int row) const
{
	assert(0 <= row);
	assert(item_rows(int(m_items.size())) > row);
	// the first item whose rows reach the row, the empty one over a heading being the heading's first
	int itemnum(std::min(row, int(m_items.size()) - 1));
	while ((item_rows(itemnum + 1) - 1) < row)
		++itemnum;
	while (item_rows(itemnum) > row)
		--itemnum;
	return itemnum;
}

//-------------------------------------------------
//  draw_heading_rules - draw the rules either side of a heading
//-------------------------------------------------

void menu::draw_heading_rules(float x1, float x2, float mid, float heading_width, rgb_t text_color)
{
	// the rules end a border short of the text, and a heading as wide as its row has none
	float const gap(((x2 - x1) - heading_width) * 0.5F);
	if (lr_border() >= gap)
		return;

	rgb_t const separator(text_color.set_a(0x40));
	container().add_line(x1, mid, (x1 + gap) - lr_border(), mid, line_width(), separator, PRIMFLAG_BLENDMODE(BLENDMODE_ALPHA));
	container().add_line((x2 - gap) + lr_border(), mid, x2, mid, line_width(), separator, PRIMFLAG_BLENDMODE(BLENDMODE_ALPHA));
}


//-------------------------------------------------
//  draw_title_box - draw the box of a title, as wide as what it titles, with room for its text
//-------------------------------------------------

void menu::draw_title_box(float x1, float y1, float x2, float text_height, rgb_t fill, box_corners round)
{
	ui().draw_title_box(container(), x1, y1, x2, y1 + text_height + (2.0F * tb_border()), fill, false, round);
}


//-------------------------------------------------
//  missing_content_height - the height the sign of missing content takes in a rectangle
//-------------------------------------------------

float menu::missing_content_height(float width, float height, std::string_view why) const
{
	auto const [pixels_wide, pixels_high] = target_size();
	float const side_pixels((std::min)(width * float(pixels_wide), height * float(pixels_high)) * 0.3F);
	return (side_pixels / float(pixels_high)) + (float(why.empty() ? 1 : 2) * (gutter_width() + line_height()));
}


//-------------------------------------------------
//  draw_missing_content - draw the sign of missing content in the middle of a rectangle
//-------------------------------------------------

void menu::draw_missing_content(float left, float top, float right, float bottom, ui::icon which, std::string_view what, std::string_view why)
{
	// the square takes as many pixels of the target each way as it is counted in
	float const width(right - left);
	float const height(bottom - top);
	auto const [pixels_wide, pixels_high] = target_size();
	float const side_pixels((std::min)(width * float(pixels_wide), height * float(pixels_high)) * 0.3F);
	float const side(side_pixels / float(pixels_high));
	float const side_across(side_pixels / float(pixels_wide));
	float const block_height(missing_content_height(width, height, why));
	if (!(0.0F < side_pixels) || (block_height > height))
		return;
	float const picture_left(left + (0.5F * (width - side_across)));
	float const block_top(top + (0.5F * (height - block_height)));
	rgb_t const ink(ui().colors().icon_color(ui().colors().background_color()));
	container().add_quad(
			picture_left, block_top, picture_left + side_across, block_top + side,
			rgb_t(ink).set_a(ink.a() / 2), &ui().icons().texture(which, s32(side_pixels)),
			PRIMFLAG_BLENDMODE(BLENDMODE_ALPHA) | PRIMFLAG_PACKABLE);
	std::string_view const lines[] = { what, why };
	for (unsigned line = 0; (why.empty() ? 1U : 2U) > line; ++line)
	{
		ui().draw_text_full(
				target(),
				lines[line],
				left, block_top + side + (float(line + 1) * gutter_width()) + (float(line) * line_height()), width,
				text_layout::text_justify::CENTER, text_layout::word_wrapping::TRUNCATE,
				mame_ui_manager::NORMAL, ink, rgb_t::transparent(),
				nullptr, nullptr,
				line_height());
	}
}


//-------------------------------------------------
//  draw_search_box - draw the search typed in a list in a box of its own over the list
//-------------------------------------------------

void menu::draw_search_box(std::string_view search, float left, float right, float bottom)
{
	// the icon is as many pixels wide as high and lies on whole pixels, that it stays sharp
	std::string text(search);
	text.append(1, '_');
	auto const [pixels_wide, pixels_high] = target_size();
	float const side_pixels((std::max)(1.0F, std::floor(line_height() * float(pixels_high))));
	float const side(side_pixels / float(pixels_high));
	float const side_across(side_pixels / float(pixels_wide));
	float const text_width(get_string_width(text));
	float const text_size((std::min)(1.0F, ((right - left) - (3.0F * lr_border()) - side_across) / text_width));
	float const x1(left + side_across + (text_width * text_size) + (3.0F * lr_border()));
	float const y2(bottom);
	float const y1(y2 - line_height() - (2.0F * tb_border()));
	ui().draw_hint_box(container(), left, y1, x1, y2, ui().colors().hint_bg_color(), box_corners::DIAGONAL);
	float const icon_left(std::floor((left + lr_border()) * float(pixels_wide)) / float(pixels_wide));
	float const icon_top(std::floor((y1 + tb_border()) * float(pixels_high)) / float(pixels_high));
	rgb_t const ink(ui().colors().hint_text_color());
	container().add_quad(
			icon_left, icon_top, icon_left + side_across, icon_top + side,
			ink, &ui().icons().texture(ui::icon::SEARCH, s32(side_pixels)),
			PRIMFLAG_BLENDMODE(BLENDMODE_ALPHA) | PRIMFLAG_PACKABLE);
	ui().draw_text_full(
			target(), text,
			left + side_across + (2.0F * lr_border()), y1 + tb_border() + (0.5F * (line_height() - (line_height() * text_size))), text_width * text_size,
			text_layout::text_justify::LEFT, text_layout::word_wrapping::NEVER,
			mame_ui_manager::NORMAL, ink, rgb_t::transparent(),
			nullptr, nullptr, line_height() * text_size);
}


void menu::draw_search_box(std::string_view search)
{
	draw_search_box(search, m_items_left - lr_border(), m_items_right, m_items_bottom);
}


//-------------------------------------------------
//  follow_selection - keep the selection in view after it moved
//-------------------------------------------------

void menu::follow_selection()
{
	if (!m_visible_lines)
		return;

	int const last(std::max(item_rows(int(m_items.size())) - m_visible_lines, 0));
	// the row of the selection is the one its text is in, under the empty row of a heading
	int const selected_row(item_rows(m_selected + 1) - 1);
	if (is_first_selected() || !last)
		top_line = 0;
	else if (is_last_selected())
		top_line = last;
	else if (selected_row < (top_line + 1))
		top_line = std::max(selected_row - 1, 0);
	else if (selected_row >= (top_line + m_visible_lines - 1))
		top_line = std::min(selected_row - m_visible_lines + 2, last);
}


//-------------------------------------------------
//  scroll_list - show the items of the menu from the given line on
//-------------------------------------------------

void menu::scroll_list(mame_ui_manager::scrollbar const &bar, int top)
{
	// the items of the menu themselves: the selection follows if the list moves out from under it
	if (&bar == &m_scrollbar)
	{
		top_line = top;
		force_visible_selection();
	}
}


//-------------------------------------------------
//  scrollbar_active - whether the pointer is on a scrollbar or dragging its thumb
//-------------------------------------------------

bool menu::scrollbar_active(mame_ui_manager::scrollbar const &bar) const
{
	if (!have_pointer())
		return false;
	else if (track_pointer::SCROLLBAR == m_pointer_state)
		return &bar == m_scrollbar_hit;
	else
		return mame_ui_manager::scrollbar::part::NONE != bar.hit(pointer_location().first, pointer_location().second);
}


//-------------------------------------------------
//  press_scrollbar - take the pointer if the primary button went down on a scrollbar
//-------------------------------------------------

bool menu::press_scrollbar(std::pair<float, float> location)
{
	for (mame_ui_manager::scrollbar *bar : m_scrollbars)
	{
		switch (bar->hit(location.first, location.second))
		{
		case mame_ui_manager::scrollbar::part::NONE:
			break;

		case mame_ui_manager::scrollbar::part::THUMB:
			// the thumb is dragged from where it was grabbed
			m_scrollbar_hit = bar;
			bar->grab();
			m_scroll_drag = true;
			m_pointer_state = track_pointer::SCROLLBAR;
			m_pointer_down = location;
			return true;

		case mame_ui_manager::scrollbar::part::TRACK:
			// the track pages towards the press at once, and again after a pause if it is held there
			m_scrollbar_hit = bar;
			m_scroll_drag = false;
			m_pointer_state = track_pointer::SCROLLBAR;
			m_pointer_down = location;
			m_pointer_repeat = std::chrono::steady_clock::now() + std::chrono::milliseconds(300);
			scroll_list(*bar, bar->paged_top(location.second));
			return true;
		}
	}
	m_scrollbar_hit = nullptr;
	return false;
}


//-------------------------------------------------
//  update_scrollbar_click - track the pointer on the scrollbar it took
//-------------------------------------------------

bool menu::update_scrollbar_click()
{
	assert(track_pointer::SCROLLBAR == m_pointer_state);

	auto const location(pointer_location());
	if (m_scrollbar_hit->shown())
	{
		if (m_scroll_drag)
		{
			scroll_list(*m_scrollbar_hit, m_scrollbar_hit->dragged_top(location.second, m_pointer_down.second));
		}
		else if ((std::chrono::steady_clock::now() >= m_pointer_repeat) && (mame_ui_manager::scrollbar::part::TRACK == m_scrollbar_hit->hit(location.first, location.second)))
		{
			// the track pages again towards the pointer that stays on it
			m_pointer_repeat = std::chrono::steady_clock::now() + std::chrono::milliseconds(100);
			scroll_list(*m_scrollbar_hit, m_scrollbar_hit->paged_top(location.second));
		}
	}
	return true;
}


//-------------------------------------------------
//  draw_arrow
//-------------------------------------------------

void menu::draw_arrow(float x0, float y0, float x1, float y1, rgb_t fgcolor, uint32_t orientation)
{
	container().add_quad(x0, y0, x1, y1, fgcolor, m_global_state.arrow_texture(), PRIMFLAG_BLENDMODE(BLENDMODE_ALPHA) | PRIMFLAG_TEXORIENT(orientation) | PRIMFLAG_PACKABLE);
}


//-------------------------------------------------
//  extra_text_draw_box - generically adds header
//  or footer text
//-------------------------------------------------

void menu::extra_text_draw_box(float origx1, float origx2, float origy, float yspan, std::string_view text, int direction)
{
	// get the size of the text
	auto layout = create_layout();
	layout.add_text(text, ui().colors().text_color());

	// position this extra text
	float x1, y1, x2, y2;
	extra_text_position(origx1, origx2, origy, yspan, layout, direction, x1, y1, x2, y2);

	// a box above the menu lies on the box of the menu, without a shadow of its own: the pile casts one
	if (0 > direction)
		ui().draw_outlined_box(container(), x1, y1, x2, y2, ui().colors().background_color(), false, box_corners::TOP);
	else
	{
		draw_shadow(x1, y1, x2, y2);
		ui().draw_outlined_box(container(), x1, y1, x2, y2, ui().colors().background_color(), false);
	}

	// take off the borders
	x1 += lr_border();
	y1 += tb_border();

	// draw the text within it
	layout.emit(container(), x1, y1);
}


void menu::draw_background()
{
	// draw background image if available
	if (ui().options().use_background_image() && m_global_state.bgrnd_bitmap() && m_global_state.bgrnd_bitmap()->valid())
		container().add_quad(0.0F, 0.0F, 1.0F, 1.0F, rgb_t::white(), m_global_state.bgrnd_texture(), PRIMFLAG_BLENDMODE(BLENDMODE_ALPHA));
}


//-------------------------------------------------
//  extra_text_position - given extra text that has
//  been put into a layout, position it
//-------------------------------------------------

void menu::extra_text_position(float origx1, float origx2, float origy, float yspan, text_layout &layout,
	int direction, float &x1, float &y1, float &x2, float &y2)
{
	float width = layout.actual_width() + (2 * lr_border());
	float maxwidth = std::max(width, origx2 - origx1);

	// compute our bounds
	x1 = 0.5F - (0.5F * maxwidth);
	x2 = x1 + maxwidth;
	y1 = origy + (yspan * direction);
	// a box above lies over the top border of the box of the menu, the two being one line
	y2 = origy + tb_border();

	if (y1 > y2)
		std::swap(y1, y2);
}


//-------------------------------------------------
//  extra_text_render - generically adds header
//  and footer text
//-------------------------------------------------

void menu::extra_text_render(float top, float bottom, float origx1, float origy1, float origx2, float origy2, std::string_view header, std::string_view footer)
{
	if (!header.empty())
		extra_text_draw_box(origx1, origx2, origy1, top, header, -1);
	if (!footer.empty())
		extra_text_draw_box(origx1, origx2, origy2, bottom, footer, +1);
}

} // namespace ui
