// license:BSD-3-Clause
// copyright-holders:Nicola Salmoria, Aaron Giles, Nathan Woods
/*********************************************************************

    ui/widgets.cpp

    Internal MAME widgets for the user interface.

*********************************************************************/

#include "emu.h"
#include "rendlay.h"

#include "widgets.h"

#include "ui/ui.h"

#include "util/nanosvg.h"

// the drawings of the icons the interface has
#include "ui/toolbar.ipp"

namespace ui {

/***************************************************************************
    WIDGETS
***************************************************************************/

//-------------------------------------------------
//  ctor
//-------------------------------------------------

widgets_manager::widgets_manager(render_manager &render)
	: m_arrow_texture(nullptr, render)
{
	// create a texture for arrow icons
	m_arrow_texture.reset(render.texture_alloc(render_triangle));
}


//-------------------------------------------------
//  render_triangle - render a triangle that
//  is used for up/down arrows and left/right
//  indicators
//-------------------------------------------------

void widgets_manager::render_triangle(bitmap_argb32 &dest, bitmap_argb32 &source, const rectangle &sbounds, void *param)
{
	int const halfwidth = dest.width() / 2;
	int const height = dest.height();

	// start with all-transparent
	dest.fill(rgb_t(0x00, 0x00, 0x00, 0x00));

	// render from the tip to the bottom
	for (int y = 0; y < height; y++)
	{
		int linewidth = (y * (halfwidth - 1) + (height / 2)) * 255 * 2 / height;
		uint32_t *const target = &dest.pix(y, halfwidth);

		// don't antialias if height < 12
		if (dest.height() < 12)
		{
			int pixels = (linewidth + 254) / 255;
			if (pixels % 2 == 0) pixels++;
			linewidth = pixels * 255;
		}

		// loop while we still have data to generate
		for (int x = 0; linewidth > 0; x++)
		{
			int dalpha;
			if (x == 0)
			{
				// first column we only consume one pixel
				dalpha = std::min(0xff, linewidth);
				target[x] = rgb_t(dalpha, 0xff, 0xff, 0xff);
			}
			else
			{
				// remaining columns consume two pixels, one on each side
				dalpha = std::min(0x1fe, linewidth);
				target[x] = target[-x] = rgb_t(dalpha / 2, 0xff, 0xff, 0xff);
			}

			// account for the weight we consumed
			linewidth -= dalpha;
		}
	}
}



/***************************************************************************
    PANEL PAINTER
***************************************************************************/

namespace {

constexpr uint32_t QUAD_FLAGS = PRIMFLAG_BLENDMODE(BLENDMODE_ALPHA) | PRIMFLAG_PACKABLE;

// distance of a pixel centre from the bottom right corner of the bitmap,
// normalised so that 1.0 reaches the opposite edges
float corner_distance(bitmap_argb32 const &dest, int x, int y)
{
	float const u = (float(dest.width()) - (float(x) + 0.5F)) / float(dest.width());
	float const v = (float(dest.height()) - (float(y) + 0.5F)) / float(dest.height());
	return std::sqrt((u * u) + (v * v));
}

// shadow opacity, from 0 at the outer edge to 1 at the inner one
uint8_t shadow_alpha(float t)
{
	t = std::clamp(t, 0.0F, 1.0F);
	return uint8_t(t * t * (3.0F - (2.0F * t)) * 255.0F);
}

} // anonymous namespace


panel_painter::panel_painter(render_manager &render)
	: m_render(render)
	, m_corner(render.texture_alloc(render_corner), render)
	, m_border_ring(render.texture_alloc(render_ring<1>), render)
	, m_focus_ring(render.texture_alloc(render_ring<2>), render)
	, m_shadow_corner(render.texture_alloc(render_shadow_corner), render)
	, m_shadow_side(render.texture_alloc(render_shadow_side), render)
	, m_shadow_cap(render.texture_alloc(render_shadow_cap), render)
{
}


// the pixels of the target a container is shown by, width and height, as many as it has now, as it may be resized at
// any time; the container of a screen is shown by a part of the target
std::pair<float, float> panel_painter::pixel_size(render_container &container) const
{
	for (render_target const *target(m_render.first_target()); target; target = target->next())
	{
		if (target->ui_container() == &container)
			return std::make_pair(float(target->width()), float(target->height()));
	}
	for (render_target const *target(m_render.first_target()); target; target = target->next())
	{
		for (layout_view_item const &item : target->current_view().items())
		{
			if (item.screen() && (&item.screen()->container() == &container))
			{
				render_bounds const &bounds(item.bounds());
				return std::make_pair(
						(bounds.x1 - bounds.x0) * float(target->width()),
						(bounds.y1 - bounds.y0) * float(target->height()));
			}
		}
	}
	return std::make_pair(0.0F, 0.0F);
}


// the corners of a box, no larger than half of it
std::pair<float, float> panel_painter::corner_size(render_container &container, box const &bounds, float radius) const
{
	return std::make_pair(
			std::min(radius * m_render.ui_aspect(container), 0.5F * (bounds.x1 - bounds.x0)),
			std::min(radius, 0.5F * (bounds.y1 - bounds.y0)));
}


panel_painter::box panel_painter::lay_out(render_container &container, float x0, float y0, float x1, float y1, float radius) const
{
	auto const [width, height] = pixel_size(container);
	// an edge takes the pixel it falls in, and a corner as many whole pixels as it has
	auto const on_edge = [] (float value, float pixels) { return (1.0F <= pixels) ? (std::round(value * pixels) / pixels) : value; };
	auto const in_whole = [] (float value, float pixels) { return (1.0F <= pixels) ? (std::floor(value * pixels) / pixels) : value; };

	box bounds{ on_edge(x0, width), on_edge(y0, height), on_edge(x1, width), on_edge(y1, height), 0.0F, 0.0F };
	if (bounds.x1 < bounds.x0)
		std::swap(bounds.x0, bounds.x1);
	if (bounds.y1 < bounds.y0)
		std::swap(bounds.y0, bounds.y1);
	std::tie(bounds.rx, bounds.ry) = corner_size(container, bounds, radius);
	bounds.rx = in_whole(bounds.rx, width);
	bounds.ry = in_whole(bounds.ry, height);
	return bounds;
}


void panel_painter::shadow(render_container &container, float x0, float y0, float x1, float y1, float radius)
{
	// the fade straddles the edges of the box, which is shifted down
	box const bounds(lay_out(container, x0, y0, x1, y1, radius * 0.75F));
	float const sx(bounds.rx), sy(bounds.ry);
	float const top(bounds.y0 - (0.5F * sy)), itop(bounds.y0 + (1.5F * sy));
	float const ibottom(bounds.y1 - (0.5F * sy)), bottom(bounds.y1 + (1.5F * sy));

	rgb_t const color(0x60, 0x00, 0x00, 0x00);
	auto const quad = [&container, color] (float l, float t, float r, float b, render_texture &texture, uint32_t orientation)
	{
		container.add_quad(l, t, r, b, color, &texture, QUAD_FLAGS | PRIMFLAG_TEXORIENT(orientation));
	};
	quad(bounds.x0 - sx, top, bounds.x0 + sx, itop, *m_shadow_corner, ROT0);
	quad(bounds.x1 - sx, top, bounds.x1 + sx, itop, *m_shadow_corner, ORIENTATION_FLIP_X);
	quad(bounds.x0 - sx, ibottom, bounds.x0 + sx, bottom, *m_shadow_corner, ORIENTATION_FLIP_Y);
	quad(bounds.x1 - sx, ibottom, bounds.x1 + sx, bottom, *m_shadow_corner, ORIENTATION_FLIP_X | ORIENTATION_FLIP_Y);
	quad(bounds.x0 - sx, itop, bounds.x0 + sx, ibottom, *m_shadow_side, ROT0);
	quad(bounds.x1 - sx, itop, bounds.x1 + sx, ibottom, *m_shadow_side, ORIENTATION_FLIP_X);
	quad(bounds.x0 + sx, top, bounds.x1 - sx, itop, *m_shadow_cap, ROT0);
	quad(bounds.x0 + sx, ibottom, bounds.x1 - sx, bottom, *m_shadow_cap, ORIENTATION_FLIP_Y);
	container.add_rect(bounds.x0 + sx, itop, bounds.x1 - sx, ibottom, color, PRIMFLAG_BLENDMODE(BLENDMODE_ALPHA));
}


// the corners of a box that are round
panel_painter::corners panel_painter::round_corners(box_corners round)
{
	uint8_t const flags(static_cast<uint8_t>(round));
	return
	{
		0 != (flags & uint8_t(box_corners::TOP_LEFT)),
		0 != (flags & uint8_t(box_corners::TOP_RIGHT)),
		0 != (flags & uint8_t(box_corners::BOTTOM_LEFT)),
		0 != (flags & uint8_t(box_corners::BOTTOM_RIGHT))
	};
}


void panel_painter::fill(render_container &container, float x0, float y0, float x1, float y1, float radius, rgb_t color, box_corners round)
{
	if (!color.a())
		return;

	box const bounds(lay_out(container, x0, y0, x1, y1, radius));
	auto const quad = [this, &container, color] (float l, float t, float r, float b, uint32_t orientation)
	{
		if ((r > l) && (b > t))
			container.add_quad(l, t, r, b, color, m_corner.get(), QUAD_FLAGS | PRIMFLAG_TEXORIENT(orientation));
	};
	auto const rect = [&container, color] (float l, float t, float r, float b)
	{
		if ((r > l) && (b > t))
			container.add_rect(l, t, r, b, color, PRIMFLAG_BLENDMODE(BLENDMODE_ALPHA));
	};
	corners const c(round_corners(round));
	if (c.top_left)
		quad(bounds.x0, bounds.y0, bounds.x0 + bounds.rx, bounds.y0 + bounds.ry, ROT0);
	if (c.top_right)
		quad(bounds.x1 - bounds.rx, bounds.y0, bounds.x1, bounds.y0 + bounds.ry, ORIENTATION_FLIP_X);
	if (c.bottom_left)
		quad(bounds.x0, bounds.y1 - bounds.ry, bounds.x0 + bounds.rx, bounds.y1, ORIENTATION_FLIP_Y);
	if (c.bottom_right)
		quad(bounds.x1 - bounds.rx, bounds.y1 - bounds.ry, bounds.x1, bounds.y1, ORIENTATION_FLIP_X | ORIENTATION_FLIP_Y);

	// the pieces must not overlap or translucent fills would show seams
	float const ti((c.top_left || c.top_right) ? bounds.ry : 0.0F), bi((c.bottom_left || c.bottom_right) ? bounds.ry : 0.0F);
	rect(bounds.x0 + (c.top_left ? bounds.rx : 0.0F), bounds.y0, bounds.x1 - (c.top_right ? bounds.rx : 0.0F), bounds.y0 + ti);
	rect(bounds.x0, bounds.y0 + ti, bounds.x1, bounds.y1 - bi);
	rect(bounds.x0 + (c.bottom_left ? bounds.rx : 0.0F), bounds.y1 - bi, bounds.x1 - (c.bottom_right ? bounds.rx : 0.0F), bounds.y1);
}


void panel_painter::border(render_container &container, float x0, float y0, float x1, float y1, float radius, rgb_t color, box_corners round, box_sides sides)
{
	ring(container, lay_out(container, x0, y0, x1, y1, radius), color, *m_border_ring, 1.0F, round, sides);
}

void panel_painter::tabs(render_container &container, float x0, float x1, float top, float bottom, int count, int shown, float radius, rgb_t color)
{
	auto const [width, height] = pixel_size(container);
	if ((1.0F > width) || (1.0F > height) || (1 > count))
		return;

	// the edges of the tabs take the pixels they fall in, as the edges of a box do. the side between two tabs is one
	// line, drawn by the tab shown if it is one of the two
	auto const on_edge = [width] (float value) { return std::round(value * width) / width; };
	float const tabwidth((x1 - x0) / float(count));
	for (int i = 0; count > i; ++i)
	{
		bool const first(0 == i), last(count - 1 == i), is_shown(shown == i);
		float const left(first ? x0 : on_edge(x0 + (float(i) * tabwidth)));
		float const right(last ? x1 : (on_edge(x0 + (float(i + 1) * tabwidth)) + (1.0F / width)));
		uint8_t sides(uint8_t(box_sides::TOP) | (is_shown ? 0U : uint8_t(box_sides::BOTTOM)));
		if (first || is_shown)
			sides |= uint8_t(box_sides::LEFT);
		if (last || is_shown || (shown != (i + 1)))
			sides |= uint8_t(box_sides::RIGHT);
		ring(container, lay_out(container, left, top, right, bottom, radius), color, *m_border_ring, 1.0F, box_corners::TOP, box_sides(sides));
	}
}


void panel_painter::focus_ring(render_container &container, float x0, float y0, float x1, float y1, float radius, rgb_t color, box_corners round)
{
	ring(container, lay_out(container, x0, y0, x1, y1, radius), color, *m_focus_ring, 2.0F, round, box_sides::ALL);
}

void panel_painter::ring(render_container &container, box const &bounds, rgb_t color, render_texture &corner, float thickness, box_corners round, box_sides sides)
{
	if (!color.a())
		return;

	auto const [width, height] = pixel_size(container);
	if ((1.0F > width) || (1.0F > height))
		return;

	auto const quad = [&container, &corner, color] (float l, float t, float r, float b, uint32_t orientation)
	{
		if ((r > l) && (b > t))
			container.add_quad(l, t, r, b, color, &corner, QUAD_FLAGS | PRIMFLAG_TEXORIENT(orientation));
	};
	auto const rect = [&container, color] (float l, float t, float r, float b)
	{
		if ((r > l) && (b > t))
			container.add_rect(l, t, r, b, color, PRIMFLAG_BLENDMODE(BLENDMODE_ALPHA));
	};

	// the edges are as many pixels thick as the ring of the corners, and never meet inside a narrow box
	float const tx(std::min(thickness / width, 0.5F * (bounds.x1 - bounds.x0)));
	float const ty(std::min(thickness / height, 0.5F * (bounds.y1 - bounds.y0)));
	corners const c(round_corners(round));
	uint8_t const drawn{uint8_t(sides)};
	bool const top(0 != (drawn & uint8_t(box_sides::TOP)));
	bool const bottom(0 != (drawn & uint8_t(box_sides::BOTTOM)));
	bool const left(0 != (drawn & uint8_t(box_sides::LEFT)));
	bool const right(0 != (drawn & uint8_t(box_sides::RIGHT)));
	if (c.top_left)
		quad(bounds.x0, bounds.y0, bounds.x0 + bounds.rx, bounds.y0 + bounds.ry, ROT0);
	if (c.top_right)
		quad(bounds.x1 - bounds.rx, bounds.y0, bounds.x1, bounds.y0 + bounds.ry, ORIENTATION_FLIP_X);
	if (c.bottom_left)
		quad(bounds.x0, bounds.y1 - bounds.ry, bounds.x0 + bounds.rx, bounds.y1, ORIENTATION_FLIP_Y);
	if (c.bottom_right)
		quad(bounds.x1 - bounds.rx, bounds.y1 - bounds.ry, bounds.x1, bounds.y1, ORIENTATION_FLIP_X | ORIENTATION_FLIP_Y);

	// none of the pieces lies over another, that a ring translucent as a rule is nowhere twice as dark
	auto const past = [] (bool round, float corner, float edge) { return round ? (std::max)(corner, edge) : edge; };
	if (top)
		rect(bounds.x0 + past(c.top_left, bounds.rx, left ? 0.0F : tx), bounds.y0, bounds.x1 - past(c.top_right, bounds.rx, right ? 0.0F : tx), bounds.y0 + ty);
	if (bottom)
		rect(bounds.x0 + past(c.bottom_left, bounds.rx, left ? 0.0F : tx), bounds.y1 - ty, bounds.x1 - past(c.bottom_right, bounds.rx, right ? 0.0F : tx), bounds.y1);
	if (left)
		rect(bounds.x0, bounds.y0 + past(c.top_left, bounds.ry, top ? ty : 0.0F), bounds.x0 + tx, bounds.y1 - past(c.bottom_left, bounds.ry, bottom ? ty : 0.0F));
	if (right)
		rect(bounds.x1 - tx, bounds.y0 + past(c.top_right, bounds.ry, top ? ty : 0.0F), bounds.x1, bounds.y1 - past(c.bottom_right, bounds.ry, bottom ? ty : 0.0F));
}


// antialiased top left quarter of a disc
void panel_painter::render_corner(bitmap_argb32 &dest, bitmap_argb32 &source, const rectangle &sbounds, void *param)
{
	float const radius = float(std::min(dest.width(), dest.height()));
	for (int y = 0; y < dest.height(); y++)
	{
		for (int x = 0; x < dest.width(); x++)
		{
			float const coverage = std::clamp(((1.0F - corner_distance(dest, x, y)) * radius) + 0.5F, 0.0F, 1.0F);
			dest.pix(y, x) = rgb_t(uint8_t(coverage * 255.0F), 0xff, 0xff, 0xff);
		}
	}
}


// antialiased top left quarter of a ring, as thick as the edges it joins
template <unsigned Thickness>
void panel_painter::render_ring(bitmap_argb32 &dest, bitmap_argb32 &source, const rectangle &sbounds, void *param)
{
	// in a corner too small for the ring the ring is as thick as the corner is round
	float const radius = float(std::min(dest.width(), dest.height()));
	float const thickness = std::min(float(Thickness), std::max(1.0F, 0.5F * radius));
	for (int y = 0; y < dest.height(); y++)
	{
		for (int x = 0; x < dest.width(); x++)
		{
			float const inside = (1.0F - corner_distance(dest, x, y)) * radius;
			float const coverage = std::clamp(inside + 0.5F, 0.0F, 1.0F) - std::clamp(inside - thickness + 0.5F, 0.0F, 1.0F);
			dest.pix(y, x) = rgb_t(uint8_t(coverage * 255.0F), 0xff, 0xff, 0xff);
		}
	}
}


void panel_painter::render_shadow_corner(bitmap_argb32 &dest, bitmap_argb32 &source, const rectangle &sbounds, void *param)
{
	for (int y = 0; y < dest.height(); y++)
		for (int x = 0; x < dest.width(); x++)
			dest.pix(y, x) = rgb_t(shadow_alpha(1.0F - corner_distance(dest, x, y)), 0xff, 0xff, 0xff);
}


void panel_painter::render_shadow_side(bitmap_argb32 &dest, bitmap_argb32 &source, const rectangle &sbounds, void *param)
{
	for (int y = 0; y < dest.height(); y++)
		for (int x = 0; x < dest.width(); x++)
			dest.pix(y, x) = rgb_t(shadow_alpha((float(x) + 0.5F) / float(dest.width())), 0xff, 0xff, 0xff);
}


void panel_painter::render_shadow_cap(bitmap_argb32 &dest, bitmap_argb32 &source, const rectangle &sbounds, void *param)
{
	for (int y = 0; y < dest.height(); y++)
		for (int x = 0; x < dest.width(); x++)
			dest.pix(y, x) = rgb_t(shadow_alpha((float(y) + 0.5F) / float(dest.height())), 0xff, 0xff, 0xff);
}


/***************************************************************************
    ICONS
***************************************************************************/

namespace {

// an icon as a mask, in a square of the given size in pixels: white where its drawing covers, so that the palette gives
// it its colour
void rasterise_icon(NSVGrasterizer &rasterizer, std::string &xml, s32 pix_size, bitmap_argb32 &mask)
{
	// the parser writes into the text it reads
	util::nsvg_image_ptr const svg(nsvgParse(xml.data(), "px", 72));
	bitmap_argb32 drawing;
	drawing.resize(pix_size, pix_size);
	nsvgRasterize(
			&rasterizer,
			svg.get(),
			0, 0, float(pix_size) / (std::max)(svg->width, svg->height),
			reinterpret_cast<unsigned char *>(&drawing.pix(0)),
			pix_size, pix_size,
			drawing.rowbytes());
	mask.resize(pix_size, pix_size);
	for (s32 y = 0; pix_size > y; ++y)
	{
		u32 const *const src(&drawing.pix(y, 0));
		u32 *const dst(&mask.pix(y, 0));
		for (s32 x = 0; pix_size > x; ++x)
		{
			// the rasteriser writes the channels of a pixel in the order red, green, blue and alpha
			u8 const alpha(reinterpret_cast<u8 const *>(src + x)[3]);
			dst[x] = rgb_t(alpha, 0xff, 0xff, 0xff);
		}
	}
}

// the drawing of an icon
std::string icon_drawing(icon which)
{
	switch (which)
	{
	case icon::SEARCH:
		{
			std::string xml;
			append_icon_header(xml);
			xml.append(TOOLBAR_ICON_MAGNIFIER);
			append_icon_footer(xml);
			return xml;
		}
	case icon::LEFT_PANEL:          return panel_toggle_icon(false, false, true);
	case icon::LEFT_PANEL_HIDDEN:   return panel_toggle_icon(false, false, false);
	case icon::BOTTOM_PANEL:        return panel_toggle_icon(true, true, true);
	case icon::BOTTOM_PANEL_HIDDEN: return panel_toggle_icon(true, true, false);
	case icon::RIGHT_PANEL:         return panel_toggle_icon(false, true, true);
	case icon::RIGHT_PANEL_HIDDEN:  return panel_toggle_icon(false, true, false);
	case icon::NO_IMAGE:            return no_image_icon();
	default:                        return toolbar_icons()[unsigned(which)];
	}
}

} // anonymous namespace


icon_store::icon_store(render_manager &render)
	: m_render(render)
	, m_entries()
{
	for (entry &e : m_entries)
		e.texture = render.texture_alloc();
}

icon_store::~icon_store()
{
	for (entry const &e : m_entries)
		m_render.texture_free(e.texture);
}

render_texture &icon_store::texture(icon which, s32 pixel_size)
{
	// an icon is as many pixels wide as high; what is drawn of it at a size never changes, so that it is drawn again
	// only where the size does
	s32 const size((std::max)(s32(1), pixel_size));
	entry &e(m_entries[unsigned(which)]);
	if (e.size != size)
	{
		std::string xml(icon_drawing(which));
		util::nsvg_rasterizer_ptr const rasterizer(nsvgCreateRasterizer());
		rasterise_icon(*rasterizer, xml, size, e.mask);
		e.texture->set_bitmap(e.mask, e.mask.cliprect(), TEXFORMAT_ARGB32);
		e.size = size;
	}
	return *e.texture;
}

} // namespace ui
