// license:BSD-3-Clause
// copyright-holders:David Broman
/*********************************************************************

    srcdbg_provider_simple.cpp

    Implementation of interface to source-debugging info for the
    "simple" format

***************************************************************************/


#include "emu.h"
#include "srcdbg_provider_simple.h"

#include "emuopts.h"
#include "fileio.h"
#include "path.h"
#include "../../devices/cpu/m6809/m6809.h"
#include "debugger.h"
#include "srcdbg_api.h"
#include "srcdbg_info.h"

#include "corestr.h"

#include <filesystem>
#include <sstream>

#define LOG_WARNING     (1U << 1)
// need to set LOG_OUTPUT_FUNC or LOG_OUTPUT_STREAM because there's no logerror outside devices
#define LOG_OUTPUT_FUNC osd_printf_verbose
#define VERBOSE         (0)
#include "logmacro.h"


// ------------------------------------------------------------------------------------
// Static helpers
// ------------------------------------------------------------------------------------

#if defined(_WIN32)
#define PATH_PREFIX_COMPARE core_strnicmp
#else
#define PATH_PREFIX_COMPARE strncmp
#endif

// Normalize path separators for easier comparisons
static void normalize_path_separators(std::string & path)
{
	strreplace(path, "/", PATH_SEPARATOR);
	strreplace(path, "\\", PATH_SEPARATOR);
}


// This normalizes the path map (which maps built paths to local paths)
// by normalizing each member path
static void normalize_path_map(std::string & path_map)
{
	if (path_map.empty())
	{
		return;
	}

	// Terse way to count paths
	int num_semis = strreplace(path_map, ";", ";");
	if (num_semis % 2 == 0)
	{
		// There should be an even number of paths in a path map.
		// So there should be an odd number of semicolons separating
		// the paths.  But it's even, so fail with an error message
		throw emu_fatalerror(
			"Invalid value found for option %s: '%s'\n"
			"There must be an even number of paths, with (an odd number of) semicolons between them",
			OPTION_SRCDBGPREFIXMAP,
			path_map);
	}

	normalize_path_separators(path_map);
}


// Returns whether the right-most characters of full_string match suffix
static bool suffix_match(const char * full_string, const char * suffix, bool case_sensitive)
{
	size_t full_string_length = strlen(full_string);
	size_t suffix_length = strlen(suffix);
	if (full_string_length < suffix_length)
	{
		return false;
	}

	if (case_sensitive)
	{
		return strcmp(full_string + full_string_length - suffix_length, suffix) == 0;
	}

	return core_stricmp(full_string + full_string_length - suffix_length, suffix) == 0;
}

// Given a MAME_SRCDBG_REGISTER_* id, use the specified device_state_interface
// to return the symbol for that register, usable in a debugger expression
static bool symbol_from_reg_id(const device_state_interface * state, char reg_id, const char *& symbol)
{
	// Compare by shortname to avoid dependency on types that don't
	// appear in all builds
	const char * device_name = state->device().shortname();
	if (strcmp(device_name, "mc6809") == 0 ||
		strcmp(device_name, "mc6809e") == 0 ||
		strcmp(device_name, "m6809") == 0)
	{
		struct m6809_reg_id_entry
		{
			char srcdbg_reg_id;
			int m6809_reg_id;
		};
		m6809_reg_id_entry srcdbg_reg_id_to_m6809_reg_id[] =
		{
			{ MAME_SRCDBG_REGISTER_6809_PC, M6809_PC },
			{ MAME_SRCDBG_REGISTER_6809_SP, M6809_S },
			{ MAME_SRCDBG_REGISTER_6809_CC, M6809_CC },
			{ MAME_SRCDBG_REGISTER_6809_A,  M6809_A },
			{ MAME_SRCDBG_REGISTER_6809_B,  M6809_B },
			{ MAME_SRCDBG_REGISTER_6809_D,  M6809_D },
			{ MAME_SRCDBG_REGISTER_6809_U,  M6809_U },
			{ MAME_SRCDBG_REGISTER_6809_X,  M6809_X },
			{ MAME_SRCDBG_REGISTER_6809_Y,  M6809_Y },
			{ MAME_SRCDBG_REGISTER_6809_DP, M6809_DP },
		};

		for (u32 i = 0; i < std::size(srcdbg_reg_id_to_m6809_reg_id); i++)
		{
			if (srcdbg_reg_id_to_m6809_reg_id[i].srcdbg_reg_id == reg_id)
			{
				symbol = state->state_find_entry(
					srcdbg_reg_id_to_m6809_reg_id[i].m6809_reg_id)->symbol().c_str();
				return true;
			}
		}
	}
	// else if (...)
	// If new CPUs get srcdbg enabled, they can get their own else if clauses
	// below.  Though if enough CPUs participate, it might make more sense
	// to replace all this with a new virtual on device_state_interface
	// which takes the srcdbg reg id and returns the symbol.  That data
	// could be fed by calls to a new state_add overload.

	return false;
}


// ------------------------------------------------------------------------------------
// srcdbg_import class (callbacks) implementation
// An instance of this is passed to srcdbg_format_simp_read to populate
// srcdbg_provider_simple with contents from the debugging info file
// ------------------------------------------------------------------------------------


// Constructor receives the srcdbg_provider_simple instance this is reponsible for
// importing data into
srcdbg_import::srcdbg_import(srcdbg_provider_simple & srcdbg_simple)
	: m_srcdbg_simple(srcdbg_simple)
	, m_symbol_names()
	, m_normalized_debug_source_path_map(srcdbg_simple.m_machine.options().srcdbg_prefix_map())
{
	normalize_path_map(m_normalized_debug_source_path_map);
}


bool srcdbg_import::on_read_source_path(u32 source_path_index, std::string && source_path)
{
	// srcdbg_format_simp_read is required to notify in (contiguous) index order
	assert (m_srcdbg_simple.m_source_file_paths.size() == source_path_index);

	normalize_path_separators(source_path);

	std::string local;
	generate_local_path(source_path, local);
	srcdbg_provider_base::source_file_path sfp(std::move(source_path), std::move(local));
	m_srcdbg_simple.m_source_file_paths.push_back(std::move(sfp));
	return true;
}


bool srcdbg_import::end_read_source_paths()
{
	// Ensure m_linemaps_by_line is pre-sized so as we encounter a mapping, we'll always have
	// an entry ready for its source file index.
	m_srcdbg_simple.m_linemaps_by_line.reserve(m_srcdbg_simple.m_source_file_paths.size());
	m_srcdbg_simple.m_linemaps_by_line.resize(m_srcdbg_simple.m_source_file_paths.size());
	return true;
}


bool srcdbg_import::on_read_line_mapping(const srcdbg_line_mapping & line_map)
{
	m_srcdbg_simple.m_linemaps_by_address.push_back(line_map);
	srcdbg_provider_simple::address_line addrline = {line_map.range.address_first, line_map.range.address_last, line_map.line_number};
	m_srcdbg_simple.m_linemaps_by_line[line_map.source_file_index].push_back(addrline);
	return true;
}


bool srcdbg_import::end_read_line_mappings()
{
	// For each source file, sort its linemaps_by_line by line number
	for (u32 file_idx = 0; file_idx < m_srcdbg_simple.m_source_file_paths.size(); file_idx++)
	{
		std::sort(
			m_srcdbg_simple.m_linemaps_by_line[file_idx].begin(),
			m_srcdbg_simple.m_linemaps_by_line[file_idx].end(),
			[] (const srcdbg_provider_simple::address_line& adrline1, const srcdbg_provider_simple::address_line &adrline2)
			{
				if (adrline1.line_number == adrline2.line_number)
				{
					return adrline1.address_first < adrline2.address_first;
				}
				return adrline1.line_number < adrline2.line_number;
			});
	}

	// Sort the linemaps_by_address by the first address of each range
	std::sort(
		m_srcdbg_simple.m_linemaps_by_address.begin(),
		m_srcdbg_simple.m_linemaps_by_address.end(),
		[] (const srcdbg_line_mapping &linemap1, const srcdbg_line_mapping &linemap2)
		{
			return linemap1.range.address_first < linemap2.range.address_first;
		});

	return true;
}


bool srcdbg_import::on_read_symbol_name(u32 symbol_name_index, std::string && symbol_name)
{
	// srcdbg_format_simp_read is required to notify in (contiguous) index order
	assert (m_symbol_names.size() == symbol_name_index);
	m_symbol_names.push_back(std::move(symbol_name));
	return true;
}


bool srcdbg_import::on_read_global_fixed_symbol_value(const global_fixed_symbol_value & value)
{
	srcdbg_provider_base::global_fixed_symbol sym(m_symbol_names[value.symbol_name_index], value.symbol_value, value.symbol_flags);
	m_srcdbg_simple.m_global_fixed_symbols.push_back(std::move(sym));
	return true;
}


bool srcdbg_import::on_read_local_fixed_symbol_value(const local_fixed_symbol_value & value)
{
	std::vector<local_fixed_address_range> ranges;
	local_fixed_address_range * local_fixed_address_ranges = get_local_fixed_address_ranges(value);
	for (u32 i = 0; i < value.num_address_ranges; i++)
	{
		ranges.push_back(std::move(local_fixed_address_ranges[i]));
	}

	srcdbg_provider_base::local_fixed_symbol sym(
		m_symbol_names[value.symbol_name_index],
		std::move(ranges));

	m_srcdbg_simple.m_local_fixed_symbols.push_back(std::move(sym));

	return true;
}


bool srcdbg_import::on_read_local_relative_symbol_value(const local_relative_symbol_value & value)
{
	std::vector<local_relative_eval_rule> eval_rules;
	local_relative_eval_rule * local_relative_eval_rules = get_local_relative_eval_rules(value);
	for (u32 i = 0; i < value.num_local_relative_eval_rules; i++)
	{
		eval_rules.push_back(std::move(local_relative_eval_rules[i]));
	}

	srcdbg_provider_base::local_relative_symbol sym(m_symbol_names[value.symbol_name_index], eval_rules);
	m_srcdbg_simple.m_local_relative_symbols.push_back(std::move(sym));

	return true;
}

// Helper to take the source file's "built" path (as output by the assembler / compiler
// that generated the source-debugging information file), and find the local path
// on the MAME user's host system where the source file can be found.
// Makes use of (1) the source prefix map (specified by the user, which replaces a
// left substring of a built path with a local-friendly substring, e.g., to change
// drive letters or parent folders), and (2) a source file search path (set of
// paths specified by the user where source files can be found).
void srcdbg_import::generate_local_path(const std::string & built, std::string & local)
{
	namespace fs = std::filesystem;
	local = built;                          // Default local path to the originally built source path
	apply_source_prefix_map(local);         // If built matches a prefix, apply the map
	if (osd_is_absolute_path(local))        // If local is already absolute, we're done
	{
		return;
	}

	// Go through source search path until we can construct an
	// absolute path to an existing file
	path_iterator path(m_srcdbg_simple.m_machine.options().srcdbg_search_path());
	std::string source_dir;
	while (path.next(source_dir))
	{
		std::string new_local = util::path_append(source_dir, local);
		if (fs::exists(fs::status(new_local)))
		{
			// Found an existing absolute path, done
			local = std::move(new_local);
			normalize_path_separators(local);
			return;
		}
	}

	// None found, leave local == built
}


// Helper to apply the source prefix map specified by the user, which replaces a
// left substring of a built path with a local-friendly substring, e.g., to change
// drive letters or parent folders
void srcdbg_import::apply_source_prefix_map(std::string & local)
{
	if (m_normalized_debug_source_path_map.empty())
	{
		return;
	}

	path_iterator path(m_normalized_debug_source_path_map);
	std::string prefix_find, prefix_replace;
	while (path.next(prefix_find))
	{
		if (!path.next(prefix_replace))
		{
			// Treat final path as empty.  (Semicolon delimiters have already been counted,
			// so the path prefix format is known to be valid.)
			prefix_replace = "";
		}

		if (PATH_PREFIX_COMPARE(prefix_find.c_str(), local.c_str(), prefix_find.size()) == 0)
		{
			// Found a match; replace local's prefix_find with prefix_replace
			std::string new_local = prefix_replace;
			new_local += &local[prefix_find.size()];
			local = std::move(new_local);
			return;
		}
	}

	// If we made it here, no match.  So leave local alone
}


// ------------------------------------------------------------------------------------
// srcdbg_provider_simple class implementation
// ------------------------------------------------------------------------------------

srcdbg_provider_simple::srcdbg_provider_simple(const running_machine& machine)
	: srcdbg_provider_base()
	, m_machine(machine)
	, m_source_file_paths()
	, m_linemaps_by_address()
	, m_linemaps_by_line()
{
}

// Simple helper to get address offset (sdoffset) from srcdbg_info
s32 srcdbg_provider_simple::get_offset() const
{
	return m_machine.debugger().get_srcdbg_info()->get_offset();
}

// Called during expression evaluation to convert a user-specified path to
// the corresponding source-file-path index.  Uses heuristics to allow
// either path separator on all platforms, and to allow incomplete paths
// when there is an unambiguous match
std::optional<u32> srcdbg_provider_simple::file_path_to_index(const char * file_path) const
{
	std::string file_path_str = file_path;
	normalize_path_separators(file_path_str);

	// Keep track of file path matches as they're encountered.  In
	// descending order of preference, these are considered matches:
	// 1) Case-sensitive, full path match
	// 2) Case-insensitive, full path match
	// 3) Case-sensitive, suffix match
	// 4) Case-insensitive, suffix match
	std::vector<u32> full_insensitive;
	std::vector<u32> suffix_sensitive;
	std::vector<u32> suffix_insensitive;
	for (u32 i=0; i < m_source_file_paths.size(); i++)
	{
		// Full, case-sensitive match?  Done.
		if (strcmp(m_source_file_paths[i].built(), file_path_str.c_str()) == 0 ||
			strcmp(m_source_file_paths[i].local(), file_path_str.c_str()) == 0)
		{
			return i;
		}
		// Full, case-insensitive match?  Save and see if we find anything better
		else if (core_stricmp(m_source_file_paths[i].built(), file_path_str) == 0 ||
			core_stricmp(m_source_file_paths[i].local(), file_path_str) == 0)
		{
			full_insensitive.push_back(i);
		}
		// Suffix, case-sensitive match?  Save and see if we find anything better
		else if (suffix_match(m_source_file_paths[i].built(), file_path_str.c_str(), true) ||
			suffix_match(m_source_file_paths[i].local(), file_path_str.c_str(), true))
		{
			suffix_sensitive.push_back(i);
		}
		// Suffix, case-insensitive match?  Save and see if we find anything better
		else if (suffix_match(m_source_file_paths[i].built(), file_path_str.c_str(), false) ||
			suffix_match(m_source_file_paths[i].local(), file_path_str.c_str(), false))
		{
			suffix_insensitive.push_back(i);
		}
	}

	// Go through lists in descending priority order to find a match
	const std::vector<u32> * match_lists[] = { &full_insensitive, &suffix_sensitive, &suffix_insensitive };
	for (u32 list_idx = 0; list_idx < 3; list_idx++)
	{
		if (match_lists[list_idx]->size() == 1)
		{
			return match_lists[list_idx]->at(0);
		}

		if (match_lists[list_idx]->size() > 1)
		{
			// Error: file_path ambiguous
			return std::optional<u32>();
		}
	}

	// Error: file_path not found
	return std::optional<u32>();
}


// Given a source file & line number, return all address ranges attributable to that line
void srcdbg_provider_simple::file_line_to_address_ranges(u32 file_index, u32 line_number, std::vector<address_range> & ranges) const
{
	if (file_index >= m_linemaps_by_line.size())
	{
		return;
	}

	const std::vector<address_line> & list = m_linemaps_by_line[file_index];
	if (list.size() == 0)
	{
		return;
	}

	s32 offset = get_offset();

	auto answer = std::lower_bound(
		list.cbegin(),
		list.cend(),
		line_number,
		[] (auto const &adrline, u32 line) { return adrline.line_number < line; });

	// m_line_maps_by_line is sorted by line, then address.  answer is the leftmost entry
	// with line_number <= answer->line_number.  Add all ranges with matching line number
	while (answer < list.cend() && answer->line_number == line_number)
	{
		// Add range, applying offset first
		ranges.push_back(address_range(answer->address_first + offset, answer->address_last + offset));
		answer++;
	}
}


// Given an address, return the source file & line number attributable to the
// range of addresses that includes the specified address
bool srcdbg_provider_simple::address_to_file_line (offs_t address, file_line & loc) const
{
	if (m_linemaps_by_address.size() == 0)
	{
		return false;
	}

	// Undo offset so lookup uses addresses originally present in debugging information file
	s32 offset = get_offset();
	address -= offset;

	auto guess = std::lower_bound(
		m_linemaps_by_address.cbegin(),
		m_linemaps_by_address.cend(),
		address,
		[] (auto const &linemap, u16 addr) { return linemap.range.address_first < addr; });
	if (guess == m_linemaps_by_address.cend())
	{
		// address > last mapped address_first, so consider the last address range
		guess--;
	}

	// m_linemaps_by_address is sorted by address_first.  guess is
	// the leftmost entry with address <= guess->address_first.  If they're
	// equal, guess is our answer.  Otherwise, check the preceding entry.
	if (guess->range.address_first <= address && address <= guess->range.address_last)
	{
		loc.set(guess->source_file_index, guess->line_number);
		return true;
	}

	if (guess == m_linemaps_by_address.cbegin())
	{
		return false;
	}

	guess--;
	if (guess->range.address_first <= address && address <= guess->range.address_last)
	{
		loc.set(guess->source_file_index, guess->line_number);
		return true;
	}

	return false;
}


// Called by value() for srcdbg global symbols.  Applies offset as necessary.
u64 srcdbg_provider_simple::get_global_fixed_sym_value(u32 global_idx) const
{
	offs_t value = m_global_fixed_symbols[global_idx].value();

	// Apply offset to symbol when appropriate
	if ((m_global_fixed_symbols[global_idx].flags() & MAME_SRCDBG_SYMFLAG_CONSTANT) == 0)
	{
		value += get_offset();
	}

	return value;
}


// Called by is_in_scope() for srcdbg local-fixed symbols.
bool srcdbg_provider_simple::is_local_fixed_sym_in_scope(u32 local_fixed_idx) const
{
	const device_state_interface * state =
		device_interface_enumerator<device_state_interface>(m_machine.root_device()).first();

	u64 pc = state->state_find_entry(STATE_GENPC)->value();
	for (const local_fixed_address_range & val : m_local_fixed_symbols[local_fixed_idx].ranges())
	{
		if (addr_in_range(pc, val.range.address_first, val.range.address_last))
		{
			return true;
		}
	}

	return false;
}


// Called by value() for srcdbg local-fixed symbols.  Applies offset as necessary.
u64 srcdbg_provider_simple::get_local_fixed_sym_value(u32 local_fixed_idx) const
{
	const device_state_interface * state =
		device_interface_enumerator<device_state_interface>(m_machine.root_device()).first();

	u64 pc = state->state_find_entry(STATE_GENPC)->value();
	for (const local_fixed_address_range & val : m_local_fixed_symbols[local_fixed_idx].ranges())
	{
		if (addr_in_range(pc, val.range.address_first, val.range.address_last))
		{
			// Apply offset to symbol when appropriate
			offs_t value = val.symbol_value;
			if ((val.symbol_flags & MAME_SRCDBG_SYMFLAG_CONSTANT) == 0)
			{
				value += get_offset();
			}

			return value;
		}
	}

	// is_in_scope gates the calling of this function
	assert (false && "get_local_fixed_sym_value called when out of scope");
	return 0;
}

// Called by is_in_scope() for srcdbg local-relative symbols.
bool srcdbg_provider_simple::is_local_relative_sym_in_scope(u32 m_local_relative_idx) const
{
	const device_state_interface * state =
		device_interface_enumerator<device_state_interface>(m_machine.root_device()).first();

	u64 pc = state->state_find_entry(STATE_GENPC)->value();
	for (const local_relative_eval_rule & val : m_local_relative_symbols[m_local_relative_idx].eval_rules())
	{
		if (addr_in_range(pc, val.range.address_first, val.range.address_last))
		{
			return true;
		}
	}

	return false;
}

// Called by value() for srcdbg local-relative symbols.
u64 srcdbg_provider_simple::get_local_relative_sym_value(u32 local_relative_idx, symbol_table & symtable) const
{
	const device_state_interface * state =
		device_interface_enumerator<device_state_interface>(m_machine.root_device()).first();

	u64 pc = state->state_find_entry(STATE_GENPC)->value();
	for (const local_relative_eval_rule & val : m_local_relative_symbols[local_relative_idx].eval_rules())
	{
		if (addr_in_range(pc, val.range.address_first, val.range.address_last))
		{
			return evaluate_local_relative_rule(
				state,
				m_local_relative_symbols[local_relative_idx].name(),
				val,
				symtable);
		}
	}

	// is_in_scope gates the calling of this function
	assert (false && "get_local_relative_sym_value called when out of scope");
	return 0;
}

// Helper used by get_local_relative_sym_value() to generate a string
// expression (a register + an offset) to be evaluated to determine the
// local relative symbol's value
u64 srcdbg_provider_simple::evaluate_local_relative_rule(const device_state_interface * state, const char * name, const local_relative_eval_rule & val, symbol_table & symtable) const
{
	// Create expression string that adds the register to the offset.
	// - 'ns\' forces interpretation of register name to use the built-in
	//   symbol, and not any conflicting source-level debugging symbols
	//   of the same name.
	// - Expression evaluator does not support negative numbers, so take
	//   cases on whether we need to subtract abs(reg offset) or just
	//   add it.
	// - Expression evaluator defaults to hex, so explicitly use # for decimal
	const char * symbol;
	if (symbol_from_reg_id(state, val.reg, symbol))
	{
		std::string expr = util::string_format(
			"(ns\\%s %s #%d)",
			symbol,
			(val.reg_offset < 0 ? "-" : "+"),
			abs(val.reg_offset));
		return parsed_expression(symtable, expr).execute();
	}

	LOGMASKED(
		LOG_WARNING,
		"Local relative '%s' warning: cannot find register ID %d\n",
		name,
		val.reg);

	return 0;
}
