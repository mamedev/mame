// license:BSD-3-Clause
// copyright-holders:David Broman
/*********************************************************************

    srcdbg_util.cpp

    Internal helpers for srcdbg library.  Since srcdbg cannot rely
    on other MAME libraries, this file may include functionality
    found elsewhere in MAME

    WARNING: Tools external to MAME should only use functionality
    declared in srcdg_format.h and srcdbg_api.h.

***************************************************************************/

#include "srcdbg_util.h"

#include <stdarg.h>

#include <vector>

// Like sprintf, but for std::string
void srcdbg_sprintf(std::string & out, const char * format, ...)
{
	va_list vaArgs;
	va_start(vaArgs, format);

	// one pass to get the size, using a copy of the arg array
	va_list vaArgsCopy;
	va_copy(vaArgsCopy, vaArgs);
	const int length = std::vsnprintf(nullptr, 0, format, vaArgsCopy);
	va_end(vaArgsCopy);
	if (length < 0)
	{
		out = "";
		return;
	}

	// second pass to generate the actual formatted string
	std::vector<char> chars(length + 1);
	std::vsnprintf(chars.data(), chars.size(), format, vaArgs);
	va_end(vaArgs);
	out = std::string(chars.data(), length);
}
