// license:BSD-3-Clause
// copyright-holders:Vas Crabb
#ifndef MAME_FRONTEND_UI_TOOLBAR_IPP
#define MAME_FRONTEND_UI_TOOLBAR_IPP
#pragma once

// the drawings of the icons the interface has, as SVG text; included by the file that keeps them as textures, after the
// header that numbers them

namespace ui {

namespace {

// TODO: move this to external image files and zlib compress them into a source file as part of the build process

// the icons of the toolbar are drawn as lines of the ninth of their width, white, in a square of a hundred with room
// for the line around it
void append_icon_header(std::string &xml)
{
	xml.append("<?xml version='1.0' encoding='UTF-8' standalone='no'?>")
			.append("<svg xmlns:svg='http://www.w3.org/2000/svg' xmlns='http://www.w3.org/2000/svg' version='1.1' height='116' width='116' viewBox='-8 -8 116 116'>")
			.append("<g fill='none' stroke='#ffffff' stroke-width='9' stroke-linejoin='round' stroke-linecap='round'>");
}

void append_icon_footer(std::string &xml)
{
	xml.append("</g></svg>");
}

// the frame of the buttons that go back, that leave and that show and hide the panels
constexpr char const *const TOOLBAR_ICON_FRAME =
		"<rect x='8' y='8' width='84' height='84' rx='18' />";

// the star of the favourites
constexpr char const *const TOOLBAR_ICON_STAR =
		"<path d='M 50,12 60.3,39.8 90,41 66.6,59.4 74.7,88 50,71.5 25.3,88 33.4,59.4 10,41 39.7,39.8 Z' />";

// the magnifier of looking for something: the audit of the media, and the search typed in a list
constexpr char const *const TOOLBAR_ICON_MAGNIFIER =
		"<circle cx='43' cy='43' r='33' />"
		"<path d='M 66.5,66.5 91,91' />";

// the icons of the buttons of the toolbar: the favourites star, the diskette of the export, the
// magnifier of the audit, the sign of the information, the way back, the way out, and the star of
// an item that is a favourite
std::array<std::string, unsigned(icon::SEARCH)> const &toolbar_icons()
{
	static const std::array<std::string, unsigned(icon::SEARCH)> icons = [] {
		std::array<std::string, unsigned(icon::SEARCH)> result;
		for (std::string &xml : result)
			append_icon_header(xml);
		result[unsigned(icon::FAVORITE)].append(TOOLBAR_ICON_STAR);
		result[unsigned(icon::SAVE)]
				.append("<path d='M 28,8 H 82 L 92,18 V 88 A 4,4 0 0,1 88,92 H 12 A 4,4 0 0,1 8,88 V 12 A 4,4 0 0,1 12,8 Z' />")
				.append("<path d='M 28,8 V 30 A 3,3 0 0,0 31,33 H 69 A 3,3 0 0,0 72,30 V 8' />")
				.append("<path d='M 26,92 V 62 A 3,3 0 0,1 29,59 H 71 A 3,3 0 0,1 74,62 V 92' />");
		result[unsigned(icon::AUDIT)].append(TOOLBAR_ICON_MAGNIFIER);
		result[unsigned(icon::INFO)]
				.append("<circle cx='50' cy='50' r='43' />")
				.append("<circle cx='50' cy='26.5' r='5.5' fill='#ffffff' stroke='none' />")
				.append("<path d='M 50,44 V 72' />");
		result[unsigned(icon::PREVMENU)]
				.append(TOOLBAR_ICON_FRAME)
				.append("<path d='M 46,30 26,50 46,70 M 26,50 H 56 A 18,18 0 0,0 74,32' />");
		result[unsigned(icon::EXIT)]
				.append(TOOLBAR_ICON_FRAME)
				.append("<path d='M 34,34 66,66 M 66,34 34,66' />");
		result[unsigned(icon::FAVORITE_SET)]
				.append("<g fill='#ffffff' stroke='#ffffff'>").append(TOOLBAR_ICON_STAR).append("</g>");
		for (std::string &xml : result)
			append_icon_footer(xml);
		return result;
	}();
	return icons;
}

// the sign of a missing image: a camera on a plate, in a square of a hundred; white where the plate is, the camera left
// out
std::string no_image_icon()
{
	std::string xml;
	xml.append("<?xml version='1.0' encoding='UTF-8' standalone='no'?>")
			.append("<svg xmlns:svg='http://www.w3.org/2000/svg' xmlns='http://www.w3.org/2000/svg' version='1.1' height='100' width='100' viewBox='0 0 100 100'>")
			.append("<path fill='#ffffff' fill-rule='evenodd' d='");
	// the plate
	xml.append("M 18,0 H 82 A 18,18 0 0,1 100,18 V 82 A 18,18 0 0,1 82,100 H 18 A 18,18 0 0,1 0,82 V 18 A 18,18 0 0,1 18,0 Z ");
	// the body of the camera, above and below the line across it
	xml.append("M 16,27.4 H 84 A 6,6 0 0,1 90,33.4 V 43.6 H 10 V 33.4 A 6,6 0 0,1 16,27.4 Z ");
	xml.append("M 10,45.6 H 90 V 72.9 A 6,6 0 0,1 84,78.9 H 16 A 6,6 0 0,1 10,72.9 Z ");
	// the lens: a ring, and the glass in it
	xml.append("M 39.9,52.8 A 18.1,18.1 0 0,1 76.1,52.8 A 18.1,18.1 0 0,1 39.9,52.8 Z ");
	xml.append("M 46.9,52.8 A 11.1,11.1 0 0,1 69.1,52.8 A 11.1,11.1 0 0,1 46.9,52.8 Z ");
	// the band of the line across the body that lies within the lens is the ring and the glass again, so that the line
	// stops at the lens
	xml.append("M 42.41,43.6 H 73.59 A 18.1,18.1 0 0,1 74.61,45.6 H 41.39 A 18.1,18.1 0 0,1 42.41,43.6 Z ");
	// the finder above the body with its window, and the two buttons
	xml.append("M 41.1,20.6 H 60.8 L 63.9,25.8 H 37.5 Z ");
	xml.append("M 47.6,21.8 H 54.4 V 25 H 47.6 Z ");
	xml.append("M 21.3,23.6 H 26.9 L 27.3,25.8 H 20.5 Z ");
	xml.append("M 73.4,22.6 H 81.7 L 82.6,25.8 H 72.5 Z");
	xml.append("' /></svg>");
	return xml;
}

// the icon of a button that shows and hides a panel: its frame divided crosswise into a third and two thirds, the third
// on the side of its panel, filled while the panel is shown
std::string panel_toggle_icon(bool bottom, bool far, bool shown)
{
	// the frame's line is the ninth of the icon wide, and the third is filled up to its inner edge
	std::string xml;
	append_icon_header(xml);
	xml.append(TOOLBAR_ICON_FRAME);
	xml.append(bottom ? "<path d='M 8,64 H 92' />" : (far ? "<path d='M 64,8 V 92' />" : "<path d='M 36,8 V 92' />"));
	if (shown)
	{
		xml.append("<path fill='#ffffff' stroke='none' d='");
		xml.append(
				bottom
				? "M 12.5,64 V 74 A 13.5,13.5 0 0,0 26,87.5 H 74 A 13.5,13.5 0 0,0 87.5,74 V 64 Z"
				: far
				? "M 64,12.5 H 74 A 13.5,13.5 0 0,1 87.5,26 V 74 A 13.5,13.5 0 0,1 74,87.5 H 64 Z"
				: "M 36,12.5 H 26 A 13.5,13.5 0 0,0 12.5,26 V 74 A 13.5,13.5 0 0,0 26,87.5 H 36 Z");
		xml.append("' />");
	}
	append_icon_footer(xml);
	return xml;
}

} // anonymous namespace

} // namespace ui

#endif // MAME_FRONTEND_UI_TOOLBAR_IPP
