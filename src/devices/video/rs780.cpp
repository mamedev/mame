// license:BSD-3-Clause
// copyright-holders:
// ATI Radeon HD 3200 integrated graphics (RS780).
// Only the features needed by Deathsmiles II have been implemented.

#include "emu.h"
#include "rs780.h"

#include "poly.h"

#include "screen.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <bitset>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <iterator>
#include <limits>
#include <optional>
#include <type_traits>
#include <utility>
#include <vector>

#if defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && (_M_IX86_FP >= 2))
#include <emmintrin.h>
#define RS780_SSE2
#endif

DEFINE_DEVICE_TYPE(RS780, rs780_device, "rs780", "ATI Radeon HD 3200")

// Coordinates passed to poly_manager have already been snapped to the
// R6xx 1/256-pixel grid. It owns scissoring, edge walking and interpolation
// at pixel centres. The R6xx backend still owns tiled memory and shaders.
namespace {

struct rs780_surface
{
	u64 base;
	int pitch;
	u32 mode;
	bool parallel;
};

// Include the padding at the bottom of tiled surfaces, and remove bank
// swizzle bits from the base. Only disjoint backing stores can be used
// concurrently. A shader sampling the destination must observe draw order.
struct surface_range
{
	surface_range(u64 base, u32 pitch, u32 rows, u32 mode, u32 words = 1)
		: first(mode >= 4 ? base & ~0x300ULL : base)
		, end(first + u64(pitch) * (mode >= 2 ? (rows + 7) & ~7U : rows) * words * 4)
	{
	}

	surface_range() : first(0), end(0) { }

	u32 *address(u64 byte_address) const
	{
		// Subtraction also rejects an address below the start of the mapping.
		const u64 offset = byte_address - first;
		return data && offset < end - first ? data + (offset >> 2) : nullptr;
	}

	bool overlaps(surface_range const &other) const { return first < other.end && other.first < end; }

	u64 first, end;
	u32 *data = nullptr;
};

} // anonymous namespace

struct rs780_device::gpu_vertex
{
	gpu_vector pos{}, param{}, uv{}, uv2{};
	bool has_param = false;
};

class rs780_device::renderer : public poly_manager<double, rs780_surface, 2, POLY_FLAG_SMALL_BUCKETS>
{
	template <typename Shader, typename Manager> class scanlines;

public:
	explicit renderer(rs780_device &gpu)
		: poly_manager(gpu.machine())
		, m_ordered(gpu.machine())
		, m_gpu(gpu)
	{
		// Prepared geometry is disposable host work. Save only architectural state.
		gpu.machine().save().register_presave(save_prepost_delegate(FUNC(renderer::discard), this));
		gpu.machine().save().register_preload(save_prepost_delegate(FUNC(renderer::discard), this));
	}

	// While the CP is waiting for scanout, later indirect buffers may
	// already be in the ring. Only vertex shaders run ahead. They read
	// private copies, with no access to live RAM, registers, timers or IRQs.
	struct vertex_job
	{
		struct page
		{
			u64 number;
			std::array<u32, 1024> words;
			bool used;
		};

		explicit vertex_job(rs780_device &gpu) : owner(gpu) { }
		rs780_device &owner;
		u64 command;
		u32 first;
		std::array<u32, CONTEXT_WORDS> state;
		std::array<u32, 3> vm;
		std::vector<page> pages;
		std::vector<u32> indices;
		std::vector<gpu_vertex> vertices;
		bool complete;

		// Copy or verify all the VS input ranges, including the complete
		// vertex resource table, all ALU constants and the boolean input.
		bool context(bool copy)
		{
			auto range = [this, copy](u32 reg, u32 bytes = 4)
			{
				const u32 start = (reg - 0x28000) / 4;
				if (copy)
					std::memcpy(&state[start], &owner.m_renderer->m_preview[start], bytes);
				return copy || !std::memcmp(&state[start], &owner.m_cp_state[start], bytes);
			};
			const std::array<u32, 3> window{ owner.m_gfx_regs[0x1410 / 4], owner.m_gfx_regs[0x1594 / 4], owner.m_gfx_regs[0x15b4 / 4] };
			if (copy)
				vm = window;
			return vm == window && range(0x28380, 128) && range(0x28858) && range(0x28894) && range(0x288e0)
				&& range(0x31000, 4096) && range(0x39180, 256 * 28) && range(0x3e384);
		}

		std::array<page *, 16> recent{};
		const u32 *read(u64 address)
		{
			page *&last = recent[(address >> 12) & 15];
			if (last && last->number == (address >> 12))
				return &last->words[(address >> 2) & 1023];
			for (auto &p : pages)
			{
				if (p.number == (address >> 12))
				{
					last = &p;
					p.used = true;
					return &p.words[(address >> 2) & 1023];
				}
			}
			return nullptr;
		}
	};

	void preview();
	void join();
	void discard()
	{
		join();
		m_count = 0;
		current_command = 0;
	}

	void prepare(u64 command, const u32 *args, u32 count);
	static void *run_vertices(void *param, int threadid);
	const vertex_job *find_vertices(vertex_reader &reader);
	~renderer() override { join(); }
	u64 current_command = 0;

private:
	void scan(u64 ring, u32 mask, u32 end);

	// Bound both the speculative queue and each job's private VM snapshot.
	static constexpr unsigned MAX_JOBS = 96;
	static constexpr unsigned MAX_PAGES = 256;

	// Scheduling heuristic only. The draw is validated in full either way.
	static constexpr unsigned LARGE_VERTEX_RANGE = 4096;

	std::array<u32, CONTEXT_WORDS> m_preview;
	std::vector<std::unique_ptr<vertex_job>> m_jobs;
	u32 m_next = 0;
	u32 m_start = 0;
	unsigned m_count = 0;
	bool m_reading = false;
	bool m_full = false;
	bool m_pending = false;

public:

	// Only the linear framebuffer aperture has a unique backing store
	// throughout this interval. VM pages and the system aperture can
	// alias other resources even when their GPU addresses are distinct.
	bool framebuffer(surface_range const &range) const
	{
		const auto &regs = m_gpu.m_gfx_regs;
		const u64 base = m_gpu.igp_fb_base();
		return range.first < range.end && range.first >= base
			&& (!(regs[0x1410 / 4] & 1) || (range.end - 1) >> 12 < regs[0x1594 / 4] || range.first >> 12 > regs[0x15b4 / 4])
			&& ((range.end - 1) >> 22 < regs[0x2188 / 4] || range.first >> 22 > regs[0x2184 / 4])
			&& m_gpu.igp_vram(range.first - base) && m_gpu.igp_vram(range.end - 4 - base);
	}

	// The framebuffer can straddle two separate allocations. Resolve
	// direct accesses only for a whole, physically contiguous surface.
	// Keep the checked per-access path for VM pages, split surfaces and
	// system memory. No pointer survives the synchronous draw.
	bool map(surface_range &range) const
	{
		if (!framebuffer(range))
			return false;
		const u64 offset = range.first - m_gpu.igp_fb_base();
		const u32 host = m_gpu.m_mc[0x211] & 0xffff0000;
		if (m_gpu.m_mc[0x210] && host >= m_gpu.m_ram_base && host - m_gpu.m_ram_base < m_gpu.m_extram.bytes())
		{
			const u64 shared = m_gpu.m_extram.bytes() - (host - m_gpu.m_ram_base);
			if (offset < shared && range.end - m_gpu.igp_fb_base() > shared)
				return true;
		}
		range.data = m_gpu.igp_vram(offset);
		return true;
	}

	// Rectangles can be uploads, clears or copies. Commit their writes
	// before advancing to the next packet, including on shader failure.
	template <typename Shader>
	bool tile(int left, int right, int top, int bottom, const rs780_surface &target, Shader shader)
	{
		if (left >= right || top >= bottom)
			return true;

		auto submit = [&](auto &manager)
		{
			using manager_type = std::remove_reference_t<decltype(manager)>;
			using vertex = typename manager_type::vertex_t;
			scanlines<Shader, manager_type> draw(shader);
			manager.object_data().next() = target;
			manager.template render_tile<0>(rectangle(left, right - 1, top, bottom - 1), draw.callback(),
					vertex(left, top), vertex(right, bottom));
			manager.wait("RS780 rectangle");
			return draw.valid();
		};
		return target.parallel ? submit(*this) : submit(m_ordered);
	}

	// Only the pixel stage runs off-thread. The draw owns the decoded
	// program and bindings. Each primitive keeps its own clipped vertices
	// and interpolation constants until its last span has finished.
	template <typename Shader>
	class batch
	{
	public:
		explicit batch(renderer &owner) : m_owner(owner) { }
		~batch() { finish(); }

		bool finish()
		{
			if (!m_count)
				return true;
			m_owner.wait("RS780 indexed draw");
			bool valid = true;
			for (unsigned i = 0; i < m_count; ++i)
				valid &= m_spans[i]->valid();
			m_count = 0;
			return valid;
		}

		bool submit(const rectangle &clip, const rs780_surface &target, vertex_t &a, vertex_t &b, vertex_t &c, const Shader &shader)
		{
			if (m_count == m_spans.size() && !finish())
				return false;
			auto &draw = m_spans[m_count++].emplace(shader);
			m_owner.object_data().next() = target;
			m_owner.render_triangle<2>(clip, draw.callback(), a, b, c);
			return true;
		}

	private:
		renderer &m_owner;
		std::array<std::optional<scanlines<Shader, renderer>>, 256> m_spans;
		unsigned m_count = 0;
	};

	template <typename Shader>
	bool triangle(batch<Shader> *queue, const rectangle &clip, const rs780_surface &target, vertex_t a, vertex_t b, vertex_t c, Shader shader)
	{
		if (clip.empty())
			return true;

		if (queue)
		{
			a.p = { 1.0, 0.0 };
			b.p = { 0.0, 1.0 };
			c.p = { 0.0, 0.0 };
			return queue->submit(clip, target, a, b, c, shader);
		}

		// Interpolate two barycentric weights. The third is 1 - a - b.
		// The pixel shader applies the reciprocal W after interpolation.
		auto submit = [&](auto &manager)
		{
			using manager_type = std::remove_reference_t<decltype(manager)>;
			using vertex = typename manager_type::vertex_t;
			vertex v0(a.x, a.y), v1(b.x, b.y), v2(c.x, c.y);
			v0.p = { 1.0, 0.0 };
			v1.p = { 0.0, 1.0 };
			v2.p = { 0.0, 0.0 };
			scanlines<Shader, manager_type> draw(shader);
			manager.object_data().next() = target;
			manager.template render_triangle<2>(clip, draw.callback(), v0, v1, v2);
			manager.wait("RS780 triangle");
			return draw.valid();
		};
		return target.parallel ? submit(*this) : submit(m_ordered);
	}

private:
	template <typename Shader, typename Manager>
	class scanlines
	{
	public:
		using render_delegate = typename Manager::render_delegate;
		using extent_t = typename Manager::extent_t;

		explicit scanlines(const Shader &shader) : m_shader(shader) { }

		render_delegate callback() { return render_delegate(&scanlines::draw, this); }
		bool valid() const { return m_valid.load(std::memory_order_relaxed); }

	private:
		void draw(s32 y, const extent_t &extent, const rs780_surface &target, int threadid)
		{
			if (valid() && extent.startx < extent.stopx && !m_shader(y, extent, target))
				m_valid.store(false, std::memory_order_relaxed);
		}

		Shader m_shader;
		std::atomic<bool> m_valid{ true };
	};

	poly_manager<double, rs780_surface, 2, POLY_FLAG_NO_WORK_QUEUE> m_ordered;
	rs780_device &m_gpu;
};

// Both the normal draw and the optional read-ahead use the same VS.
// Live translations are local to one draw. Check host addresses, since
// two GPU pages may alias the same RAM. The worker sees only job pages.
class rs780_device::vertex_reader
{
public:
	const u32 *state;
	std::array<u32, 3> vm;
	const bool aligned;

	explicit vertex_reader(renderer::vertex_job &job)
		: state(job.state.data())
		, vm(job.vm)
		, aligned(true)
		, m_gpu(job.owner)
		, m_colour(nullptr)
		, m_depth(nullptr)
		, m_reusable(false)
		, m_job(&job)
	{
	}

	explicit vertex_reader(rs780_device &gpu, const surface_range *colour = nullptr, const surface_range *depth = nullptr)
		: state(gpu.m_cp_state.get())
		, vm{ gpu.m_gfx_regs[0x1410 / 4], gpu.m_gfx_regs[0x1594 / 4], gpu.m_gfx_regs[0x15b4 / 4] }
		, aligned(!((gpu.m_ram_base | gpu.m_extram.bytes()) & 0xfff))
		, m_gpu(gpu)
		, m_colour(colour)
		, m_depth(depth)
		, m_reusable(aligned && colour && colour->data && (!depth || depth->data))
	{
	}

	bool reusable() const { return m_reusable; }

	const u32 *read(u64 address)
	{
		if (address & 3)
			return nullptr;
		if (m_job)
			return m_job->read(address);
		if (!m_reusable)
			return m_gpu.igp_vm(address, false);

		const u64 page = address >> 12;
		const u32 word = (address & 0xfff) >> 2;
		entry &slot = m_pages[page % std::size(m_pages)];
		if (slot.number == page)
			return slot.start + word;

		// A page-table fetch can itself depend on a preceding primitive.
		// Resolve the physical address before reading either PTE word.
		const auto &regs = m_gpu.m_gfx_regs;
		const u32 first = regs[0x1594 / 4];
		if ((regs[0x1410 / 4] & 1) && page >= first && page <= regs[0x15b4 / 4])
		{
			const u64 table = (u64(regs[0x1574 / 4]) << 12) + (page - first) * 8;
			if (writable(m_gpu.igp_physical(table, false), 8))
			{
				m_gpu.m_renderer->wait("RS780 vertex page table");
				m_reusable = false;
				return m_gpu.igp_vm(address, false);
			}
		}

		const u32 *pte = nullptr;
		const u32 *const value = m_gpu.igp_vm(address, false, &pte);
		if (!value)
			return nullptr;

		// All aperture, shared RAM and SidePort boundaries are page
		// aligned here. A page table entry fits in one such page too.
		const u32 *const start = value - word;
		if (writable(start, 4096) || (pte && writable(pte, 8)))
		{
			m_gpu.m_renderer->wait("RS780 vertex input");
			m_reusable = false;
		}
		else
			slot = { page, start };
		return value;
	}

private:
	bool writable(const u32 *ptr, u32 bytes) const
	{
		auto overlaps = [ptr, bytes](const surface_range &surface)
		{
			const uintptr_t start = uintptr_t(surface.data);
			return uintptr_t(ptr) < start + (surface.end - surface.first) && start < uintptr_t(ptr) + bytes;
		};
		return overlaps(*m_colour) || (m_depth && overlaps(*m_depth));
	}

	struct entry
	{
		u64 number = ~u64(0);
		const u32 *start = nullptr;
	};

	rs780_device &m_gpu;
	const surface_range *const m_colour;
	const surface_range *const m_depth;
	bool m_reusable;
	renderer::vertex_job *m_job = nullptr;
	entry m_pages[16];
};

void rs780_device::renderer::prepare(u64 command, const u32 *args, u32 count)
{
	if (count < 3 || args[1] != 1 || args[0] < 128 || args[0] > 32766 || args[0] % 3 || m_count >= MAX_JOBS)
		return;
	for (unsigned i = 0; i < m_count; ++i)
		if (m_jobs[i]->command == command)
			return;
	const u32 n = args[0];
	const bool wide = n == count - 2;
	if (!wide && (n + 1) / 2 != count - 2)
		return;
	if (m_count == m_jobs.size())
		m_jobs.emplace_back(std::make_unique<vertex_job>(m_gpu));
	auto &job = *m_jobs[m_count];
	job.command = command;
	job.context(true);
	job.complete = false;
	job.indices.resize(n);
	const u32 base = m_preview[(0x28408 - 0x28000) / 4];
	for (u32 j = 0; j < n; ++j)
		job.indices[j] = base + (wide ? args[j + 2] : u32(BIT(args[2 + j / 2], (j & 1) * 16, 16)));
	const auto [low, high] = std::minmax_element(job.indices.begin(), job.indices.end());
	if (*high - *low >= 16384)
		return;
	job.first = *low;
	job.vertices.clear();
	job.vertices.resize(*high - *low + 1);

	// Pages are only a prediction. A missing code clause or a different
	// vertex stream is a cache miss, never a guest error.
	job.recent.fill(nullptr);
	job.pages.clear();
	auto capture = [this, &job](u64 address)
	{
		const u32 page = u32(address) >> 12;
		if ((address >> 32) == 0xff && BIT(job.vm[0], 0) && page >= job.vm[1] && page <= job.vm[2])
			address = u32(address);
		for (auto &p : job.pages)
			if (p.number == (address >> 12))
				return;
		if (job.pages.size() == MAX_PAGES)
			return;
		if (const u32 *const ptr = m_gpu.igp_vm(address & ~0xfffULL, false))
		{
			auto &p = job.pages.emplace_back();
			p.number = address >> 12;
			p.used = false;
			std::memcpy(p.words.data(), ptr, 4096);
		}
	};
	for (u32 reg : { 0x28858, 0x28894 })
	{
		const u64 program = u64(m_preview[(reg - 0x28000) / 4]) << 8;
		capture(program);
		capture(program + 4096);
	}
	// The fetch shader selects the resource number. It need not be
	// one of the first vertex buffer slots.
	const u64 fetch = u64(m_preview[(0x28894 - 0x28000) / 4]) << 8;
	std::bitset<256> streams;
	for (u32 pc = 0; pc < 16; ++pc)
	{
		const u32 *const lo = job.read(fetch + 8 * pc);
		const u32 *const hi = job.read(fetch + 8 * pc + 4);
		if (!lo || !hi || BIT(*hi, 23, 7) != 2)
			break;
		const u64 clause = fetch + 8ULL * *lo;
		for (u32 j = 0; j <= BIT(*hi, 10, 3); ++j)
			if (const u32 *const op = job.read(clause + 16 * j))
				streams.set(BIT(*op, 8, 8));
	}
	for (unsigned slot = 0; slot < streams.size(); ++slot)
	{
		if (!streams[slot])
			continue;
		const u32 *const res = &m_preview[(0x39180 - 0x28000) / 4 + 7 * slot];
		if (BIT(res[6], 30, 2) != 3)
			return;
		const u64 stream = (u64(res[2] & 0xff) << 32) | res[0];
		const u32 stride = BIT(res[2], 8, 11);
		const u64 end = stream + std::min<u64>(res[1], (u64(*high) + 1) * stride + 63);
		for (u64 addr = (stream + u64(*low) * stride) & ~0xfffULL; addr <= end && job.pages.size() < MAX_PAGES; addr += 4096)
			capture(addr);
	}
	// Capturing streams can reallocate the page vector. Only the worker
	// will access these buffers from submission until join().
	job.recent.fill(nullptr);
	++m_count;

	// Launch large draws as their inputs become available. Workers can
	// already be running while the CP copies the remaining streams.
	if (job.vertices.size() >= LARGE_VERTEX_RANGE)
	{
		m_pending = true;
		osd_work_item_queue(work_queue(), run_vertices, &job, WORK_ITEM_FLAG_AUTO_RELEASE);
	}
}

void *rs780_device::renderer::run_vertices(void *param, int threadid)
{
	auto &job = *static_cast<vertex_job *>(param);
	vertex_reader reader(job);
	for (u32 id : job.indices)
	{
		gpu_vertex &v = job.vertices[id - job.first];
		if (!v.has_param && (!job.owner.igp_vertex(id, v, reader) || !v.has_param))
			return nullptr;
	}
	job.complete = true;
	return nullptr;
}

void rs780_device::renderer::join()
{
	if (m_pending)
	{
		while (!osd_work_queue_wait(work_queue(), osd_ticks_per_second())) { }
		m_pending = false;
	}
	m_reading = false;
	m_full = false;
}

// Only the executing CP decides which draws exist. Re-translate and
// compare every page consumed by the worker, rejecting even physical
// aliases of the current render targets or their page-table entries.
const rs780_device::renderer::vertex_job *rs780_device::renderer::find_vertices(vertex_reader &reader)
{
	if (!reader.reusable() || m_pending || !current_command)
		return nullptr;
	for (unsigned i = 0; i < m_count; ++i)
	{
		auto &job = *m_jobs[i];
		if (job.command != current_command || !job.complete || !job.context(false))
			continue;
		for (auto &page : job.pages)
		{
			if (!page.used)
				continue;
			const u32 *const live = reader.read(page.number << 12);
			if (!live || !reader.reusable() || std::memcmp(live, page.words.data(), 4096))
				return nullptr;
		}
		return &job;
	}
	return nullptr;
}


// Read-only lookahead. Ignore commands we can't predict, including
// LOAD_* and conditional execution. Only watch SET_* and indirect draws.
// Limit both the number of packets and copied words per doorbell.
void rs780_device::renderer::preview()
{
	if (m_full || !work_queue() || !osd_work_queue_thread_count(work_queue()) || ((m_gpu.m_ram_base | m_gpu.m_extram.bytes()) & 0xfff))
		return;
	const auto &regs = m_gpu.m_gfx_regs;
	const u32 order = regs[0xc104 / 4] & 0x3f;
	if (order > 20)
		return;
	const u64 ring = u64(regs[0xc100 / 4]) << 8;
	const u32 mask = (2U << order) - 1;
	const u32 end = regs[0xc114 / 4] & mask;
	if (!m_reading)
	{
		// A status poll can wake the CP and immediately block at the
		// same command again. Keep the results until RPTR advances.
		if (m_count && m_start == (regs[0x8700 / 4] & mask))
			return;
		m_start = regs[0x8700 / 4] & mask;
		m_reading = true;
		m_count = 0;
		m_next = m_start;
		std::copy_n(m_gpu.m_cp_state.get(), CONTEXT_WORDS, m_preview.begin());
	}

	// The scan starts large jobs immediately. Queue the rest in one
	// operation, longest first, to reduce the wait at the next draw.
	// Keep m_jobs in command order for validation and result lookup.
	const unsigned first = m_count;
	scan(ring, mask, end);
	std::array<void *, MAX_JOBS> jobs;
	unsigned count = 0;
	for (unsigned i = first; i < m_count; ++i)
	{
		if (m_jobs[i]->vertices.size() < LARGE_VERTEX_RANGE)
			jobs[count++] = m_jobs[i].get();
	}
	if (count)
	{
		std::sort(jobs.begin(), jobs.begin() + count, [](const void *a, const void *b)
		{
			return static_cast<const vertex_job *>(a)->vertices.size() > static_cast<const vertex_job *>(b)->vertices.size();
		});
		m_pending = true;
		osd_work_item_queue_list(work_queue(), run_vertices, count, jobs.data(), WORK_ITEM_FLAG_AUTO_RELEASE);
	}
}

void rs780_device::renderer::scan(u64 ring, u32 mask, u32 end)
{
	// A scene can span several indirect buffers under one doorbell.
	// Bound the scan even for a malformed ring.
	u32 budget = 0x40000;
	auto word = [&](u32 n) { return m_gpu.igp_vm(ring + 4ULL * ((m_next + n) & mask), false); };
	while (m_next != end && budget && m_count < MAX_JOBS)
	{
		const u32 *const header = word(0);
		if (!header)
			break;
		const u32 length = (*header >> 30) == 2 ? 1 : BIT(*header, 16, 14) + 2;
		if (length > ((end - m_next) & mask))
			break;
		--budget;
		if (length == 4 && (*header >> 30) == 3 && BIT(*header, 8, 8) == 0x32)
		{
			const u32 *const lo = word(1), *const hi = word(2), *const size = word(3);
			if (!lo || !hi || !size)
				break;
			const u64 base = (u64(*hi & 0xff) << 32) | *lo;
			const u32 words = *size & 0xfffff;
			for (u32 offset = 0; offset < words && budget; )
			{
				const u64 addr = base + 4ULL * offset;
				const u32 *const h = m_gpu.igp_vm(addr, false);
				if (!h)
					break;
				const u32 type = *h >> 30;
				const u32 count = type == 2 ? 0 : BIT(*h, 16, 14) + 1;
				if (count >= words - offset || count >= budget)
					break;
				budget -= count + 1;
				offset += count + 1;
				const u32 op = BIT(*h, 8, 8);
				if (type == 0 && (*h & 0xffff) == 0x8044 / 4 && m_count)
				{
					m_full = true;
					return;
				}
				if (type != 3 || (op != 0x2e && (op < 0x69 || op > 0x6f)))
					continue;
				u32 args[0x4000];
				for (u32 j = 0; j < count; ++j)
				{
					const u32 *const v = m_gpu.igp_vm(addr + 4 + j * 4, false);
					if (!v)
						return;
					args[j] = *v;
				}
				if (op == 0x2e)
					prepare(addr, args, count);
				else
				{
					static constexpr u32 first[] = { 0x28000, 0x30000, 0x3e380, 0x3e200, 0x38000, 0x3c000, 0x3cff0 };
					const u64 start = (first[op - 0x69] - 0x28000) / 4 + u64(args[0]);
					if (start + count - 1 <= CONTEXT_WORDS)
						std::copy_n(args + 1, count - 1, m_preview.data() + start);
				}
			}
		}
		m_next = (m_next + length) & mask;
	}
}


rs780_device::rs780_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: device_t(mconfig, RS780, tag, owner, clock)
	, device_video_interface(mconfig, *this)
	, m_irq(*this)
	, m_extram(*this, finder_base::DUMMY_TAG)
	, m_sideport(*this, "sideport", SIDEPORT_SIZE, ENDIANNESS_LITTLE)
	, m_ram_base(0)
{
}

rs780_device::~rs780_device()
{
	m_renderer.reset();
}

void rs780_device::device_start()
{
	m_renderer = std::make_unique<renderer>(*this);
	m_gfx_regs = std::make_unique<u32[]>(GFX_WORDS);
	m_cp_state = std::make_unique<u32[]>(CONTEXT_WORDS);
	m_me_ram = std::make_unique<u32[]>(ME_WORDS);
	save_item(NAME(m_igp_bridge));
	save_item(NAME(m_igp));
	save_pointer(NAME(m_gfx_regs), GFX_WORDS);
	save_item(NAME(m_cp_init));
	save_item(NAME(m_pfp_ram));
	save_pointer(NAME(m_me_ram), ME_WORDS);
	save_pointer(NAME(m_cp_state), CONTEXT_WORDS);
	save_item(NAME(m_cp_control));
	save_item(NAME(m_cp_bitmap));
	save_item(NAME(m_ib_position));
	save_item(NAME(m_display_wait));
	save_item(NAME(m_lut));
	save_item(NAME(m_gfx_timer_base));
	save_item(NAME(m_ddc_fifo));
	save_item(NAME(m_ddc_offset));
	save_item(NAME(m_ddc_pos));
	save_item(NAME(m_ddc_selected));
	m_hblank_timer = timer_alloc(FUNC(rs780_device::hblank), this);
	screen().register_vblank_callback(vblank_state_delegate(&rs780_device::vblank, this));
	save_item(NAME(m_scanout));
	save_item(NAME(m_mc));
}

void rs780_device::device_reset()
{
	m_renderer->discard();
	std::fill_n(m_mc, std::size(m_mc), 0);
	// 780G integrated graphics bridge and the two functions behind it.
	// IDs and subsystem IDs match the devices enumerated on the F2 image.
	std::fill_n(m_igp_bridge, std::size(m_igp_bridge), 0);
	m_igp_bridge[0] = 0x96021022;
	m_igp_bridge[2] = 0x06040000;
	m_igp_bridge[3] = 0x00010000;
	for (auto &function : m_igp)
		std::fill_n(function, std::size(function), 0);
	m_igp[0][0] = 0x96101002;
	m_igp[0][2] = 0x03000000;
	m_igp[0][3] = 0x00800000;
	m_igp[0][4] = 0x00000008; // prefetchable linear frame buffer
	m_igp[0][5] = 0x00000001; // indexed I/O aperture
	m_igp[0][0x2c / 4] = 0xd0001458;
	m_igp[0][0x3c / 4] = 0x1ff;
	m_igp[1][0] = 0x960f1002; // HDMI audio, separate from SB700 Azalia
	m_igp[1][2] = 0x04030000;
	m_igp[1][0x2c / 4] = 0x960f1458;
	m_igp[1][0x3c / 4] = 0x2ff;
	std::fill_n(m_gfx_regs.get(), GFX_WORDS, 0);
	std::fill_n(m_cp_init, std::size(m_cp_init), 0);
	std::fill_n(m_pfp_ram, std::size(m_pfp_ram), 0);
	std::fill_n(m_me_ram.get(), ME_WORDS, 0);
	std::fill_n(m_cp_control, std::size(m_cp_control), 0);
	std::fill_n(m_cp_bitmap, std::size(m_cp_bitmap), 0);
	std::fill_n(m_cp_state.get(), CONTEXT_WORDS, 0);
	m_ib_position = 0;
	m_display_wait = false;
	m_gfx_regs[0x5428 / 4] = SIDEPORT_SIZE;
	for (auto &lut : m_lut)
		std::fill_n(lut, std::size(lut), 0);
	m_gfx_timer_base = 0;
	std::fill_n(m_ddc_fifo, std::size(m_ddc_fifo), 0);
	std::fill_n(m_scanout, std::size(m_scanout), 0);
	m_hblank_timer->enable(false);
	m_irq(0);
	m_ddc_pos = m_ddc_offset = 0;
	m_ddc_selected = false;
}

void rs780_device::bridge_w(u8 reg, u32 data, u32 mem_mask)
{
	switch (reg)
	{
	case 0x04: mem_mask &= 0xffff; break;
	case 0x0c: mem_mask &= 0x0000ffff; break;
	case 0x18: case 0x3c: break;
	case 0x1c: mem_mask &= 0x0000f0f0; break;
	case 0x20: case 0x24: mem_mask &= 0xfff0fff0; break;
	default:
		if (reg < 0x40)
			return;
	}
	COMBINE_DATA(&m_igp_bridge[reg / 4]);
}

bool rs780_device::memory_r(u32 address, u32 &data)
{
	u32 *value;
	if (!igp_memory(address, value))
		return false;
	data = igp_read(value);
	return true;
}

bool rs780_device::memory_w(u32 address, u32 data, u32 mem_mask)
{
	u32 *value;
	if (!igp_memory(address, value))
		return false;
	igp_write(value, data, mem_mask);
	return true;
}

bool rs780_device::io_enabled(u32 port) const
{
	return (m_igp_bridge[1] & m_igp[0][1] & 1) && (port >> 8) == io_base();
}

u32 rs780_device::io_r(u32 port)
{
	return igp_read(igp_register(port & 0xff));
}

void rs780_device::io_w(u32 port, u32 data, u32 mem_mask)
{
	igp_write(igp_register(port & 0xff), data, mem_mask);
}

bool rs780_device::secondary(u8 bus) const
{
	const u32 numbers = m_igp_bridge[0x18 / 4];
	return bus && bus == BIT(numbers, 8, 8) && bus <= BIT(numbers, 16, 8);
}

void rs780_device::config_w(u8 function, u8 reg, u32 data, u32 mem_mask)
{
	u32 &value = m_igp[function & 1][reg / 4];
	switch (reg)
	{
	case 0x04: mem_mask &= 0x000007ff; break;
	case 0x0c: mem_mask &= 0x0000ffff; break;
	case 0x10: mem_mask &= function ? 0xffffc000U : ~(SIDEPORT_SIZE - 1); break;
	case 0x14: mem_mask &= function ? 0 : 0xffffff00U; break;
	case 0x18: mem_mask &= function ? 0 : 0xffff0000U; break;
	case 0x3c: mem_mask &= 0xff; break;
	default:
		if (reg < 0x40)
			return;
	}
	COMBINE_DATA(&value);
	if (!function && reg == 4)
		update_irq();
}

// F2 programs MC 211h with the UMA base in host RAM. MC 210h first
// covers the 256 MiB UMA window, then grows by the 128 MiB SidePort.
// Model these as contiguous banks for now. Physical channel interleaving
// is not known. Never wrap an invalid offset into an unrelated bank.
u32 *rs780_device::igp_vram(u64 offset)
{
	const u64 end = (u64(m_mc[0x210] >> 16) + 1) << 16;
	const u64 start = igp_fb_base();
	if (m_mc[0x210] && (end <= start || offset >= end - start))
		return nullptr;

	const u32 host = m_mc[0x211] & 0xffff0000;
	if (host >= m_ram_base && (host - m_ram_base) < m_extram.bytes() && m_mc[0x210])
	{
		const u32 shared = m_extram.bytes() - (host - m_ram_base);
		if (offset < shared)
			return &m_extram[(host - m_ram_base + offset) / 4];
		offset -= shared;
	}
	return offset < SIDEPORT_SIZE ? &m_sideport[offset / 4] : nullptr;
}

// RS780 VM context 0. GPU physical addresses select the framebuffer
// or a 4 MiB-granularity system aperture. Map installed RAM only, never
// recurse into PCI MMIO from an address supplied by a command packet.
u32 *rs780_device::igp_physical(u64 address, bool system)
{
	if (address & 3)
		return nullptr;
	if (!system)
	{
		const u32 bottom = m_gfx_regs[0x2188 / 4];
		const u32 top = m_gfx_regs[0x2184 / 4];
		if ((address >> 22) < bottom || (address >> 22) > top)
			return address >= igp_fb_base() ? igp_vram(address - igp_fb_base()) : nullptr;
		address = (u64(m_gfx_regs[0x218c / 4]) << 22) + address - (u64(bottom) << 22);
	}
	if (!(m_igp[0][1] & 4) || address < m_ram_base || address - m_ram_base >= m_extram.bytes())
		return nullptr;
	return &m_extram[(address - m_ram_base) / 4];
}

u32 *rs780_device::igp_vm(u64 address, bool write, const u32 **pte)
{
	const u32 control = m_gfx_regs[0x1410 / 4];
	const u32 first = m_gfx_regs[0x1594 / 4];
	const u32 last = m_gfx_regs[0x15b4 / 4];
	const u64 page = address >> 12;
	if (!(control & 1) || page < first || page > last)
		return igp_physical(address, false);
	if (control & 6) // only single-level 4 KiB page tables for now
		return nullptr;

	const u64 table = (u64(m_gfx_regs[0x1574 / 4]) << 12) + (page - first) * 8;
	const u32 *const lo = igp_physical(table, false);
	const u32 *const hi = igp_physical(table + 4, false);
	if (!lo || !hi || !BIT(*lo, 0) || !BIT(*lo, write ? 6 : 5))
		return nullptr;
	if (pte)
		*pte = lo;
	const u64 physical = (u64(*hi & 0xff) << 32) | (*lo & 0xfffff000U) | (address & 0xfff);
	return igp_physical(physical, BIT(*lo, 1));
}

// RS780 displayable 32/64/128-bit elements, one pipe and four banks.
// A wide microtile uses several 256-byte groups in the same bank.
// Depth uses the non-displayable Morton order.
u64 rs780_device::igp_element(u32 x, u32 y, u32 pitch, u32 mode, bool depth, u32 words) const
{
	const u32 bytes = words * 4;
	if (mode <= 1)
		return (u64(y) * pitch + x) * bytes;
	const u32 in_tile = depth
		? bitswap<6>((y << 3) | (x & 7), 5, 2, 4, 1, 3, 0)
		: words == 4 ? (y & 1) | ((x & 7) << 1) | ((y & 6) << 3)
		: words == 2 ? (x & 1) | ((y & 1) << 1) | ((x & 6) << 1) | ((y & 6) << 3)
		: (x & 3) | ((y & 1) << 2) | ((x & 4) << 1) | ((y & 6) << 3);
	if (mode == 2)
		return ((u64(y / 8) * (pitch / 8) + x / 8) * 64 + in_tile) * bytes;

	const u64 macro = u64(y / 8) * (pitch / 32) + x / 32;
	u32 bank = BIT(x, 3, 2) ^ bitswap<2>(y, 3, 4);
	if (mode == 8)
	{
		const u32 cfg = m_gfx_regs[0x98f0 / 4];
		u32 period = std::min(std::max(32U, (64U << BIT(cfg, 11, 2)) / words), (128U << BIT(cfg, 8, 3)) / words);
		while (period >= pitch * 2 && period > 32)
			period /= 2;
		const u32 group = (x / period) & 3;
		bank ^= group ^ (group >> 1);
	}
	const u32 offset = in_tile * bytes;
	return macro * (1024 * words) + ((offset & ~255U) << 2) + bank * 256 + (offset & 255);
}

// A macro-tiled surface base contains a bank XOR, not a byte offset.
// The upload, sampling, render and depth paths must use the same mapping.
u64 rs780_device::igp_surface_address(u64 base, u64 offset, u32 mode)
{
	const u64 swizzle = mode >= 4 ? base & 0x300 : 0;
	return (base - swizzle) + (offset ^ swizzle);
}

// HOSTDATA_BLT and NEXTCHAR accept packed masks or colour data. The
// register setup, including the destination clip, survives NEXTCHAR.
bool rs780_device::igp_bitmap(u32 op, const u32 *args, u32 count)
{
	if (op == 0x1e)
	{
		if (count != 2)
			return false;
		m_cp_bitmap[3] = args[0];
		m_cp_bitmap[4] = args[1];
		return true;
	}
	if (op == 0x94)
	{
		const bool scissor = BIT(args[0], 3);
		const u32 ctrl = args[0] & 0x0fff3ff7;
		const u32 fg = scissor ? 3 : 1;
		if (count < fg + 5 || (ctrl != 0x03cc16f0 && ctrl != 0x03cc06f0 && ctrl != 0x04cc36f0))
			return false;
		m_cp_bitmap[0] = args[0];
		m_cp_bitmap[1] = args[fg]; // foreground
		m_cp_bitmap[2] = args[fg + 1]; // background
		m_cp_bitmap[3] = scissor ? args[1] : 0;
		m_cp_bitmap[4] = scissor ? args[2] : 0x7fff7fff;
		args += fg + 2;
		count -= fg + 2;
	}
	if (!m_cp_bitmap[0] || count < 2)
		return false;

	const u32 size = m_gfx_regs[0x8560 / 4];
	const u64 base = u64(m_gfx_regs[0x8564 / 4]) << 8;
	const u32 mode = BIT(m_gfx_regs[0x8568 / 4], 4, 4);
	const int pitch = (BIT(size, 0, 10) + 1) * 8;
	const int rows = ((BIT(size, 10, 20) + 1) * 64) / pitch;
	if ((mode > 2 && mode != 4 && mode != 8) || (mode >= 4 && pitch % 32))
		return false;
	const int left = std::max<int>(0, s16(m_cp_bitmap[3]));
	const int top = std::max<int>(0, s16(m_cp_bitmap[3] >> 16));
	const int right = std::min<int>(pitch, s16(m_cp_bitmap[4]));
	const int bottom = std::min<int>(rows, s16(m_cp_bitmap[4] >> 16));
	while (count)
	{
		const u32 header = op == 0x94 ? 3 : 2;
		if (count < header)
			return false;
		const int x0 = s16(args[0]), y0 = s16(args[0] >> 16);
		const int width = u16(args[1]), height = u16(args[1] >> 16);
		const u32 words = header == 3 ? args[2] : count - header;
		const bool color = BIT(m_cp_bitmap[0], 12, 2) == 3;
		const u64 pixels = u64(width) * height;
		if (words > count - header || (color ? pixels : (pixels + 31) / 32) != words)
			return false;
		for (int y = std::max(top, y0); y < std::min(bottom, y0 + height); ++y)
		{
			for (int x = std::max(left, x0); x < std::min(right, x0 + width); ++x)
			{
				const u32 n = (y - y0) * width + (x - x0);
				u32 pixel;
				if (color)
					pixel = args[header + n];
				else
				{
					// MSB-first reverses bits within a byte on the LE host port.
					const u32 bit = (n & 31) ^ (BIT(m_cp_bitmap[0], 14) ? 0 : 7);
					const bool set = BIT(args[header + n / 32], bit);
					if (!set && BIT(m_cp_bitmap[0], 12))
						continue;
					pixel = m_cp_bitmap[set ? 1 : 2];
				}
				u32 *const dst = igp_vm(base + igp_element(x, y, pitch, mode), true);
				if (!dst)
					return false;
				*dst = pixel;
			}
		}
		args += header + words;
		count -= header + words;
	}
	return true;
}

// BITBLT_MULTI, forward SRCCOPY. The source pitch is independent of
// the destination. Overlapping copies use the programmed traversal order.
bool rs780_device::igp_copy(const u32 *args, u32 count)
{
	if (count < 4 || (count - 1) % 3 || (args[0] & 0x0fff3fff) != 0x02cc36f0)
		return false;
	const u32 src_desc = m_gfx_regs[0x8558 / 4];
	const u64 src = u64(m_gfx_regs[0x855c / 4]) << 8;
	const u32 size = m_gfx_regs[0x8560 / 4];
	const u64 dst = u64(m_gfx_regs[0x8564 / 4]) << 8;
	const u32 mode = BIT(m_gfx_regs[0x8568 / 4], 4, 4);
	const int pitch = (BIT(size, 0, 10) + 1) * 8;
	const int rows = ((BIT(size, 10, 20) + 1) * 64) / pitch;
	const int src_pitch = (BIT(src_desc, 8, 10) + 1) * 8;
	const u32 src_mode = BIT(src_desc, 3, 4);
	if ((src_desc & 7) != 1 || (src_mode > 2 && src_mode != 4 && src_mode != 8)
		|| (src_mode >= 4 && src_pitch % 32)
		|| (mode > 2 && mode != 4 && mode != 8) || (mode >= 4 && pitch % 32))
		return false;
	for (u32 i = 1; i < count; i += 3)
	{
		const int sx = s16(args[i] >> 16), sy = s16(args[i]);
		const int dx = s16(args[i + 1] >> 16), dy = s16(args[i + 1]);
		const int w = u16(args[i + 2] >> 16), h = u16(args[i + 2]);
		// Copies may cover a padded allocation (e.g. 512 rows for a
		// 480-line plane). Clip both coordinates at the same displacement.
		const int x0 = std::max({ 0, -sx, -dx }), y0 = std::max({ 0, -sy, -dy });
		const int x1 = std::min({ w, src_pitch - sx, pitch - dx });
		const int y1 = std::min(h, rows - dy);
		for (int y = y0; y < y1; ++y)
		{
			for (int x = x0; x < x1; ++x)
			{
				const u32 *const from = igp_vm(src + igp_element(sx + x, sy + y, src_pitch, src_mode), false);
				u32 *const to = igp_vm(dst + igp_element(dx + x, dy + y, pitch, mode), true);
				if (!from || !to)
					return false;
				*to = *from;
			}
		}
	}
	return true;
}

// PACKET3 PAINT_MULTI, 32-bit pattern operations with optional scissors.
// The pitch and slice fields are in groups of eight pixels and 8x8 tiles.
// The display controller and CPU aperture see the same backing store.
bool rs780_device::igp_paint(const u32 *args, u32 count)
{
	const bool scissor = BIT(args[0], 3);
	const bool solid = (args[0] & 0x80000ff7) == 0x000006d0;
	const bool mono = (args[0] & 0x00000ff7) == 0x000006f0;
	const u32 rop = BIT(args[0], 16, 8);
	const bool pattern = (args[0] & 0x80000ff7) == 0x80000600;
	const u32 brush = scissor ? 3 : 1;
	const u32 start = brush + (pattern ? 5 : solid ? 1 : 0);
	// ROP3 indexes a truth table by (pattern, source, destination).
	// A paint has no source, and brush type 15 has no pattern.
	if (((rop ^ (rop >> 2)) & 0x33) || (!solid && !pattern && !(mono && (rop & 15) == (rop >> 4)))
		|| count < start + 2 || ((count - start) & 1))
		return false;
	const u32 color = solid ? args[start - 1] : 0;
	const u32 p0d0 = -u32(BIT(rop, 0)), p0d1 = -u32(BIT(rop, 1));
	const u32 p1d0 = -u32(BIT(rop, 4)), p1d1 = -u32(BIT(rop, 5));
	const u32 size = m_gfx_regs[0x8560 / 4];
	const u64 base = u64(m_gfx_regs[0x8564 / 4]) << 8;
	// The 2D surface descriptor carries ARRAY_MODE in bits 7:4.
	const u32 mode = BIT(m_gfx_regs[0x8568 / 4], 4, 4);
	if ((mode > 2 && mode != 4 && mode != 8) || base < igp_fb_base())
		return false;
	const u64 offset = base - igp_fb_base();
	const int pitch = (BIT(size, 0, 10) + 1) * 8;
	const int height = ((BIT(size, 10, 20) + 1) * 64) / pitch;
	const int left = scissor ? std::max<int>(0, s16(args[1])) : 0;
	const int top = scissor ? std::max<int>(0, s16(args[1] >> 16)) : 0;
	const int right = scissor ? std::min<int>(pitch, s16(args[2])) : pitch;
	const int bottom = scissor ? std::min<int>(height, s16(args[2] >> 16)) : height;
	if (!height || (mode >= 4 && pitch % 32) || (mode >= 2 && height % 8)
		|| !igp_vram(offset) || !igp_vram(offset + u64(pitch) * height * 4 - 4))
		return false;

	for (u32 i = start; i < count; i += 2)
	{
		const int x0 = s16(args[i] >> 16);
		const int y0 = s16(args[i]);
		const int x1 = std::min<int>(right, x0 + u16(args[i + 1] >> 16));
		const int y1 = std::min<int>(bottom, y0 + u16(args[i + 1]));
		for (int y = std::max(y0, top); y < y1; ++y)
		{
			for (int x = std::max(x0, left); x < x1; ++x)
			{
				u32 *const pixel = igp_vram(offset + igp_element(x, y, pitch, mode));
				if (!pixel)
					return false;
				u32 pen = color;
				if (pattern)
				{
					const u32 row = (y + BIT(args[brush + 4], 8, 3)) & 7;
					const u32 col = (x + BIT(args[brush + 4], 0, 3)) & 7;
					const u32 bit = 8 * (row & 3) + (col ^ (BIT(args[0], 14) ? 0 : 7));
					pen = args[brush + BIT(args[brush + 2 + row / 4], bit)];
				}
				const u32 prev = *pixel;
				*pixel = (~pen & ((~prev & p0d0) | (prev & p0d1))) | (pen & ((~prev & p1d0) | (prev & p1d1)));
			}
		}
	}
	return true;
}

// The vertex fetch shader binds semantic IDs to VS registers. Buffer IDs
// are relative to the 160 pixel resources in the SQ resource table.
bool rs780_device::igp_fetch_vertex(u32 id, gpu_vector *gpr, vertex_reader &reader)
{
	auto ctx = [&reader](u32 reg) { return reader.state[(reg - 0x28000) / 4]; };
	const u64 program = u64(ctx(0x28894)) << 8;
	for (u32 pc = 0; pc < 16; ++pc)
	{
		const u32 *const lo = reader.read(program + 8 * pc);
		const u32 *const hi = reader.read(program + 8 * pc + 4);
		if (!lo || !hi)
			return false;
		if (BIT(*hi, 23, 7) == 0x14) // RETURN
			return true;
		if (BIT(*hi, 23, 7) != 2 || BIT(*hi, 8, 2))
			return false;
		const u64 clause = program + 8ULL * *lo;
		for (u32 n = 0; n <= BIT(*hi, 10, 3); ++n)
		{
			const u32 *const a = reader.read(clause + n * 16);
			const u32 *const b = reader.read(clause + n * 16 + 4);
			const u32 *const c = reader.read(clause + n * 16 + 8);
			if (!a || !b || !c || BIT(*a, 0, 7) != 1 || BIT(*a, 16, 10) || BIT(*c, 16, 2) || BIT(*b, 21))
				return false;
			u32 slot = 0;
			while (slot < 32 && (BIT(ctx(0x288e0), slot) || BIT(ctx(0x28380 + 4 * slot), 0, 8) != (*b & 0xff)))
				++slot;
			if (slot == 32)
				continue;
			const u32 *const res = reader.state + (0x38000 - 0x28000) / 4 + 7 * (160 + BIT(*a, 8, 8));
			const u64 offset = u64(id) * BIT(res[2], 8, 11) + BIT(*c, 0, 16);
			const u64 base = (u64(res[2] & 0xff) << 32) | res[0];
			const u32 fmt = BIT(*b, 22, 6);
			const u32 words = fmt == 0x23 ? 4 : fmt == 0x30 ? 3 : fmt == 0x1e ? 2 : fmt == 0x1a ? 1 : 0;
			const u32 numeric = BIT(*b, 28, 2);
			if (fmt == 0x1a && ((numeric != 0 && numeric != 2) || BIT(*b, 30)))
				return false;
			if (BIT(res[6], 30, 2) != 3 || !words || offset + words * 4 > u64(res[1]) + 1 || ((base + offset) & 3))
				return false;
			gpu_vector input{};
			for (u32 i = 0; i < words; ++i)
			{
				// The XP driver relocates pre-biased vertex streams with
				// a sign-extended high byte. Resolve those references in
				// the active 32-bit VM aperture only. Keep the full
				// physical address elsewhere. Provisional on RS780.
				u64 addr = base + offset + i * 4;
				const u32 page = u32(addr) >> 12;
				if ((addr >> 32) == 0xff && BIT(reader.vm[0], 0)
					&& page >= reader.vm[1] && page <= reader.vm[2])
					addr = u32(addr);
				const u32 *const word = reader.read(addr);
				if (!word)
					return false;
				if (fmt == 0x1a)
				{
					for (u32 j = 0; j < 4; ++j)
						input[j] = float(BIT(*word, 8 * j, 8)) / (numeric == 2 ? 1.0f : 255.0f);
				}
				else
					input[i] = std::bit_cast<float>(*word);
			}
			for (u32 j = 0; j < 4; ++j)
			{
				const u32 sel = BIT(*b, 9 + j * 3, 3);
				if (sel == 6)
					return false;
				if (sel != 7)
					gpr[slot + 1][j] = sel < 4 ? input[sel] : float(sel - 4);
			}
		}
	}
	return false;
}

// Execute the supported R600 control flow and ALU groups. Unsupported
// operations leave the PM4 draw pending.
bool rs780_device::igp_vertex(u32 id, gpu_vertex &v, vertex_reader &reader)
{
	const u64 program = u64(reader.state[(0x28858 - 0x28000) / 4]) << 8;
	// A vertex shader reads its first instruction at the program base.
	// Reuse that translation up to the end of the current 4 KiB page.
	// All aperture boundaries are page aligned. Check the host RAM span
	// as well, and keep the pointer local to this vertex invocation.
	const u32 *const code = reader.read(program);
	if (!code)
		return false;
	const u32 page_words = !reader.aligned ? 0 : (0x1000 - (program & 0xfff)) / 4;
	auto fetch = [&reader, program, code, page_words](u32 n, u32 &result)
	{
		if (n < page_words)
		{
			result = code[n];
			return true;
		}
		const u32 *const p = reader.read(program + 4ULL * n);
		if (p)
			result = *p;
		return p != nullptr;
	};
	auto fp = [](u32 bits) { return std::bit_cast<float>(bits); };
	gpu_vector gpr[128]{};
	gpu_vector pv{};
	float ps = 0;
	int ar = 0;
	// Each invocation follows one vertex. The execution mask therefore
	// has a single bit, including at a nested conditional's join point.
	bool active = true;
	bool stack[16];
	u32 depth = 0;
	bool position = false;
	auto source = [&](u32 src, u32 chan) -> float
	{
		if (src < 128)
			return gpr[src][chan];
		if (src == 248 || src == 249)
			return float(src - 248);
		if (src == 252)
			return 0.5f;
		if (src == 254)
			return pv[chan];
		if (src == 255)
			return ps;
		if (src >= 256)
			return fp(reader.state[(0x31000 - 0x28000) / 4 + 4 * (src - 256) + chan]);
		return std::numeric_limits<float>::quiet_NaN();
	};
	for (u32 pc = 0; pc < 64; ++pc)
	{
		u32 lo, hi;
		if (!fetch(2 * pc, lo) || !fetch(2 * pc + 1, hi))
			return false;
		const u32 cf = BIT(hi, 23, 7), clause = BIT(hi, 26, 4);
		if (cf == 0x0a || cf == 0x0d) // JUMP / ELSE
		{
			const u32 cond = BIT(hi, 8, 2);
			if (lo <= pc || lo >= 64)
				return false;
			if (cond)
			{
				// CF_COND_BOOL and CF_COND_NOT_BOOL select one of the
				// 32 SQ_BOOL_CONST_VS bits. JUMP skips the block when
				// no active lane satisfies the test. Keep the execution
				// mask intact across this uniform branch.
				if (cf != 0x0a || cond == 1 || BIT(hi, 0, 3) || !active)
					return false;
				const u32 vs_bool = reader.state[(0x3e384 - 0x28000) / 4];
				const bool value = BIT(vs_bool, BIT(hi, 3, 5));
				if (value != (cond == 2))
					pc = lo - 1;
				continue;
			}
			if (cf == 0x0d)
			{
				if (!depth)
					return false;
				active = stack[depth - 1] && !active;
			}
			if (!active)
			{
				const u32 pop = BIT(hi, 0, 3);
				if (pop > depth)
					return false;
				if (pop)
				{
					depth -= pop;
					active = stack[depth];
				}
				pc = lo - 1;
			}
			continue;
		}
		if (!active)
			return false;
		if (clause == 8 || clause == 9 || clause == 10)
		{
			if (clause == 9) // ALU_PUSH_BEFORE
			{
				if (depth == std::size(stack))
					return false;
				stack[depth++] = active;
			}
			bool next_active = active;
			u32 cursor = BIT(lo, 0, 22) * 2;
			const u32 end = cursor + 2 * (1 + BIT(hi, 18, 7));
			while (cursor < end)
			{
				u32 a, b;
				if (!fetch(cursor++, a) || !fetch(cursor++, b))
					return false;
				const u32 src = BIT(a, 0, 9);
				const u32 chan = BIT(a, 10, 2);
				const u32 dst = BIT(b, 21, 7);
				const u32 lane = BIT(b, 29, 2);
				const u32 op = BIT(b, 8, 10);
				// Fetch shaders are often preceded by four MOVs setting
				// one complete input to (0, 0, 0, 1). Check the full group,
				// including LAST, write enables and destination channels.
				if (a == 248 && b == ((dst << 21) | 0x1910) && cursor + 6 <= std::min(end, page_words)
					&& code[cursor] == 248 && code[cursor + 1] == (b | (1U << 29))
					&& code[cursor + 2] == 248 && code[cursor + 3] == (b | (2U << 29))
					&& code[cursor + 4] == (249 | (1U << 31)) && code[cursor + 5] == (b | (3U << 29)))
				{
					pv = gpr[dst] = { 0, 0, 0, 1 };
					cursor += 6;
					continue;
				}
				// A group may start with MOV as well as end with it. Its OMOD,
				// clamp and previous-vector writes apply in either position.
				auto reciprocal = [](u32 code) { return code == 0x66 || code == 0x69; };
				if (op == 0x50 || op == 0x51 || reciprocal(op) || op == 1 || op == 2 || !op
					|| op == 9 || op == 0x0a || (op == 0x19 && !BIT(a, 9))
					|| (BIT(b, 13, 5) == 0x10 && src != 255))
				{
					// Read all VLIW5 slots before updating GPRs. The optional
					// fifth slot writes PS. Literal pairs follow the LAST bit.
					struct alu_slot { u32 lo, hi; u32 unit; float result; };
					alu_slot slots[5];
					u32 used = 0, literals = 0, count = 0;
					const bool dot = op == 0x50 || op == 0x51;
					// Matrix transforms often use all four vector slots for
					// DOT4 Rn.xyzw, Kc.xyzw. Check each source and destination
					// selector before taking the contiguous coefficient path.
					// Relative constants still use this vertex's live AR.x.
					float sum = 0;
					u32 evaluated = 0;
					bool complete = false;
					if (op == 0x50 && cursor + 6 <= std::min(end, page_words))
					{
						const u32 *const group = code + cursor - 2;
						const int row = int(BIT(a, 13, 8)) + (BIT(a, 22) ? ar : 0);
						const u32 first = src | (BIT(a, 13, 8) << 13) | (1U << 21) | (a & (1U << 22));
						bool matrix = src < 128 && u32(row) < 256;
						for (u32 j = 0; j < 4; ++j)
						{
							const u32 last = j == 3 ? (group[6] & 0x80000000U) : 0;
							const u32 operand = first | (j << 10) | (j << 23) | last;
							// Only the destination register and write enable vary.
							matrix &= group[2 * j] == operand
								&& (group[2 * j + 1] & ~0x0fe00010U) == ((j << 29) | 0x5000);
						}
						if (matrix)
						{
							const u32 *const coeff = &reader.state[(0x31000 - 0x28000) / 4 + 4 * row];
							for (u32 j = 0; j < 4; ++j)
							{
								const float x = gpr[src][j], y = fp(coeff[j]);
								sum += x && y ? x * y : 0.0f;
								slots[j] = { group[2 * j], group[2 * j + 1], j, 0 };
							}
							// A co-issued scalar must read the old GPR and PV
							// values. Commit the dot with the original writeback.
							cursor += 6;
							used = 15;
							count = evaluated = 4;
							complete = BIT(group[6], 31);
							if (!complete && (cursor + 2 > end || !fetch(cursor++, a) || !fetch(cursor++, b)))
								return false;
						}
					}
					while (!complete)
					{
						if (count >= 5 || BIT(a, 29, 2) || BIT(b, 28))
							return false;
						const u32 code = BIT(b, 8, 10);
						const bool mad = BIT(b, 13, 5) == 0x10;
						if (!mad && code != 0 && code != 1 && code != 2 && code != 9 && code != 0x0a && code != 0x19
								&& code != 0x50 && code != 0x51 && !reciprocal(code))
							return false;
						u32 unit = BIT(b, 29, 2);
						if ((!mad && reciprocal(code)) || BIT(used, unit))
							unit = 4;
						if (BIT(used, unit) || (dot && count < 4 && (mad || code != op)))
							return false;
						used |= 1U << unit;
						slots[count++] = { a, b, unit, 0.0f };
						if (BIT(a, 0, 9) == 253)
							literals = std::max(literals, 1U + BIT(a, 10, 2));
						if (BIT(a, 13, 9) == 253)
							literals = std::max(literals, 1U + BIT(a, 23, 2));
						if (mad && BIT(b, 0, 9) == 253)
							literals = std::max(literals, 1U + BIT(b, 10, 2));
						if (BIT(a, 31))
							break;
						if (cursor + 2 > end || !fetch(cursor++, a) || !fetch(cursor++, b))
							return false;
					}
					const u32 literal_base = cursor;
					cursor += (literals + 1) & ~1U;
					if (cursor > end || (dot && count < 4))
						return false;
					bool bad_source = false;
					auto read = [&](u32 operand, u32 mode, bool absolute)
					{
						u32 reg = BIT(operand, 0, 9);
						const u32 channel = BIT(operand, 10, 2);
						if (BIT(operand, 9))
						{
							// Relative constants indexed with AR.x.
							if (mode || reg < 256 || int(reg) + ar < 256 || int(reg) + ar >= 512)
							{
								bad_source = true;
								return 0.0f;
							}
							reg = int(reg) + ar;
						}
						u32 raw = 0;
						if ((reg >= 128 && reg < 248) || (reg > 249 && reg < 252)
								|| (reg == 253 && !fetch(literal_base + channel, raw)))
							bad_source = true;
						float val = reg == 253 ? fp(raw) : source(reg, channel);
						if (absolute)
							val = std::abs(val);
						return BIT(operand, 12) ? -val : val;
					};
					for (u32 j = evaluated; j < count; ++j)
					{
						auto &slot = slots[j];
						const u32 x0 = slot.lo, x1 = slot.hi;
						const u32 code = BIT(x1, 8, 10);
						const bool mad = BIT(x1, 13, 5) == 0x10;
						const u32 mode = BIT(x0, 26, 3);
						const float x = read(x0, mode, !mad && BIT(x1, 0));
						const float y = !mad && (code == 0x19 || reciprocal(code)) ? 0.0f
							: read(x0 >> 13, mode, !mad && BIT(x1, 1));
						if (mad)
							slot.result = (x && y ? x * y : 0.0f) + read(x1, mode, false);
						else if (code == 9) // SETGT
							slot.result = x > y ? 1.0f : 0.0f;
						else if (code == 0x0a) // SETGE
							slot.result = x >= y ? 1.0f : 0.0f;
						else if (code == 0x19)
							slot.result = x;
						else if (code == 0x66) // RECIP_IEEE, scalar result forwarded through PS
							slot.result = 1.0f / x;
						else if (code == 0x69)
							slot.result = 1.0f / std::sqrt(std::abs(x));
						else if (code == 0x50 || code == 0x51)
							sum += ((code == 0x50 && (!x || !y)) ? 0.0f : x * y);
						else
							slot.result = code == 1 && (!x || !y) ? 0.0f : code ? x * y : x + y;
					}
					for (u32 j = 0; j < count; ++j)
					{
						const auto &slot = slots[j];
						const u32 instr = slot.hi;
						float value = dot && j < 4 ? sum : slot.result;
						if (BIT(instr, 13, 5) != 0x10)
						{
							static constexpr float scale[4] = { 1, 2, 4, 0.5f };
							value *= scale[BIT(instr, 6, 2)];
						}
						// Direct3D saturate maps NaN to zero. Apply it after
						// the reduction and scaling, before forwarding to PV/PS.
						if (BIT(instr, 31))
							value = std::isnan(value) ? 0.0f : std::clamp(value, 0.0f, 1.0f);
						if (bad_source)
							return false;
						// DOT4 forwards the scaled, clamped reduction through PV.X
						// even when the instruction disables the register write.
						if (slot.unit == 4)
							ps = value;
						else pv[slot.unit] = value;
						if (BIT(instr, 13, 5) == 0x10 || BIT(instr, 4))
							gpr[BIT(instr, 21, 7)][BIT(instr, 29, 2)] = value;
					}
				}
				else if (op == 0x6c && !src && !chan) // INT_TO_FLT, vertex index
					ps = float(id);
				else if (BIT(b, 13, 5) == 0x10 && src == 255 && BIT(a, 13, 9) == 253 && BIT(b, 0, 9) == 255)
				{
					// MULADD using the preceding scalar result and a literal.
					u32 literal;
					if (cursor + 2 > end || !fetch(cursor, literal))
						return false;
					cursor += 2;
					pv[lane] = gpr[dst][lane] = ps * fp(literal) + ps;
				}
				else if (op == 0x23 && BIT(a, 31) && BIT(b, 2) && !BIT(a, 9) && !BIT(a, 22)) // PRED_SETNE
				{
					float x = source(src, chan);
					float y = source(BIT(a, 13, 9), BIT(a, 23, 2));
					if (BIT(b, 0))
						x = std::abs(x);
					if (BIT(b, 1))
						y = std::abs(y);
					if (BIT(a, 12))
						x = -x;
					if (BIT(a, 25))
						y = -y;
					next_active = x != y;
					pv[lane] = next_active ? 0.0f : 1.0f;
					if (BIT(b, 4)) gpr[dst][lane] = pv[lane];
				}
				else if ((op == 0x15 || op == 0x16) && src == 254 && std::isfinite(pv[chan]))
				{
					const float x = std::clamp(pv[chan], -256.0f, 255.0f);
					ar = int(op == 0x15 ? std::nearbyint(x) : std::floor(x)); // MOVA / MOVA_FLOOR
				}
				else if (BIT(b, 13, 5) == 0x10 && !BIT(a, 9) && !BIT(a, 22) && !BIT(b, 9))
				{
					// Three-source MULADD, with independent source negation.
					float x = source(src, chan);
					float y = source(BIT(a, 13, 9), BIT(a, 23, 2));
					float z = source(BIT(b, 0, 9), BIT(b, 10, 2));
					if (BIT(a, 12))
						x = -x;
					if (BIT(a, 25))
						y = -y;
					if (BIT(b, 12))
						z = -z;
					gpr[dst][lane] = x * y + z;
					if (!std::isfinite(gpr[dst][lane]))
						return false;
				}
				else if (op == 0x19 && src >= 256 && BIT(a, 9) && BIT(b, 4)) // relative MOV from VS constants
				{
					const int n = int(src) - 256 + ar;
					if (n < 0 || n >= 256)
						return false;
					gpr[dst][lane] = fp(reader.state[(0x31000 - 0x28000) / 4 + 4 * n + chan]);
				}
				else
					return false;
			}
			active = next_active;
			if (clause == 10) // ALU_POP_AFTER
			{
				if (!depth)
					return false;
				active = stack[--depth];
			}
		}
		else if (BIT(hi, 23, 7) == 0x13) // CALL_FS
		{
			if (!igp_fetch_vertex(id, gpr, reader))
				return false;
		}
		else if (BIT(hi, 23, 7) == 0x27 || BIT(hi, 23, 7) == 0x28) // EXPORT, EXPORT_DONE
		{
			const gpu_vector &out = gpr[BIT(lo, 15, 7)];
			gpu_vector result{};
			for (u32 j = 0; j < 4; ++j)
			{
				const u32 sel = BIT(hi, j * 3, 3);
				if (sel == 6)
					return false;
				result[j] = sel < 4 ? out[sel] : float(sel == 5);
			}
			const u32 slot = BIT(lo, 0, 13);
			if (BIT(lo, 13, 2) == 1 && slot == 60)
			{
				v.pos = result;
				position = true;
			}
			else if (BIT(lo, 13, 2) == 2)
			{
				if (!slot && BIT(hi, 0, 12) != 0xfff)
				{
					v.param = result;
					v.has_param = true;
				}
				else if (slot == 1)
					v.uv = result;
				else if (slot == 2)
					v.uv2 = result;
			}
			else
				return false;
			if (BIT(hi, 21))
				return position;
		}
		else
			return false;
	}
	return false;
}

// A constant-colour pixel shader may be bound for depth-only draws.
// Decode the four constant moves even if the colour mask is zero.
// R6xx DB surfaces store depth in non-displayable micro tiles.
bool rs780_device::igp_constant_quad(const gpu_vertex *v, const u32 *cf, u64 ps)
{
	auto ctx = [this](u32 reg) { return m_cp_state[(reg - 0x28000) / 4]; };
	if (BIT(cf[1], 18, 7) != 3 || cf[2] || BIT(cf[3], 23, 7) != 0x28
		|| !BIT(cf[3], 21) || BIT(cf[3], 0, 12) != 0x688)
		return false;
	const u64 alu = ps + 8ULL * BIT(cf[0], 0, 22);
	gpu_vector rgba{};
	u32 written = 0;
	for (u32 i = 0; i < 4; ++i)
	{
		const u32 *const a = igp_vm(alu + i * 8, false);
		const u32 *const b = igp_vm(alu + i * 8 + 4, false);
		if (!a || !b || BIT(*a, 0, 9) < 256 || BIT(*a, 9) || BIT(*a, 12)
			|| BIT(*b, 8, 10) != 0x19 || !BIT(*b, 4) || BIT(*b, 21, 7))
			return false;
		const u32 k = (BIT(*a, 0, 9) - 256) * 4 + BIT(*a, 10, 2);
		const u32 lane = BIT(*b, 29, 2);
		rgba[lane] = std::bit_cast<float>(m_cp_state[(0x30000 - 0x28000) / 4 + k]);
		written |= 1U << lane;
	}
	if (written != 15)
		return false;
	const u32 control = ctx(0x28800);
	const bool depth = BIT(control, 1);
	const u32 mask = ctx(0x28238);
	const u32 zformat = BIT(ctx(0x28010), 0, 3);
	const bool z16 = depth && zformat == 1;
	const bool z24 = depth && (zformat == 2 || zformat == 3);
	const bool stencil = z24 && zformat == 3 && BIT(control, 0);
	if (((control & 1) && !z16 && !z24) || (depth && (BIT(control, 4, 3) != 7 || !BIT(control, 2)))
		|| (mask && depth) || (mask != 0 && mask != 15) || (!mask && !depth))
		return false; // single output, always-pass Z for now
	const u32 info = ctx(depth ? 0x28010 : 0x280a0);
	const u32 mode = BIT(info, depth ? 15 : 8, 4);
	const u32 size = ctx(depth ? 0x28000 : 0x28060);
	const int pitch = (1 + BIT(size, 0, 10)) * 8;
	const int rows = (1 + BIT(size, 10, 20)) * 64 / pitch;
	const u64 base = u64(ctx(depth ? 0x2800c : 0x28040)) << 8;
	if ((mode > 2 && mode != 4 && mode != 8) || (mode >= 4 && pitch % 32))
		return false;
	u32 value;
	u32 write_mask = 0xffffffff;
	if (depth)
	{
		if ((!z16 && !z24 && zformat != 6) || (mode != 2 && mode != 4) || ctx(0x28004))
			return false;
		for (u32 i = 0; i < 4; ++i)
			if (!std::isfinite(v[i].pos[2]) || v[i].pos[2] != v[0].pos[2])
				return false;
		// D16 has no stencil plane. Materialize the samples directly
		// rather than retaining compressed HTILE clear metadata.
		if (z16)
			value = u32(std::clamp(v[0].pos[2], 0.0f, 1.0f) * 65535.0f + 0.5f);
		else if (z24)
		{
			// DEPTH_8_24 stores UNORM depth below the stencil byte.
			// Keep the full 24-bit precision when rounding at Z = 1.
			value = u32(std::clamp(double(v[0].pos[2]), 0.0, 1.0) * 16777215.0 + 0.5);
			write_mask = 0x00ffffff;
			if (stencil)
			{
				// Single-sided, always-pass clears with KEEP/ZERO/REPLACE.
				const u32 op = BIT(control, 14, 3);
				if (BIT(control, 7) || BIT(control, 8, 3) != 7 || op > 2)
					return false;
				const u32 refmask = ctx(0x28430);
				if (op)
					write_mask |= BIT(refmask, 16, 8) << 24;
				if (op == 2)
					value |= refmask << 24;
			}
		}
		else
			value = std::bit_cast<u32>(v[0].pos[2]);
	}
	else if (BIT(info, 2, 6) == 0x0e && !BIT(info, 16, 2) && BIT(ctx(0x28808), 16, 8) == 0xcc)
		value = std::bit_cast<u32>(rgba[0]); // COLOR_32_FLOAT
	else
	{
		if (BIT(info, 2, 6) != 0x1a || BIT(info, 16, 2) != 1 || BIT(ctx(0x28808), 16, 8) != 0xcc)
			return false;
		value = 0;
		static constexpr u32 shift[] = { 16, 8, 0, 24 };
		for (u32 i = 0; i < 4; ++i)
		{
			if (!std::isfinite(rgba[i]))
				return false;
			value |= u32(std::clamp(rgba[i], 0.0f, 1.0f) * 255.0f + 0.5f) << shift[i];
		}
	}
	const int left = std::max({ 0, int(s16(ctx(0x28030))), int(std::ceil(v[0].pos[0] - 0.5f)) });
	const int top = std::max({ 0, int(s16(ctx(0x28030) >> 16)), int(std::ceil(v[0].pos[1] - 0.5f)) });
	const int right = std::min({ pitch, int(u16(ctx(0x28034))), int(std::ceil(v[1].pos[0] - 0.5f)) });
	const int bottom = std::min({ rows, int(u16(ctx(0x28034) >> 16)), int(std::ceil(v[3].pos[1] - 0.5f)) });
	// A uniform clear does not depend on the ordering of pixels within
	// a tile. Complete tile rows cover consecutive storage, even with
	// bank swizzling. Divide that storage into disjoint scanline jobs.
	// In macro-tiled D16, adjacent groups of 32 x 8 share one set of
	// banks. Require an integral number of pairs per row.
	const int tile_width = mode == 2 ? 8 : z16 ? 64 : 32;
	const bool whole = mode <= 1 || (!((top | bottom) & 7) && !((left | right | pitch) & (tile_width - 1)));
	surface_range output(base, pitch, rows, mode);
	if (z16)
		output.end = output.first + (output.end - output.first) / 2;
	const bool parallel = (!z16 || whole) && m_renderer->map(output) && (!z16 || output.data);
	return m_renderer->tile(left, right, top, bottom, { base, pitch, mode, parallel },
		[&](int y, const auto &span, const rs780_surface &surface) -> bool
	{
		if (whole && output.data)
		{
			const int width = right - left;
			const u64 start = mode <= 1 ? u64(y) * pitch + left
				: u64(y & ~7) * pitch + 8 * left + (y & 7) * width;
			if (z16)
			{
				std::fill_n(output.data + start / 2, width / 2, value | (value << 16));
				return true;
			}
			u32 *const line = output.data + start;
			if (write_mask == 0xffffffffU)
				std::fill_n(line, width, value);
			else
				for (int i = 0; i < width; ++i)
					line[i] = (line[i] & ~write_mask) | (value & write_mask);
			return true;
		}

		for (int x = span.startx; x < span.stopx; ++x)
		{
			u64 offset = igp_element(x, y, surface.pitch, surface.mode, depth);
			if (z16)
			{
				// Two 128-byte depth micro tiles share a 256-byte bank group.
				const u32 index = bitswap<6>((y << 3) | (x & 7), 5, 2, 4, 1, 3, 0);
				if (mode == 2)
					offset /= 2;
				else
				{
					const u32 tile = (y / 8) * (pitch / 32) + x / 32;
					offset = (tile / 2) * 1024 + (offset & 0x300) + (tile & 1) * 128 + index * 2;
				}
			}
			const u64 address = igp_surface_address(surface.base, offset & ~3ULL, surface.mode);
			u32 *const pixel = output.data ? output.address(address) : igp_vm(address, true);
			if (!pixel)
				return false;
			if (z16)
			{
				const u32 shift = (offset & 2) * 8;
				*pixel = (*pixel & ~(0xffffU << shift)) | (value << shift);
			}
			else
				*pixel = (*pixel & ~write_mask) | (value & write_mask);
		}
		return true;
	});
}

// A single EXPORT_DONE from PS register zero passes the interpolated
// parameter through to the render target. Split the quad on its 0-2
// diagonal and interpolate the two triangles at pixel centres.
bool rs780_device::igp_colour_quad(const gpu_vertex *v)
{
	auto ctx = [this](u32 reg) { return m_cp_state[(reg - 0x28000) / 4]; };
	const u32 info = ctx(0x280a0);
	const u32 mode = BIT(info, 8, 4);
	const u64 base = u64(ctx(0x28040)) << 8;
	const int pitch = 8 * (1 + BIT(ctx(0x28060), 0, 10));
	const int rows = 64 * (1 + BIT(ctx(0x28060), 10, 20)) / pitch;
	const u32 mask = ctx(0x28238);
	if (!mask || (mask & ~15U) || (ctx(0x28800) & 3) || BIT(info, 2, 6) != 0x1a
		|| BIT(info, 16, 2) != 1 || BIT(ctx(0x28808), 16, 8) != 0xcc
		|| (mode > 2 && mode != 4 && mode != 8) || (mode >= 4 && pitch % 32))
		return false;
	for (u32 i = 0; i < 4; ++i)
	{
		if (!v[i].has_param || v[i].pos[3] != 1.0f)
			return false;
		for (float c : v[i].param)
			if (!std::isfinite(c) || std::abs(c) > 1.0f)
				return false;
	}
	const float dx = v[1].pos[0] - v[0].pos[0], dy = v[3].pos[1] - v[0].pos[1];
	if (dx <= 0 || dy <= 0)
		return false;
	const int left = std::max({ 0, int(s16(ctx(0x28210))), int(std::ceil(v[0].pos[0] - 0.5f)) });
	const int top = std::max({ 0, int(s16(ctx(0x28210) >> 16)), int(std::ceil(v[0].pos[1] - 0.5f)) });
	const int right = std::min({ pitch, int(u16(ctx(0x28214))), int(std::ceil(v[1].pos[0] - 0.5f)) });
	const int bottom = std::min({ rows, int(u16(ctx(0x28214) >> 16)), int(std::ceil(v[3].pos[1] - 0.5f)) });
	static constexpr u32 shift[] = { 16, 8, 0, 24 };
	u32 write_mask = 0;
	for (u32 i = 0; i < 4; ++i)
		if (BIT(mask, i))
			write_mask |= 0xffU << shift[i];
	surface_range output(base, pitch, rows, mode);
	const bool parallel = m_renderer->map(output);
	return m_renderer->tile(left, right, top, bottom, { base, pitch, mode, parallel },
		[&](int y, const auto &span, const rs780_surface &surface) -> bool
	{
		const float fy = (y + 0.5f - v[0].pos[1]) / dy;
		for (int x = span.startx; x < span.stopx; ++x)
		{
			const float fx = (x + 0.5f - v[0].pos[0]) / dx;
			const u64 address = igp_surface_address(surface.base, igp_element(x, y, surface.pitch, surface.mode), surface.mode);
			u32 *const dest = output.data ? output.address(address) : igp_vm(address, true);
			if (!dest)
				return false;
			u32 value = 0;
			for (u32 i = 0; i < 4; ++i)
			{
				const float c = (1 - std::max(fx, fy)) * v[0].param[i] + std::min(fx, fy) * v[2].param[i]
					+ std::abs(fx - fy) * v[fx > fy ? 1 : 3].param[i];
				value |= u32(std::clamp(c, 0.0f, 1.0f) * 255.0f + 0.5f) << shift[i];
			}
			*dest = (*dest & ~write_mask) | (value & write_mask);
		}
		return true;
	});
}

namespace {

// Keep the exact float result of division for every 8-bit UNORM value.
// Multiplication by a rounded reciprocal can change the final colour.
constexpr auto UNORM8 = []()
{
	std::array<float, 256> values{};
	for (u32 i = 0; i < values.size(); ++i)
		values[i] = float(i) / 255.0f;
	return values;
}();

#if defined(RS780_SSE2)
// Expand a texel in target order to four binary32 channels. The two
// terms avoid both scalar table lookups and division. Check every
// possible input against the division table at compile time.
static_assert([]()
{
	for (u32 n = 0; n < 256; ++n)
		if (float(n) * (1.0f / 256.0f) + float(n) * (1.0f / 65280.0f) != UNORM8[n])
			return false;
	return true;
}());

inline __m128 rgba_unorm(u32 value)
{
	const __m128i pairs = _mm_unpacklo_epi8(_mm_cvtsi32_si128(value), _mm_setzero_si128());
	const __m128i lanes = _mm_unpacklo_epi16(pairs, _mm_setzero_si128());
	const __m128 v = _mm_cvtepi32_ps(lanes);
	return _mm_add_ps(_mm_mul_ps(v, _mm_set1_ps(1.0f / 256.0f)), _mm_mul_ps(v, _mm_set1_ps(1.0f / 65280.0f)));
}

inline u32 rgba_pack(__m128 value)
{
	const __m128 scaled = _mm_add_ps(_mm_mul_ps(value, _mm_set1_ps(255.0f)), _mm_set1_ps(0.5f));
	const __m128i lanes = _mm_cvttps_epi32(scaled);
	const __m128i pairs = _mm_packs_epi32(lanes, lanes);
	return _mm_cvtsi128_si32(_mm_packus_epi16(pairs, pairs));
}
#endif

// Decode one texel from a BC1, BC2 or BC3 block. The returned dword is
// R,G,B,A in increasing byte order, before the resource's component selects.
u32 bc_texel(const u32 *block, u32 format, u32 x, u32 y)
{
	const u32 n = (x & 3) + 4 * (y & 3);
	const u32 *const rgb = block + (format == 0x31 ? 0 : 2);
	const u16 endpoints[2] = { u16(rgb[0]), u16(rgb[0] >> 16) };
	const u32 code = BIT(rgb[1], 2 * n, 2);
	const bool three_colour = format == 0x31 && endpoints[0] <= endpoints[1];
	if (three_colour && code == 3)
		return 0;
	auto channel = [&](u32 shift, u32 bits) -> u32
	{
		auto expand = [&](u32 i) -> u32
		{
			const u32 v = BIT(endpoints[i], shift, bits);
			return (v << (8 - bits)) | (v >> (2 * bits - 8));
		};
		if (code < 2)
			return expand(code);
		if (three_colour)
			return (expand(0) + expand(1)) / 2;
		return ((4 - code) * expand(0) + (code - 1) * expand(1)) / 3;
	};
	u32 alpha = 255;
	if (format == 0x32)
		alpha = BIT(block[n / 8], (n & 7) * 4, 4) * 17;
	else if (format == 0x33)
	{
		const u32 a = u8(block[0]), b = u8(block[0] >> 8);
		const u32 selector = BIT((u64(block[1]) << 32) | block[0], 16 + n * 3, 3);
		if (selector < 2)
			alpha = selector ? b : a;
		else if (a <= b && selector >= 6)
			alpha = selector == 7 ? 255 : 0;
		else
		{
			const u32 div = a > b ? 7 : 5;
			alpha = ((div + 1 - selector) * a + (selector - 1) * b) / div;
		}
	}
	return channel(11, 5) | (channel(5, 6) << 8) | (channel(0, 5) << 16) | (alpha << 24);
}

// Straight-line R600 pixel programs with dependent, normalized texture
// reads. Assign a new value to each result when decoding the draw. This
// both preserves parallel reads within a VLIW group and avoids copying a
// complete register file for every fragment.
struct pixel_program
{
	using vec = std::array<float, 4>;
	using refs = std::array<u16, 4>;
	enum op : u8 { SAMPLE, ADD, MUL, MUL_IEEE, RECIP_IEEE, SETGT, SETGE, MOV, MULADD, CNDE, CNDGT, CNDGE };
	struct instruction
	{
		op code;
		u16 dst, src[3];
		u8 absolute, negate;
		float scale;
		bool clamp;
	};
	std::vector<instruction> code;
	float values[2048];
	u32 value_count = 0;
	refs output{};
	struct binding { u32 resource, sampler; };
	binding textures[16];
	u32 num_textures = 0;
	bool uses_param2 = false;

	template <typename Read, typename Constant>
	bool decode(u64 base, Read read, Constant constant)
	{
		// Slots zero through two hold inline constants, followed by the
		// three interpolated parameters. Unwritten lanes default to zero.
		values[0] = 0;
		values[1] = 1;
		values[2] = 0.5f;
		u32 next = 15;
		refs gpr[128]{}, pv{};
		u16 scalar = 0;
		gpr[0] = { 3, 4, 5, 6 };
		gpr[1] = { 7, 8, 9, 10 };
		gpr[2] = { 11, 12, 13, 14 };
		for (u32 pc = 0; pc < 32; ++pc)
		{
			u32 cf[2];
			if (!read(base + 8 * pc, cf, 2))
				return false;
			const u32 lo = cf[0], hi = cf[1];
			if (BIT(hi, 23, 7) == 1) // TEX
			{
				if (BIT(hi, 8, 2) || BIT(hi, 21))
					return false;
				for (u32 i = 0; i <= BIT(hi, 10, 3); ++i)
				{
					u32 tex[3];
					if (!read(base + 8ULL * lo + 16 * i, tex, 3) || next + 4 > std::size(values))
						return false;
					const u32 id = BIT(tex[0], 8, 8);
					const u32 sampler = BIT(tex[2], 15, 5);
					u32 index = 0;
					while (index < num_textures && (textures[index].resource != id || textures[index].sampler != sampler))
						++index;
					if (index == num_textures)
					{
						if (index == std::size(textures))
							return false;
						textures[num_textures++] = { id, sampler };
					}
					if ((tex[0] & 0xff8000ff) != 0x10 || (tex[1] & 0xffe00180) != 0xf0000000
						|| BIT(tex[2], 0, 15) || BIT(tex[2], 20, 3) > 3 || BIT(tex[2], 23, 3) > 3)
						return false;
					const refs &src = gpr[BIT(tex[0], 16, 7)];
					refs &dst = gpr[BIT(tex[1], 0, 7)];
					instruction fetch{};
					fetch.code = SAMPLE;
					fetch.src[2] = index;
					fetch.dst = next;
					fetch.src[0] = src[BIT(tex[2], 20, 3)];
					fetch.src[1] = src[BIT(tex[2], 23, 3)];
					code.push_back(fetch);
					for (u32 j = 0; j < 4; ++j)
					{
						const u32 sel = BIT(tex[1], 9 + j * 3, 3);
						if (sel == 6)
							return false;
						if (sel != 7)
							dst[j] = sel < 4 ? next + sel : sel - 4;
					}
					next += 4;
				}
			}
			else if (BIT(hi, 26, 4) == 8) // ALU
			{
				const u64 start = base + 8ULL * BIT(lo, 0, 22);
				const u32 count = 1 + BIT(hi, 18, 7);
				struct writeback { u32 reg, lane, unit; u16 slot; bool write; };
				writeback pending[5];
				u32 used = 0, issued = 0;
				u32 literals = 0, dot = 0;
				u16 literal[4]{};
				for (u32 i = 0; i < count; ++i)
				{
					u32 words[2];
					if (!read(start + 8 * i, words, 2) || next + 4 > std::size(values))
						return false;
					const u32 a = words[0], b = words[1];
					const u32 op3 = BIT(b, 13, 5);
					const bool three = op3 >= 8;
					if (BIT(a, 9) || BIT(a, 22) || BIT(a, 29, 2) || BIT(b, 28)
						|| (three ? BIT(b, 9) : BIT(b, 2, 2)))
						return false;
					instruction ins{};
					const u32 opcode = three ? 0x400 + op3 : BIT(b, 8, 10);
					if (dot && issued < 4 && opcode != dot)
						return false;
					switch (opcode)
					{
					case 0: ins.code = ADD; break;
					case 1: ins.code = MUL; break;
					case 2: ins.code = MUL_IEEE; break;
					case 9: ins.code = SETGT; break;
					case 0x0a: ins.code = SETGE; break;
					case 0x19: ins.code = MOV; break;
					case 0x66: ins.code = RECIP_IEEE; break;
					case 0x50: // DOT4
					case 0x51: // DOT4_IEEE
						if (issued >= 4 || BIT(b, 29, 2) != issued)
							return false;
						if (!issued)
							dot = opcode;
						if (dot != opcode)
							return false;
						ins.code = opcode == 0x50 ? MUL : MUL_IEEE;
						break;
					case 0x410: ins.code = MULADD; break;
					case 0x418: ins.code = CNDE; break;
					case 0x419: ins.code = CNDGT; break;
					case 0x41a: ins.code = CNDGE; break;
					default: return false;
					}
					static constexpr float scale[] = { 1, 2, 4, 0.5f };
					ins.scale = three ? 1 : scale[BIT(b, 6, 2)];
					ins.clamp = BIT(b, 31);
					ins.absolute = three ? 0 : BIT(b, 0, 2);
					const u32 inputs = three ? 3 : (ins.code == MOV || ins.code == RECIP_IEEE) ? 1 : 2;
					for (u32 j = 0; j < inputs; ++j)
					{
						const u32 operand = j == 2 ? b : a >> (13 * j);
						const u32 r = BIT(operand, 0, 9), lane = BIT(operand, 10, 2);
						ins.negate |= BIT(operand, 12) << j;
						if (r < 128) ins.src[j] = gpr[r][lane];
						else if (r == 248 || r == 249) ins.src[j] = r - 248;
						else if (r == 252) ins.src[j] = 2;
						else if (r == 253)
						{
							// Literal words follow LAST and are padded to pairs.
							if (lane >= literals || !literal[lane])
								literal[lane] = next++;
							literals = std::max(literals, lane + 1);
							ins.src[j] = literal[lane];
						}
						else if (r == 254) ins.src[j] = pv[lane];
						else if (r == 255) ins.src[j] = scalar;
						else if (r >= 256)
						{
							values[next] = constant(0x30000 + 16 * (r - 256) + 4 * lane);
							ins.src[j] = next++;
						}
						else
							return false;
					}
					const u32 lane = BIT(b, 29, 2);
					const u32 unit = (ins.code == RECIP_IEEE || BIT(used, lane)) ? 4 : lane;
					if (BIT(used, unit))
						return false;
					used |= 1U << unit;
					ins.dst = next++;
					code.push_back(ins);
					pending[issued++] = { BIT(b, 21, 7), lane, unit, ins.dst, three || BIT(b, 4) };
					if (BIT(a, 31))
					{
						if (literals)
						{
							const u32 pairs = (literals + 1) / 2;
							u32 data[4];
							if (i + pairs >= count || !read(start + 8 * (i + 1), data, 2 * pairs))
								return false;
							for (u32 j = 0; j < literals; ++j)
							{
								if (literal[j])
									values[literal[j]] = std::bit_cast<float>(data[j]);
								literal[j] = 0;
							}
							i += pairs;
							literals = 0;
						}
						if (dot)
						{
							// All four vector units receive the reduction, even
							// when only PV is consumed. The scalar slot is separate.
							if (issued < 4 || next + 7 > std::size(values))
								return false;
							const std::size_t first = code.size() - issued;
							auto add = [&](u16 x, u16 y)
							{
								const u16 slot = next++;
								code.push_back({ ADD, slot, { x, y, 0 }, 0, 0, 1, false });
								return slot;
							};
							const u16 xy = add(pending[0].slot, pending[1].slot);
							const u16 zw = add(pending[2].slot, pending[3].slot);
							const u16 sum = add(xy, zw);
							for (u32 j = 0; j < 4; ++j)
							{
								const float scale = code[first + j].scale;
								const bool clamp = code[first + j].clamp;
								code[first + j].scale = 1;
								code[first + j].clamp = false;
								pending[j].slot = sum;
								if (scale != 1 || clamp)
								{
									pending[j].slot = next++;
									code.push_back({ MOV, pending[j].slot, { sum, 0, 0 }, 0, 0, scale, clamp });
								}
							}
							dot = 0;
						}
						for (u32 j = 0; j < issued; ++j)
						{
							const auto &w = pending[j];
							if (w.write)
								gpr[w.reg][w.lane] = w.slot;
							if (w.unit == 4)
								scalar = w.slot;
							else pv[w.unit] = w.slot;
						}
						issued = used = 0;
					}
				}
				if (issued)
					return false;
			}
			else if (!(lo & ~0x3f8000U) && (hi & 0x7ffff000) == 0x14200000)
			{
				// EXPORT_DONE to MRT0 can select each component separately.
				// The field map computes z/w with ALU instructions alone and
				// exports the same result to all four channels.
				const refs &src = gpr[BIT(lo, 15, 7)];
				for (u32 j = 0; j < 4; ++j)
				{
					const u32 sel = BIT(hi, j * 3, 3);
					if (sel > 5)
						return false;
					output[j] = sel < 4 ? src[sel] : sel - 4;
				}
				auto param2 = [](u16 slot) { return slot >= 11 && slot < 15; };
				uses_param2 = std::any_of(output.begin(), output.end(), param2);
				for (const auto &ins : code)
					uses_param2 |= param2(ins.src[0]) || param2(ins.src[1]) || (ins.code != SAMPLE && param2(ins.src[2]));
				value_count = next;
				return true;
			}
			else
				return false;
		}
		return false;
	}

	// Recognise a texture dot product followed by two colour products.
	// Match the decoded data flow, including modifiers and the export,
	// so edited programs still go through the general interpreter.
	bool texture_dot() const
	{
		if (code.size() != 16 || num_textures != 1 || output != refs{ 34, 35, 36, 37 })
			return false;
		auto match = [this](u32 i, op kind, u32 dst, u32 x, u32 y, u32 z = 0)
		{
			const instruction &ins = code[i];
			return ins.code == kind && ins.dst == dst && ins.src[0] == x && ins.src[1] == y && ins.src[2] == z
				&& !ins.absolute && !ins.negate && !ins.clamp && (kind == SAMPLE || ins.scale == 1.0f);
		};

		// TEX reads the first two UV components. The fourth term of
		// DOT4 multiplies a constant by zero. The reduction is pairwise.
		if (!match(0, SAMPLE, 15, 7, 8) || !match(4, MUL, 26, 25, 0)
			|| !match(5, ADD, 27, 20, 22) || !match(6, ADD, 28, 24, 26) || !match(7, ADD, 29, 27, 28))
			return false;
		for (u32 j = 0; j < 3; ++j)
			if (!match(1 + j, MUL, 20 + 2 * j, 15 + j, 19 + 2 * j))
				return false;
		for (u32 j = 0; j < 4; ++j)
			if (!match(8 + j, MUL, 30 + j, 18 - j, 29)
				|| !match(12 + j, MULADD, 34 + j, 3 + j, 15 + j, 33 - j))
				return false;
		return true;
	}

	bool shade_dot(vec &colour, const vec &texel) const
	{
		// R600 MUL returns zero for a zero operand, even for 0 * NaN.
		// Keep the order of both products and the original ADD tree.
		auto mul = [](float x, float y) { return x && y ? x * y : 0.0f; };
		const float xy = mul(texel[0], values[19]) + mul(texel[1], values[21]);
		const float zw = mul(texel[2], values[23]) + 0.0f;
		const float dot = xy + zw;
		for (u32 j = 0; j < 4; ++j)
		{
			colour[j] = mul(colour[j], texel[j]) + mul(texel[j], dot);
			if (!std::isfinite(colour[j]))
				return false;
		}
		return true;
	}


	template <typename Sample>
	bool shade(vec &colour, const vec &uv, const vec &uv2, Sample sample, float *scratch) const
	{
		std::copy(colour.begin(), colour.end(), scratch + 3);
		std::copy(uv.begin(), uv.end(), scratch + 7);
		if (uses_param2) std::copy(uv2.begin(), uv2.end(), scratch + 11);
		for (const auto &ins : code)
		{
			auto source = [&](u32 j)
			{
				const float f = scratch[ins.src[j]];
				const float x = BIT(ins.absolute, j) ? std::abs(f) : f;
				return BIT(ins.negate, j) ? -x : x;
			};
			const float x = source(0), y = source(1);
			float result;
			switch (ins.code)
			{
			case SAMPLE:
				if (!sample(ins.src[2], x, y, scratch + ins.dst))
					return false;
				continue;
			case ADD: result = x + y; break;
			case MUL: result = x && y ? x * y : 0; break;
			case MUL_IEEE: result = x * y; break;
			case RECIP_IEEE: result = 1.0f / x; break;
			case SETGT: result = x > y ? 1.0f : 0.0f; break;
			case SETGE: result = x >= y ? 1.0f : 0.0f; break;
			case MOV: result = x; break;
			case MULADD: result = (x && y ? x * y : 0) + source(2); break;
			case CNDE: result = x == 0 ? y : source(2); break;
			case CNDGT: result = x > 0 ? y : source(2); break;
			case CNDGE: result = x >= 0 ? y : source(2); break;
			default: return false;
			}
			result *= ins.scale;
			// Match vertex ALU saturation, including NaN to zero.
			if (ins.clamp)
				result = std::isnan(result) ? 0.0f : std::clamp(result, 0.0f, 1.0f);
			scratch[ins.dst] = result;
		}
		for (u32 j = 0; j < 4; ++j)
		{
			colour[j] = scratch[output[j]];
			if (!std::isfinite(colour[j]))
				return false;
		}
		return true;
	}
};

} // anonymous namespace

bool rs780_device::igp_draw_indexed(const u32 *args, u32 count)
{
	if (count < 3 || args[1] != 1 || m_cp_control[2] > 1 || m_cp_control[3] != 1
		|| m_gfx_regs[0x8958 / 4] != 4 || args[0] % 3 || !args[0])
		return false;
	const u32 n = args[0];
	const bool wide = m_cp_control[2] != 0;
	if ((wide ? n : (n / 2 + (n & 1))) != count - 2)
		return false;

	auto ctx = [this](u32 reg) { return m_cp_state[(reg - 0x28000) / 4]; };
	auto fp = [&](u32 reg) { return std::bit_cast<float>(ctx(reg)); };
	auto index = [&](u32 i) { return wide ? args[i + 2] : u32(BIT(args[2 + i / 2], (i & 1) * 16, 16)); };
	const u32 info = ctx(0x280a0);
	const u32 mode = BIT(info, 8, 4);
	const int pitch = (1 + BIT(ctx(0x28060), 0, 10)) * 8;
	const int rows = (1 + BIT(ctx(0x28060), 10, 20)) * 64 / pitch;
	const u64 dst = u64(ctx(0x28040)) << 8;
	const u32 mask = ctx(0x28238) & ctx(0x2823c) & 15;
	const u32 control = ctx(0x28808);
	if (BIT(info, 2, 6) != 0x1a || BIT(info, 16, 2) > 1 || BIT(control, 16, 8) != 0xcc
		|| (ctx(0x28800) & 1) || (mode > 2 && mode != 4 && mode != 8) || (mode >= 4 && pitch % 32))
		return false;

	const u32 db = ctx(0x28800);
	const bool depth = BIT(db, 1);
	const u32 zmode = BIT(ctx(0x28010), 15, 4);
	const u64 zbase = u64(ctx(0x2800c)) << 8;
	const u32 zfmt = BIT(ctx(0x28010), 0, 3);
	if (depth && ((zfmt != 2 && zfmt != 3) || ctx(0x28004) || ctx(0x28000) != ctx(0x28060)
			|| (zmode != 2 && zmode != 4)))
		return false;

	// SPI matches PS inputs to VS parameter exports by semantic ID.
	// In per-component mode each lane has its own ID, so a partially
	// populated vector can supply just X and Y to a texture fetch.
	const u32 vs_config = ctx(0x286c4); // SPI_VS_OUT_CONFIG
	const u32 exports = BIT(vs_config, 1, 5) + 1;
	const u32 inputs = BIT(ctx(0x286cc), 0, 6); // SPI_PS_IN_CONTROL_0
	if (inputs > 3 || (inputs && BIT(vs_config, 0) && exports > 10))
		return false;
	u32 source_slot[3][4];
	bool remap = false;
	for (u32 input = 0; input < inputs; ++input)
	{
		const u32 control = ctx(0x28644 + 4 * input); // SPI_PS_INPUT_CNTL_n
		const u32 semantic = BIT(control, 0, 8);
		for (u32 lane = 0; lane < 4; ++lane)
		{
			// DEFAULT_VAL selects 0000, 0001, 1110 or 1111.
			u32 slot = 3 + BIT(control, lane == 3 ? 10 : 11);
			for (u32 k = 0; k < exports; ++k)
			{
				const u32 id = BIT(vs_config, 0) ? (4 * k + lane) : k;
				const u32 ids = ctx(0x28614 + 4 * (id / 4)); // SPI_VS_OUT_ID_n
				if (BIT(ids, 8 * (id % 4), 8) == semantic)
				{
					// Extra exports are harmless unless the PS selects one we do not store.
					if (k >= 3)
						return false;
					slot = k;
					break;
				}
			}
			source_slot[input][lane] = slot;
			remap |= slot != input;
		}
	}
	auto link_inputs = [&](gpu_vertex &v)
	{
		if (!remap)
			return;
		const gpu_vector values[] = { v.param, v.uv, v.uv2 };
		gpu_vector *const dest[] = { &v.param, &v.uv, &v.uv2 };
		for (u32 input = 0; input < inputs; ++input)
			for (u32 lane = 0; lane < 4; ++lane)
			{
				const u32 slot = source_slot[input][lane];
				(*dest[input])[lane] = slot < 3 ? values[slot][lane] : float(slot - 3);
			}
	};

	// PS: texture multiplied by interpolated colour and an optional constant.
	const u64 ps = u64(ctx(0x28840)) << 8;
	auto load = [this](u64 addr, u32 *data, u32 length)
	{
		for (u32 j = 0; j < length; ++j)
		{
			const u32 *const p = igp_vm(addr + j * 4, false);
			if (!p)
				return false;
			data[j] = *p;
		}
		return true;
	};
	gpu_vector multiplier{ 1, 1, 1, 1 };
	u32 texture_channels = 0;
	u32 tex[3];
	auto simple_shader = [&]()
	{
		u32 cf[6], alu[16];
		if (!load(ps, cf, 6) || BIT(cf[1], 23, 7) != 1 || BIT(cf[1], 10, 3)
			|| BIT(cf[3], 26, 4) != 8 || (BIT(cf[3], 18, 7) != 3 && BIT(cf[3], 18, 7) != 7) || cf[4] || (cf[5] & 0x7fffffff) != 0x14200688
			|| !load(ps + 8ULL * cf[0], tex, 3) || !load(ps + 8ULL * BIT(cf[2], 0, 22), alu, BIT(cf[3], 18, 7) == 7 ? 16 : 8))
			return false;
		const u32 tex_dest = BIT(tex[1], 9, 12);
		if (BIT(tex[0], 0, 5) != 0x10 || BIT(tex[0], 16, 7) != 1 || BIT(tex[1], 0, 7) != 1
			|| (tex_dest != 0x688 && tex_dest != 0x7ff) || BIT(tex[2], 20, 6) != 8)
			return false;
		const bool modulate = BIT(cf[3], 18, 7) == 7;
		for (u32 j = 0; j < 4; ++j)
		{
			const u32 a = alu[2 * j], b = alu[2 * j + 1];
			const u32 k = modulate ? 3 - j : j;
			// A masked TEX export may populate just the alpha lane. MOV
			// forwards the vertex colour independently of that sample.
			if (!modulate && (a & 0x7fffffff) == (0x1f0000U | (j << 10)) && b == (0x1910U | (j << 29)))
				continue;
			if (BIT(tex_dest, j * 3, 3) != j || (a & 0x7fffffff) != (0x2000U | (k << 10) | (k << 23))
				|| b != ((modulate ? 0x100U : 0x110U) | (j << 29)))
				return false;
			texture_channels |= 1U << j;
			if (modulate)
			{
				const u32 m = alu[8 + 2 * j];
				if ((m & 0x7fffffff) != (0x2000feU | (k << 10) | (j << 23)) || alu[9 + 2 * j] != (0x110U | (j << 29)))
					return false;
				multiplier[j] = fp(0x30000 + 4 * j);
				if (!std::isfinite(multiplier[j]))
					return false;
			}
		}
		return true;
	};
	pixel_program program;
	const bool simple = simple_shader();
	if (!simple && !program.decode(ps, load, fp))
		return false;
	if (simple)
		program.textures[program.num_textures++] = { BIT(tex[0], 8, 8), BIT(tex[2], 15, 5) };
	const bool texture_dot = !simple && program.texture_dot();
	// Reuse only the virtual address of a small group of texels.
	// Keep both rows of a bilinear sample. Always fetch the actual texel,
	// including when a serial draw samples its own render target.
	struct texel_group
	{
		u32 key = ~0U;
		u64 address = 0;
		const u32 *texels = nullptr;
	};
	struct image
	{
		u64 base;
		u32 mode, format, units, words, select, address;
		int width, height;
		bool compressed, bilinear;
		surface_range memory;
	};
	surface_range output(dst, pitch, rows, mode), zbuffer(zbase, pitch, rows, zmode);
	bool parallel = m_renderer->map(output) && (!depth || ((zmode < 4 || !(pitch % 32))
			&& !output.overlaps(zbuffer) && m_renderer->map(zbuffer)));
	image images[std::size(program.textures)];
	for (u32 j = 0; j < program.num_textures; ++j)
	{
		const auto &binding = program.textures[j];
		const u32 resource = binding.resource;
		const u32 *const res = m_cp_state.get() + (0x38000 - 0x28000) / 4 + 7 * resource;
		const u32 smode = BIT(res[0], 3, 4);
		const u32 spitch = 8 * (1 + BIT(res[0], 8, 11));
		const int width = 1 + BIT(res[0], 19, 13), height = 1 + BIT(res[1], 0, 13);
		const u32 fmt = BIT(res[1], 26, 6);
		const bool compressed = fmt >= 0x31 && fmt <= 0x33;
		const u32 units = compressed ? spitch / 4 : spitch;
		const u32 words = compressed ? (fmt == 0x31 ? 2 : 4) : 1;
		if ((!compressed && fmt != 0x1a) || u32(width) > spitch || (smode >= 4 && units % 32) || (smode == 2 && units % 8)
			|| (smode > 2 && smode != 4 && smode != 8) || BIT(res[6], 30, 2) != 2)
			return false;
		const u32 select = BIT(res[4], 16, 12);
		if (select != 0x60a && select != 0x688)
			return false;
		// In the XP traces the driver uses SET_CTL_CONST, not SET_SAMPLER.
		// The observed 16-dword records at 3d000 appear to expand the
		// sampler fields in order. Only infer the fields seen here. Keep
		// explicit packed sampler settings when present. Mixed min/mag
		// modes and mip selection will require texture derivatives.
		u32 sampler = ctx(0x3c000 + 12 * binding.sampler);
		if (!sampler)
		{
			const u32 ctl = 0x3d000 + 64 * binding.sampler;
			for (u32 field = 0; field < 5; ++field)
				sampler |= (ctx(ctl + 4 * field) & 7) << (3 * field);
		}
		const bool bilinear = BIT(sampler, 9, 3) == 1 && BIT(sampler, 12, 3) == 1;
		images[j] = { u64(res[2]) << 8, smode, fmt, units, words, select,
			sampler, width, height, compressed, bilinear,
			{ u64(res[2]) << 8, units, u32(compressed ? (height + 3) / 4 : height), smode, words } };
		surface_range &input = images[j].memory;
		parallel = m_renderer->map(input) && parallel && !input.overlaps(output) && (!depth || !input.overlaps(zbuffer));
	}
	auto coord = [](float t, int size, u32 mode, bool linear)
	{
		// A vertex stream can contain 0xffffffff texture coordinates.
		// Model NaN as fixed-point zero on each sampled axis, after
		// the linear filter's half-texel bias (D3D 3.2.4.1, 7.18.8).
		// The bias is subtracted below. Exact RS780 behavior is unverified.
		if (std::isnan(t))
			return linear ? 0.5f : 0.0f;
		if (mode == 0)
		{
			if (t < 0.0f || t >= 1.0f)
				t -= std::floor(t); // WRAP
		}
		else if (mode == 1)
			t = 1.0f - std::abs(2.0f * (t * 0.5f - std::floor(t * 0.5f)) - 1.0f);
		else
			t = std::clamp(t, 0.0f, 1.0f);
		return t * size;
	};
	auto texel_data = [&](const image &im, texel_group *groups, int sx, int sy) -> const u32 *
	{
		// A compressed element holds a 4x4 block. An uncompressed
		// display surface stores four horizontal texels consecutively.
		const u32 row = im.compressed ? sy / 4 : sy;
		const u32 key = (row << 16) | (sx / 4);
		texel_group &group = groups[row & 1];
		if (group.key != key)
		{
			const u32 column = im.compressed ? sx / 4 : (sx & ~3);
			group.address = igp_surface_address(im.base, igp_element(column, row, im.units, im.mode, false, im.words), im.mode);
			group.texels = im.memory.address(group.address);
			group.key = key;
		}
		const u32 lane = im.compressed ? 0 : sx & 3;
		return group.texels ? group.texels + lane : igp_vm(group.address + lane * 4, false);
	};
	auto sample_texel = [&](texel_group (*groups)[2], u32 index, float u, float v, float *rgba)
	{
		if (std::isinf(u) || std::isinf(v))
			return false;
		const image &im = images[index];
		auto fetch_texel = [&](int sx, int sy, float *result)
		{
			const u32 *const data = texel_data(im, groups[index], sx, sy);
			if (!data)
				return false;
			// Blocks are aligned to 8 or 16 bytes and never cross a VM page.
			const u32 texel = im.compressed ? bc_texel(data, im.format, sx, sy) : *data;
			// Only RGBA and BGRA selects pass resource validation above.
			const bool bgra = im.select == 0x60a;
			result[0] = UNORM8[bgra ? u8(texel >> 16) : u8(texel)];
			result[1] = UNORM8[u8(texel >> 8)];
			result[2] = UNORM8[bgra ? u8(texel) : u8(texel >> 16)];
			result[3] = UNORM8[u8(texel >> 24)];
			return true;
		};
		const u32 mx = BIT(im.address, 0, 3), my = BIT(im.address, 3, 3);
		const float x = coord(u, im.width, mx, im.bilinear), y = coord(v, im.height, my, im.bilinear);
		if (!im.bilinear)
			return fetch_texel(std::min(im.width - 1, int(x)), std::min(im.height - 1, int(y)), rgba);

		// Texel centres are at i + 0.5. At a wrap seam the two taps
		// straddle the image boundary. Mirroring duplicates the end texel.
		auto tap = [](int i, int size, u32 mode)
		{
			if (i < 0)
				return mode ? 0 : size - 1;
			if (i >= size)
				return mode ? size - 1 : 0;
			return i;
		};
		const int ix = int(std::floor(x - 0.5f)), iy = int(std::floor(y - 0.5f));
		const float fx = x - 0.5f - ix, fy = y - 0.5f - iy;
		const int x0 = tap(ix, im.width, mx), x1 = tap(ix + 1, im.width, mx);
		const int y0 = tap(iy, im.height, my), y1 = tap(iy + 1, im.height, my);
		auto row = [&](int sy, float *result)
		{
			if (!fetch_texel(x0, sy, result))
				return false;
			if (fx != 0.0f && x0 != x1)
			{
				float right[4];
				if (!fetch_texel(x1, sy, right))
					return false;
				for (u32 j = 0; j < 4; ++j)
					result[j] += fx * (right[j] - result[j]);
			}
			return true;
		};
		if (!row(y0, rgba))
			return false;
		if (fy != 0.0f && y0 != y1)
		{
			float bottom[4];
			if (!row(y1, bottom))
				return false;
			for (u32 j = 0; j < 4; ++j)
				rgba[j] += fy * (bottom[j] - rgba[j]);
		}
		return true;
	};
	const bool blend = BIT(control, 8) && !BIT(info, 22);
	// RS780 target zero. The XP driver programs CB_BLEND0_CONTROL
	// independently of PER_MRT_BLEND. Treat the legacy global write as
	// an alias for RT0 on this path pending confirmation on hardware.
	const u32 blendctl = ctx(0x28780);
	if (blend && (BIT(blendctl, 5, 3) || BIT(blendctl, 0, 5) > 7 || BIT(blendctl, 8, 5) > 7 || BIT(blendctl, 29)))
		return false;
	// The channel enables are in shader order. Convert them to a packed
	// target mask once per draw, including the optional red/blue swap.
	const bool swap_rb = BIT(info, 16);
	const bool clamp_source = blend && BIT(info, 20) && !BIT(info, 12, 3);
	const u32 src_factor = BIT(blendctl, 0, 5);
	const u32 dst_factor = BIT(blendctl, 8, 5);
	const bool source_over = blend && src_factor == 4 && dst_factor == 5;
	u32 write_mask = 0;
	for (u32 j = 0; j < 4; ++j)
		if (BIT(mask, j))
			write_mask |= 0xffU << (8 * ((swap_rb && !(j & 1)) ? 2 - j : j));

	auto factor = [](u32 f, float s, float sa, float da)
	{
		const float v = f < 2 ? 0.0f : f < 4 ? s : f < 6 ? sa : da;
		return (f & 1) ? 1.0f - v : v;
	};
	auto pixel_address = [this](u64 base, int x, int y, int stride, u32 array_mode)
	{
		return igp_surface_address(base, igp_element(x, y, stride, array_mode), array_mode);
	};

	struct point { s32 x, y; gpu_vertex v; };
	auto edge = [](const point &a, const point &b, s32 x, s32 y) -> s64
	{
		return s64(b.x - a.x) * (y - a.y) - s64(b.y - a.y) * (x - a.x);
	};
	const float bias = BIT(ctx(0x28c08), 0) ? 0.0f : 0.5f;
	vertex_reader reader(*this, parallel ? &output : nullptr, depth ? &zbuffer : nullptr);
	using polygon = std::array<point, 3>;
	auto make_shader = [&](const polygon &p)
	{
		const float iw0 = 1.0f / p[0].v.pos[3], iw1 = 1.0f / p[1].v.pos[3], iw2 = 1.0f / p[2].v.pos[3];
		// A screen-space sprite with unit reciprocal W and a uniform tint
		// only needs two interpolated coordinates for the simple shader.
		// Keep the original order of operations for perspective and depth.
		const bool flat_sprite = simple && iw0 == 1.0f && iw1 == 1.0f && iw2 == 1.0f
			&& p[0].v.param == p[1].v.param && p[0].v.param == p[2].v.param;
		// In this common path the texture and target channel orders agree.
		// Move the uniform tint to target order once per primitive. A white
		// sprite without blending can keep the original UNORM8 bits.
		const gpu_vector white{ 1, 1, 1, 1 };
		const bool additive = blend && src_factor == 4 && dst_factor == 1;
		const bool direct_sprite = flat_sprite && !depth && (!blend || ((source_over || additive) && clamp_source))
			&& write_mask == 0xffffffffU && texture_channels == 15 && multiplier == white
			&& !images[0].bilinear && !images[0].compressed && swap_rb == (images[0].select == 0x60a)
			&& std::all_of(p[0].v.param.begin(), p[0].v.param.end(), [](float c) { return std::isfinite(c); });
		gpu_vector tint = p[0].v.param;
		if (swap_rb)
			std::swap(tint[0], tint[2]);
		const bool identity = tint == white;
		const double du0 = p[0].v.uv[0] - p[2].v.uv[0], du1 = p[1].v.uv[0] - p[2].v.uv[0];
		const double dv0 = p[0].v.uv[1] - p[2].v.uv[1], dv1 = p[1].v.uv[1] - p[2].v.uv[1];
		const bool copy = direct_sprite && parallel && !blend && identity && output.data && images[0].memory.data
			&& images[0].mode == mode && images[0].units == u32(pitch)
			&& std::abs(du0) <= 1 && std::abs(du1) <= 1 && std::abs(dv0) <= 1 && std::abs(dv1) <= 1;
		return [&, p, tint, flat_sprite, direct_sprite, identity, copy, iw0, iw1, iw2, du0, du1, dv0, dv1]
			(int y, const auto &span, const rs780_surface &surface) -> bool
		{
			int group_x = -1;
			u64 group_address = 0;
			u32 *group_target = nullptr;
			auto target_at = [&](int x) -> u32 *
			{
				// Displayable 32-bit surfaces keep each group of four adjacent
				// pixels together in every supported tiling mode. The pitch
				// and base are multiples of four pixels. Keep the dynamic VM
				// lookup for anything outside a contiguous framebuffer range.
				if ((x & ~3) != group_x)
				{
					group_x = x & ~3;
					group_address = pixel_address(surface.base, group_x, y, surface.pitch, surface.mode);
					group_target = output.address(group_address);
				}
				return group_target ? group_target + (x & 3) : igp_vm(group_address + (x & 3) * 4, true);
			};
			auto sprite_uv = [&](double a, double b)
			{
				return std::array<float, 2>{
					p[2].v.uv[0] + float(a * du0 + b * du1),
					p[2].v.uv[1] + float(a * dv0 + b * dv1) };
			};

			// Choose the common texture copy or tint once per span. It has
			// one sampler and no depth or fragment register state.
			if (direct_sprite)
			{
				const image &im = images[0];
				texel_group rows[2];
				double a = span.param[0].start;
				double b = span.param[1].start;
				// For a 1:1 copy the error from the texel centre is affine in
				// x. Test both ends of this clipped span. With weights bounded
				// by two and UV deltas by one, single precision interpolation
				// and filtering round by less than 1/64 texel at width 8192.
				// The 1/8 test leaves 3/8 texel clearance on either side.
				auto centred = [&](int x)
				{
					const double wa = a + (x - span.startx) * span.param[0].dpdx;
					const double wb = b + (x - span.startx) * span.param[1].dpdx;
					const auto uv = sprite_uv(wa, wb);
					return std::abs(wa) <= 2 && std::abs(wb) <= 2
						&& std::abs(double(uv[0]) * im.width - (x + 0.5)) <= 0.125
						&& std::abs(double(uv[1]) * im.height - (y + 0.5)) <= 0.125;
				};
				if (copy && span.stopx <= im.width && y < im.height
					&& centred(span.startx) && centred(span.stopx - 1))
				{
					// Matching pitches and modes give the same element offset,
					// but the two surface bases can select different banks.
					for (int x = span.startx; x < span.stopx; )
					{
						const u64 offset = igp_element(x, y, surface.pitch, surface.mode);
						const u32 *const src = im.memory.address(igp_surface_address(im.base, offset, im.mode));
						u32 *const dst_pixel = output.address(igp_surface_address(surface.base, offset, surface.mode));
						if (!src || !dst_pixel)
							return false;
						const int n = (im.mode <= 1) ? span.stopx - x : std::min(span.stopx - x, 4 - (x & 3));
						std::copy_n(src, n, dst_pixel);
						x += n;
					}
					return true;
				}

				for (int x = span.startx; x < span.stopx; ++x, a += span.param[0].dpdx, b += span.param[1].dpdx)
				{
					u32 *const target = target_at(x);
					if (!target)
						return false;
					const auto uv = sprite_uv(a, b);
					if (std::isinf(uv[0]) || std::isinf(uv[1]))
						return false;
					const int sx = std::min(im.width - 1, int(coord(uv[0], im.width, BIT(im.address, 0, 3), false)));
					const int sy = std::min(im.height - 1, int(coord(uv[1], im.height, BIT(im.address, 3, 3), false)));
					const u32 *const texel = texel_data(im, rows, sx, sy);
					if (!texel)
						return false;
					const u32 pixel = *texel;
					// Only finite tints and UNORM8 textures reach this path.
					// Clamp after modulation, before blending or conversion.
					const float alpha = std::clamp(UNORM8[u8(pixel >> 24)] * tint[3], 0.0f, 1.0f);
					if (blend && alpha == 0.0f)
						continue;
					if (identity && (!blend || (source_over && alpha == 1.0f)))
					{
						*target = pixel;
						continue;
					}
#if defined(RS780_SSE2)
					__m128 source = _mm_mul_ps(rgba_unorm(pixel), _mm_loadu_ps(tint.data()));
					source = _mm_max_ps(_mm_setzero_ps(), _mm_min_ps(_mm_set1_ps(1.0f), source));
					if (blend && (!source_over || alpha != 1.0f))
					{
						const __m128 old = rgba_unorm(*target);
						const __m128 dst = source_over ? _mm_mul_ps(old, _mm_set1_ps(1.0f - alpha)) : old;
						source = _mm_add_ps(_mm_mul_ps(source, _mm_set1_ps(alpha)), dst);
					}
					*target = rgba_pack(source);
#else
					gpu_vector scaled{ UNORM8[u8(pixel)] * tint[0], UNORM8[u8(pixel >> 8)] * tint[1],
						UNORM8[u8(pixel >> 16)] * tint[2], alpha };
					for (float &component : scaled)
						component = std::clamp(component, 0.0f, 1.0f);
					if (blend && (!source_over || alpha != 1.0f))
					{
						const u32 old = *target;
						for (u32 j = 0; j < 4; ++j)
							scaled[j] = std::min(1.0f, scaled[j] * alpha + UNORM8[u8(old >> (8 * j))] * (source_over ? 1.0f - alpha : 1.0f));
					}
					u32 result = 0;
					for (u32 j = 0; j < 4; ++j)
						result |= u32(int(scaled[j] * 255.0f + 0.5f)) << (8 * j);
					*target = result;
#endif
				}
				return true;
			}

			// Fragment registers and the two cached address rows are private
			// to this scanline. Decoded instructions and bindings are read-only.
			float scratch[std::size(program.values)];
			if (!simple && !texture_dot)
				std::memcpy(scratch, program.values, program.value_count * sizeof(float));
			texel_group groups[std::size(program.textures)][2];
			auto sample = [&](u32 index, float u, float v, float *rgba)
			{
				return sample_texel(groups, index, u, v, rgba);
			};
			double a = span.param[0].start;
			double b = span.param[1].start;
			for (int x = span.startx; x < span.stopx; ++x, a += span.param[0].dpdx, b += span.param[1].dpdx)
			{
				auto linear = [a, b](float x0, float x1, float x2)
				{
					return x2 + float(a * (x0 - x2) + b * (x1 - x2));
				};
				if (depth)
				{
					const float z = linear(p[0].v.pos[2] * iw0, p[1].v.pos[2] * iw1, p[2].v.pos[2] * iw2) * fp(0x2844c) + fp(0x28450);
					if (!std::isfinite(z))
						return false;
					const u32 value = u32(std::clamp(double(z), 0.0, 1.0) * 16777215.0 + 0.5);
					const u64 za = igp_surface_address(zbase, igp_element(x, y, pitch, zmode, true), zmode);
					u32 *const zbuf = zbuffer.data ? zbuffer.address(za) : igp_vm(za, BIT(db, 2));
					if (!zbuf)
						return false;
					const u32 old = *zbuf & 0xffffff;
					const u32 relation = value < old ? 1 : value == old ? 2 : 4;
					if (!(BIT(db, 4, 3) & relation))
						continue;
					if (BIT(db, 2))
						*zbuf = (*zbuf & 0xff000000) | value;
				}
				u32 *const target = target_at(x);
				if (!target)
					return false;
				gpu_vector colour, uv, uv2;
				if (flat_sprite)
				{
					colour = p[0].v.param;
					const auto st = sprite_uv(a, b);
					uv[0] = st[0];
					uv[1] = st[1];
				}
				else
				{
					const float invw = linear(iw0, iw1, iw2);
					if (!std::isfinite(invw) || invw <= 0)
						return false;
					auto interpolate = [&](float p0, float p1, float p2)
					{
						return linear(p0 * iw0, p1 * iw1, p2 * iw2) / invw;
					};
					for (u32 j = 0; j < 4; ++j)
					{
						colour[j] = interpolate(p[0].v.param[j], p[1].v.param[j], p[2].v.param[j]);
						uv[j] = interpolate(p[0].v.uv[j], p[1].v.uv[j], p[2].v.uv[j]);
						if (program.uses_param2)
							uv2[j] = interpolate(p[0].v.uv2[j], p[1].v.uv2[j], p[2].v.uv2[j]);
					}
				}
				if (simple)
				{
					gpu_vector texel;
					if (!sample(0, uv[0], uv[1], texel.data()))
						return false;
					for (u32 j = 0; j < 4; ++j)
					{
						colour[j] *= multiplier[j] * (BIT(texture_channels, j) ? texel[j] : 1.0f);
						if (!std::isfinite(colour[j]))
							return false;
					}
				}
				else if (texture_dot)
				{
					gpu_vector texel;
					if (!sample(0, uv[0], uv[1], texel.data()) || !program.shade_dot(colour, texel))
						return false;
				}
				else if (!program.shade(colour, uv, uv2, sample, scratch))
					return false;
				// CB_COLOR0_INFO.BLEND_CLAMP applies to the source before
				// evaluating the blend factors.  The game uses an 8-bit
				// UNORM target and can export alpha greater than one.
				if (clamp_source)
					for (float &component : colour)
						component = std::clamp(component, 0.0f, 1.0f);
				if (swap_rb)
					std::swap(colour[0], colour[2]);

				// For SRC_ALPHA / INV_SRC_ALPHA the same two factors apply
				// to all four lanes. Transparent fragments preserve every
				// target byte. Depth testing and writes have already run.
				const float alpha = colour[3];
				if (source_over && alpha == 0.0f)
					continue;
				const u32 old = *target;
				if (blend && !(source_over && alpha == 1.0f))
				{
					const gpu_vector prev{ UNORM8[u8(old)], UNORM8[u8(old >> 8)], UNORM8[u8(old >> 16)], UNORM8[u8(old >> 24)] };
					if (source_over)
					{
						for (u32 j = 0; j < 4; ++j)
							colour[j] = colour[j] * alpha + prev[j] * (1.0f - alpha);
					}
					else
					{
						for (u32 j = 0; j < 4; ++j)
							colour[j] = colour[j] * factor(src_factor, colour[j], alpha, prev[3])
								+ prev[j] * factor(dst_factor, colour[j], alpha, prev[3]);
					}
				}
				auto pack = [](float value) { return u32(int(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f)); };
				const u32 result = pack(colour[0]) | (pack(colour[1]) << 8) | (pack(colour[2]) << 16) | (pack(colour[3]) << 24);
				*target = (old & ~write_mask) | (result & write_mask);
			}
			return true;
		};
	};

	// Keep scanlines for the same row in submission order, including
	// depth and blend dependencies. Fall back to a primitive barrier
	// on feedback, split mappings or a vertex stream alias.
	bool pipeline = reader.reusable();
	for (u32 j = 0; j < program.num_textures; ++j)
		pipeline = pipeline && images[j].memory.data;

	renderer::batch<decltype(make_shader(polygon{}))> batch(*m_renderer);
	auto rasterize = [&](polygon &p) -> bool
	{
		const s64 area = edge(p[0], p[1], p[2].x, p[2].y);
		if (!area)
			return true;
		// PA_SU_SC_MODE_CNTL sets the front winding in window space.
		// Screen Y grows down, so a clockwise triangle has positive area.
		const u32 raster = ctx(0x28814);
		const bool front = (area > 0) == bool(BIT(raster, 2));
		if (BIT(raster, front ? 0 : 1))
			return true;
		if (area < 0)
		{
			std::swap(p[1], p[2]);
		}
		const rectangle scissor(
				BIT(ctx(0x28204), 0, 15), std::min(pitch, int(BIT(ctx(0x28208), 0, 15))) - 1,
				BIT(ctx(0x28204), 16, 15), std::min(rows, int(BIT(ctx(0x28208), 16, 15))) - 1);
		auto vertex = [](const point &pt) { return renderer::vertex_t(pt.x / 256.0, pt.y / 256.0); };
		auto *const queue = pipeline && reader.reusable() ? &batch : nullptr;
		if (!queue && !batch.finish())
			return false;
		return m_renderer->triangle(queue, scissor, { dst, pitch, mode, parallel }, vertex(p[0]), vertex(p[1]), vertex(p[2]), make_shader(p));
	};

	// Clip in homogeneous coordinates before dividing by W. The vertex
	// shader outputs (including texture coordinates) are linear along
	// clip-space edges. Perspective correction happens during rasterization.
	const u32 clip = ctx(0x28810); // PA_CL_CLIP_CNTL
	auto distance = [clip](const gpu_vertex &v, u32 plane) -> double
	{
		const double w = v.pos[3];
		const double coord = v.pos[plane / 2];
		if (plane == 4 && BIT(clip, 19)) // DX_CLIP_SPACE_DEF
			return coord;
		return (plane & 1) ? w - coord : w + coord;
	};
	// Index packets can also change after submission. Use the actual
	// vertex ID for each lookup, falling back for every missing export.
	const auto *const prepared = n >= 128 ? m_renderer->find_vertices(reader) : nullptr;
	for (u32 i = 0; i < n; i += 3)
	{
		const u32 ids[] = { index(i), index(i + 1), index(i + 2) };
		if (ids[0] == ids[1] || ids[0] == ids[2] || ids[1] == ids[2])
			continue;
		// Each half-space adds at most one vertex to a convex polygon.
		gpu_vertex poly[2][9];
		gpu_vertex *in = poly[0], *out = poly[1];
		u32 verts = 3;
		for (u32 j = 0; j < 3; ++j)
		{
			gpu_vertex &v = in[j];
			const u32 id = ids[j] + ctx(0x28408);
			if (prepared && reader.reusable() && id - prepared->first < prepared->vertices.size()
					&& prepared->vertices[id - prepared->first].has_param)
				v = prepared->vertices[id - prepared->first];
			else if (!igp_vertex(id, v, reader) || !v.has_param)
				return false;
			link_inputs(v);
			if (!std::all_of(v.pos.begin(), v.pos.end(), [](float f) { return std::isfinite(f); }))
			{
				verts = 0;
				break;
			}
		}
		for (u32 plane = 0; plane < 6 && verts >= 3; ++plane)
		{
			if (plane >= 4 && (BIT(clip, 16) || BIT(clip, 26 + plane - 4)))
				continue;
			double dist[9];
			u32 outside = 0;
			for (u32 j = 0; j < verts; ++j)
			{
				dist[j] = distance(in[j], plane);
				outside += dist[j] < 0;
			}
			if (!outside)
				continue;
			u32 written = 0;
			for (u32 j = 0, prev = verts - 1; j < verts; prev = j++)
			{
				const double d0 = dist[prev], d1 = dist[j];
				if ((d0 < 0 && d1 > 0) || (d0 > 0 && d1 < 0))
				{
					if (written == 9)
						return false;
					// Symmetric weights give shared edges the same intersection
					// regardless of the order their endpoints are visited.
					auto intersect = [d0, d1](float x, float y) { return float((d0 * y - d1 * x) / (d0 - d1)); };
					gpu_vertex &v = out[written++];
					for (u32 k = 0; k < 4; ++k)
					{
						v.pos[k] = intersect(in[prev].pos[k], in[j].pos[k]);
						v.param[k] = intersect(in[prev].param[k], in[j].param[k]);
						v.uv[k] = intersect(in[prev].uv[k], in[j].uv[k]);
						v.uv2[k] = intersect(in[prev].uv2[k], in[j].uv2[k]);
					}
					v.has_param = true;
				}
				if (d1 >= 0)
				{
					if (written == 9)
						return false;
					out[written++] = in[j];
				}
			}
			verts = written;
			std::swap(in, out);
		}
		if (verts < 3)
			continue;

		point window[9];
		u32 points = 0;
		for (u32 j = 0; j < verts; ++j)
		{
			const gpu_vertex &v = in[j];
			if (v.pos[3] <= 0.0f)
				continue;
			const float x = v.pos[0] / v.pos[3] * fp(0x2843c) + fp(0x28440) + bias;
			const float y = v.pos[1] / v.pos[3] * fp(0x28444) + fp(0x28448) + bias;
			if (!std::isfinite(x) || !std::isfinite(y) || std::abs(x) > 32768 || std::abs(y) > 32768)
				return false;
			window[points++] = { s32(std::lround(x * 256)), s32(std::lround(y * 256)), v };
		}
		for (u32 j = 2; j < points; ++j)
		{
			polygon triangle = { window[0], window[j - 1], window[j] };
			if (!rasterize(triangle))
				return false;
		}
	}
	return batch.finish();
}

bool rs780_device::igp_draw(u32 vertices)
{
	if (vertices != 4 || m_cp_control[3] != 1 || m_gfx_regs[0x8958 / 4] != 0x11)
		return false; // one quad list primitive
	auto ctx = [this](u32 reg) { return m_cp_state[(reg - 0x28000) / 4]; };
	vertex_reader reader(*this);
	gpu_vertex v[4];
	for (u32 i = 0; i < 4; ++i)
	{
		if (!igp_vertex(i, v[i], reader))
			return false;
		for (u32 j = 0; j < 2; ++j)
			if (!std::isfinite(v[i].pos[j]) || std::abs(v[i].pos[j]) > 32768
				|| !std::isfinite(v[i].param[j]) || std::abs(v[i].param[j]) > 1)
				return false;
	}
	if (v[0].pos[0] != v[3].pos[0] || v[1].pos[0] != v[2].pos[0]
		|| v[0].pos[1] != v[1].pos[1] || v[2].pos[1] != v[3].pos[1])
		return false;

	// Decode the pixel shader before selecting the raster operation.
	const u64 ps = u64(ctx(0x28840)) << 8;
	u32 cf[4], tex[3];
	for (u32 i = 0; i < 4; ++i)
	{
		const u32 *const data = igp_vm(ps + 4 * i, false);
		if (!data)
			return false;
		cf[i] = *data;
	}
	if (BIT(cf[1], 26, 4) == 8)
		return igp_constant_quad(v, cf, ps);
	if (!cf[0] && (cf[1] & 0x7fffffff) == 0x14200688)
		return igp_colour_quad(v);
	// A single TEX clause samples parameter zero and exports RGBA.
	if (!v[0].has_param || BIT(cf[1], 23, 7) != 1 || BIT(cf[1], 10, 3) || BIT(cf[3], 23, 7) != 0x28
		|| !BIT(cf[3], 21) || cf[2] || BIT(cf[3], 0, 12) != 0x688)
		return false;
	for (u32 i = 0; i < 3; ++i)
	{
		const u32 *const data = igp_vm(ps + u64(cf[0]) * 8 + 4 * i, false);
		if (!data)
			return false;
		tex[i] = *data;
	}
	if (BIT(tex[0], 0, 5) != 0x10 || BIT(tex[0], 16, 7) || BIT(tex[1], 0, 7)
		|| BIT(tex[1], 9, 12) != 0x688 || BIT(tex[2], 15, 5))
		return false;
	const u32 *const resource = m_cp_state.get() + (0x38000 - 0x28000) / 4 + 7 * BIT(tex[0], 8, 8);
	const u32 width = 1 + BIT(resource[0], 19, 13);
	const u32 height = 1 + BIT(resource[1], 0, 13);
	const u32 src_pitch = 8 * (1 + BIT(resource[0], 8, 11));
	const u64 src = u64(resource[2]) << 8;
	const u32 mode = BIT(ctx(0x280a0), 8, 4);
	const u64 dst = u64(ctx(0x28040)) << 8;
	const int pitch = 8 * (1 + BIT(ctx(0x28060), 0, 10));
	const int rows = 64 * (1 + BIT(ctx(0x28060), 10, 20)) / pitch;
	const u32 src_mode = BIT(resource[0], 3, 4);
	// A copy shader can move a compressed texture as a rectangle of raw
	// 64/128-bit blocks. Preserve the integer lanes, including alpha.
	const u32 format = BIT(resource[1], 26, 6);
	const u32 words = format == 0x22 ? 4 : format == 0x1d ? 2 : format == 0x1a ? 1 : 0;
	if ((src_mode > 2 && src_mode != 4 && src_mode != 8) || (src_mode >= 4 && src_pitch % 32)
		|| width > src_pitch || !words
		|| BIT(ctx(0x280a0), 2, 6) != format || BIT(ctx(0x28808), 16, 8) != 0xcc
		|| (mode > 2 && mode != 4 && mode != 8) || (mode >= 4 && pitch % 32))
		return false;
	const float dx = v[1].pos[0] - v[0].pos[0], dy = v[3].pos[1] - v[0].pos[1];
	if (dx <= 0 || dy <= 0)
		return false;
	const int left = std::max({ 0, int(s16(ctx(0x28210))), int(std::ceil(v[0].pos[0] - 0.5f)) });
	const int top = std::max({ 0, int(s16(ctx(0x28210) >> 16)), int(std::ceil(v[0].pos[1] - 0.5f)) });
	const int right = std::min({ pitch, int(u16(ctx(0x28214))), int(std::ceil(v[1].pos[0] - 0.5f)) });
	const int bottom = std::min({ rows, int(u16(ctx(0x28214) >> 16)), int(std::ceil(v[3].pos[1] - 0.5f)) });
	const u32 select = BIT(resource[4], 16, 12);
	const u32 swap = BIT(ctx(0x280a0), 16, 2);
	if ((select != 0x60a && select != 0x688) || swap > 1)
		return false;
	const bool swap_rb = (select == 0x60a) != bool(swap);
	if (words > 1 && (swap_rb || (ctx(0x28808) & 0x100)))
		return false;
	surface_range input(src, src_pitch, height, src_mode, words), output(dst, pitch, rows, mode, words);
	const bool parallel = !input.overlaps(output) && m_renderer->map(input) && m_renderer->map(output);
	return m_renderer->tile(left, right, top, bottom, { dst, pitch, mode, parallel },
		[&](int y, const auto &span, const rs780_surface &surface) -> bool
	{
		const float fy = (y + 0.5f - v[0].pos[1]) / dy;
		const float t = v[0].param[1] + (v[3].param[1] - v[0].param[1]) * fy;
		const int sy = std::clamp(int(std::floor(t * height)), 0, int(height) - 1);
		for (int x = span.startx; x < span.stopx; ++x)
		{
			const float fx = (x + 0.5f - v[0].pos[0]) / dx;
			const float u = v[0].param[0] + (v[1].param[0] - v[0].param[0]) * fx;
			const int sx = std::clamp(int(std::floor(u * width)), 0, int(width) - 1);
			const u64 source = igp_surface_address(src, igp_element(sx, sy, src_pitch, src_mode, false, words), src_mode);
			const u64 dest = igp_surface_address(surface.base, igp_element(x, y, surface.pitch, surface.mode, false, words), surface.mode);
			for (u32 lane = 0; lane < words; ++lane)
			{
				const u32 *const pixel = input.data ? input.address(source + 4 * lane) : igp_vm(source + 4 * lane, false);
				u32 *const target = output.data ? output.address(dest + 4 * lane) : igp_vm(dest + 4 * lane, true);
				if (!pixel || !target)
					return false;
				const u32 colour = *pixel;
				*target = swap_rb ? ((colour & 0xff00ff00) | ((colour & 0xff) << 16) | BIT(colour, 16, 8)) : colour;
			}
		}
		return true;
	});
}

bool rs780_device::igp_context_regs(u32 op, const u32 *args, u32 count)
{
	if (count < 2)
		return false;
	// PM4 register ranges are byte addresses. The first payload word
	// selects a dword relative to the beginning of the chosen range.
	static constexpr u32 first[] = { 0x8000, 0x28000, 0x30000, 0x3e380, 0x3e200, 0x38000, 0x3c000, 0x3cff0 };
	static constexpr u32 end[]   = { 0xac00, 0x29000, 0x32000, 0x40000, 0x3e380, 0x3c000, 0x3cff0, 0x3e200 };
	const u32 range = op & 7;
	const u32 size = (end[range] - first[range]) / 4;

	// Keep the CP's private 40-bit shadow bases in the gap between the
	// context registers and ALU constants. Neither SET_* nor PACKET0
	// can address this portion of the saved command processor state.
	u32 *const shadow = &m_cp_state[(0x29000 - 0x28000) / 4 + 2 * range];
	auto registers = [this, range, size](u32 offset, u32 length) -> u32 *
	{
		if (offset >= size || length > size - offset)
			return nullptr;
		const u32 index = first[range] / 4 + offset;
		if (range)
			return m_cp_state.get() + (index - 0x28000 / 4);
		// CP ring ownership and reset registers are programmed via MMIO.
		if (index < 0x8800 / 4 && (index < 0x803c / 4 || index + length > 0x8600 / 4))
			return nullptr;
		return m_gfx_regs.get() + index;
	};

	if (op < 0x68) // LOAD_*: base address, then (dword offset, length) pairs
	{
		// LOAD_CONFIG_REG can request WAIT_FOR_IDLE. Draws complete
		// synchronously, so all earlier writes are already visible.
		const u32 allowed = (op == 0x60) ? 0x800000ffU : 0xffU;
		if (count < 4 || (count & 1) || (args[0] & 3) || (args[1] & ~allowed))
			return false;
		if (!BIT(m_cp_control[0], range))
			return true;
		const u64 base = (u64(args[1] & 0xff) << 32) | args[0];
		for (u32 i = 2; i < count; i += 2)
		{
			const u32 length = args[i + 1];
			if (!length)
				continue; // establish the base without fetching any state
			u32 *const dest = registers(args[i], length);
			if (!dest)
				return false;
			for (u32 j = 0; j < length; ++j)
			{
				const u32 *const value = igp_vm(base + 4ULL * (args[i] + j), false);
				if (!value)
					return false;
				dest[j] = *value;
			}
		}
		shadow[0] = args[0];
		shadow[1] = args[1] & 0xff;
		return true;
	}

	// SET_* always updates the live registers. CONTEXT_CONTROL enables
	// write-through to the corresponding backing store independently.
	u32 *const dest = registers(args[0], count - 1);
	if (!dest)
		return false;
	if (BIT(m_cp_control[1], range))
	{
		const u64 base = (u64(shadow[1]) << 32) | shadow[0];
		for (u32 j = 0; j < count - 1; ++j)
		{
			u32 *const value = igp_vm(base + 4ULL * (args[0] + j), true);
			if (!value)
				return false;
			*value = args[j + 1];
		}
	}
	std::copy_n(args + 1, count - 1, dest);
	if (op == 0x69 && args[0] <= 0x201 && 0x201 - args[0] < count - 1)
		m_cp_state[(0x28780 - 0x28000) / 4] = args[1 + 0x201 - args[0]];
	return true;
}

// PACKET0 uses absolute dword offsets. The primary ring and indirect
// buffers both program the display plane and engine this way. Do not
// allow the CP to ring its own doorbell or recursively reset itself.
bool rs780_device::igp_packet0(u32 reg, const u32 *args, u32 count)
{
	// The driver writes a reference and mask, then arms a GRBM poll.
	// Only the pending-surface comparison is understood so far. Its
	// encoding is inferred from the XP packet stream. Retain the poll
	// itself at RPTR (or the current IB position) until scanout takes it.
	if (reg == 0x8044 && count == 1 && args[0] == (0x30000 | (0x6144 / 4))
			&& m_gfx_regs[0x8048 / 4] == 4 && m_gfx_regs[0x804c / 4] == 4
			&& BIT(m_gfx_regs[0x6144 / 4], 2))
	{
		m_display_wait = true;
		return false;
	}
	const u32 end = reg + count * 4;
	if (reg >= 0x28000 && end <= 0x29000)
	{
		std::copy_n(args, count, m_cp_state.get() + (reg - 0x28000) / 4);
		return true;
	}
	if ((reg >= 0x60e0 && end <= 0x60e8) || (reg >= 0x6100 && end <= 0x614c)
		|| (reg >= 0x803c && end <= 0x8054)
		|| (reg >= 0x8558 && end <= 0x856c)
		|| (reg >= 0x85f0 && end <= 0x85fc))
	{
		for (u32 i = 0; i < count; ++i)
			igp_write(&m_gfx_regs[reg / 4 + i], args[i], 0xffffffff);
		return true;
	}
	return false;
}

// One level of indirect buffers in VM context zero. Preserve the position
// of a blocked wait or draw, so a later doorbell cannot repeat prior writes.
bool rs780_device::igp_indirect(const u32 *descriptor)
{
	const u64 base = (u64(descriptor[1] & 0xff) << 32) | descriptor[0];
	const u32 size = descriptor[2] & 0xfffff;
	if ((base & 3) || !size || m_ib_position >= size)
		return false;
	while (m_ib_position < size)
	{
		const u64 address = base + 4ULL * m_ib_position;
		const u32 *const word = igp_vm(address, false);
		if (!word)
			return false;
		const u32 header = *word;
		const u32 type = header >> 30;
		const u32 length = type == 2 ? 1 : BIT(header, 16, 14) + 2;
		if (length > size - m_ib_position)
			return false;
		if (type != 2 && !(type == 3 && BIT(header, 8, 8) == 0x10))
		{
			u32 args[0x4000];
			if (length - 1 > std::size(args))
				return false;
			for (u32 i = 0; i + 1 < length; ++i)
			{
				const u32 *const data = igp_vm(address + 4 * (i + 1), false);
				if (!data)
					return false;
				args[i] = *data;
			}
			const u32 op = BIT(header, 8, 8);
			m_renderer->current_command = address;
			if (type == 0)
			{
				if (!igp_packet0(BIT(header, 0, 16) * 4, args, length - 1))
					return false;
			}
			else if (type != 3 || op == 0x32)
				return false;
			else if (op == 0x23 && length == 2) // PRED_EXEC, device mask
			{
				const u32 skip = (args[0] & (1U << 24)) ? 0 : (args[0] & 0x3fff);
				if (skip > size - m_ib_position - length)
					return false;
				m_ib_position += skip;
			}
			else if (!igp_pm4(op, args, length - 1))
			{
				if (!m_display_wait)
					logerror("Radeon: blocked IB %08x + %x, packet %08x\n", u32(base), m_ib_position, header);
				return false;
			}
		}
		m_ib_position += length;
	}
	m_ib_position = 0;
	return true;
}

bool rs780_device::igp_pm4(u32 op, const u32 *args, u32 count)
{
	if (op >= 0x60 && op <= 0x6f)
		return igp_context_regs(op, args, count);
	switch (op)
	{
	case 0x19: // NEXTCHAR
	case 0x1e: // SET_SCISSORS
	case 0x94: // HOSTDATA_BLT
		return igp_bitmap(op, args, count);
	case 0x9b: // BITBLT_MULTI
		return igp_copy(args, count);
	case 0x24: // START_3D_CMDBUF
		return count == 1 && !args[0];
	case 0x28: // CONTEXT_CONTROL: register loads and shadowing
		if (count != 2)
			return false;
		for (u32 i = 0; i < 2; ++i)
			if (BIT(args[i], 31))
				m_cp_control[i] = args[i] & 0x7fffffff;
		return true;
	case 0x2a: // INDEX_TYPE
	case 0x2f: // NUM_INSTANCES
		if (count != 1)
			return false;
		m_cp_control[op == 0x2a ? 2 : 3] = args[0];
		return true;
	case 0x2e: // DRAW_INDEX_IMMD
		return igp_draw_indexed(args, count);
	case 0x2d: // DRAW_INDEX_AUTO
		return count == 2 && args[1] == 2 && igp_draw(args[0]);
	case 0x3c: // WAIT_REG_MEM, equality against a masked register
		if (count != 6 || args[0] != 3 || args[1] >= GFX_WORDS || args[2])
			return false;
		if (args[1] == 0x6144 / 4 || args[1] == 0x609c / 4 || args[1] == 0x6534 / 4)
		{
			m_display_wait = ((igp_read(&m_gfx_regs[args[1]]) ^ args[3]) & args[4]) != 0;
			return !m_display_wait;
		}
		return !((m_gfx_regs[args[1]] ^ args[3]) & args[4]);
	case 0x47: // EVENT_WRITE_EOP
		return count == 5 && end_of_pipe(args);
	case 0x46: // synchronous cache flush, invalidation and shader flush
		return count == 1 && (args[0] == 6 || args[0] == 0x16 || args[0] == 0x18 || args[0] == 0x1a);
	default:
		return false;
	}
}

// Consume only complete, implemented packets. Never report a drawing
// command as retired until the corresponding operation has executed.
void rs780_device::igp_run_ring()
{
	// New doorbells can extend the queue while the CP is asleep.
	if (m_display_wait)
	{
		m_renderer->preview();
		return;
	}
	m_renderer->join();
	const u32 control = m_gfx_regs[0xc104 / 4];
	const u32 order = control & 0x3f;
	if (order > 20 || (control & 0x00030000) || BIT(m_gfx_regs[0x86d8 / 4], 28) || BIT(m_gfx_regs[0x8020 / 4], 0))
		return;
	const u64 base = u64(m_gfx_regs[0xc100 / 4]) << 8;
	const u32 mask = (2U << order) - 1;
	u32 &read = m_gfx_regs[0x8700 / 4];
	const u32 write = m_gfx_regs[0xc114 / 4] & mask;
	read &= mask;
	const u32 initial = read;
	auto word = [this, base, mask, &read](u32 n) { return igp_vm(base + 4 * ((read + n) & mask), false); };
	while (read != write)
	{
		const u32 *const hdr = word(0);
		if (!hdr)
			break;
		const u32 packet = *hdr;
		const u32 type = packet >> 30;
		const u32 length = (type == 2) ? 1 : BIT(packet, 16, 14) + 2;
		if (length > ((write - read) & mask))
			break;
		const u32 op = BIT(packet, 8, 8);
		const u32 reg = BIT(packet, 0, 16) * 4;
		if (type == 2 || (type == 3 && op == 0x10)) // PACKET2 or NOP
		{
			read = (read + length) & mask;
			continue;
		}
		u32 args[0x4000];
		u32 count = 0;
		for (; count + 1 < length && count < std::size(args); ++count)
		{
			const u32 *const data = word(count + 1);
			if (!data)
				break;
			args[count] = *data;
		}
		if (count + 1 != length)
			break;

		m_renderer->current_command = 0;
		if (type == 3 && op == 0x44 && length == 7) // ME_INITIALIZE
			std::copy_n(args, std::size(m_cp_init), m_cp_init);
		else if (type == 0)
		{
			if (!igp_packet0(reg, args, count))
				break;
		}
		else if (type == 3 && op == 0x32 && count == 3)
		{
			if (!igp_indirect(args))
				break;
		}
		else if (type == 3 && op == 0x9a)
		{
			if (!igp_paint(args, count))
				break;
		}
		else if (type != 3 || !igp_pm4(op, args, count))
		{
			if (!m_display_wait)
				logerror("Radeon: unimplemented ring packet %08x at %08x\n", packet, read);
			break;
		}
		read = (read + length) & mask;
	}
	if (read != initial && !BIT(control, 27))
	{
		const u64 wb = (u64(m_gfx_regs[0xc110 / 4] & 0xff) << 32) | (m_gfx_regs[0xc10c / 4] & ~3U);
		if (u32 *const result = igp_vm(wb, true))
			*result = read;
	}
}

bool rs780_device::igp_memory(u32 address, u32 *&value)
{
	if (!(m_igp_bridge[1] & m_igp[0][1] & 2))
		return false;
	if ((address & ~(SIDEPORT_SIZE - 1)) == (m_igp[0][4] & ~(SIDEPORT_SIZE - 1)))
	{
		// HDP_NONSURFACE_BASE is the GPU address of byte zero of the
		// PCI aperture in units of 256 bytes. Before setup it is zero.
		const u64 base = u64(m_gfx_regs[0x2c04 / 4]) << 8;
		const u64 window = base ? base : igp_fb_base();
		value = window < igp_fb_base() ? nullptr : igp_vram(window - igp_fb_base() + (address & (SIDEPORT_SIZE - 1)));
		return true;
	}
	if ((address & 0xffff0000) == m_igp[0][6])
	{
		// The BAR still decodes even if the indexed target is absent.
		value = igp_register(address & 0xffff);
		return true;
	}
	return false;
}

u32 *rs780_device::igp_register(u32 reg)
{
	if (reg == 4) // MM_DATA, indexed by MM_INDEX
	{
		reg = m_gfx_regs[0];
		if (BIT(reg, 31))
			return igp_vram(reg & 0x7fffffff);
		if (reg >= 0x10000)
			return nullptr;
	}
	// The IGP's MC index/data pair addresses the same register bank as
	// the northbridge's 0x200 series. In particular, ATOMBIOS updates
	// MC 0x202 and then computes CONFIG_MEMSIZE from MC 0x210 (inclusive
	// base and limit in 64 KiB units). The aperture size is independent.
	if (reg == 0x28fc)
		return &m_mc[0x200 | (m_gfx_regs[0x28f8 / 4] & 0xff)];
	return &m_gfx_regs[reg / 4];
}

// Generic analog display on the first DDC channel. Use a generated EDID
// 1.3 base block until the original cabinet monitor has been identified.
namespace {

constexpr auto EDID_BLOCK = []()
{
	std::array<u8, 128> edid = {
		0, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0,
		0x34, 0x2d, 1, 0, 0, 0, 0, 0, 1, 19, 1, 3,
		0x08, 32, 24, 120, 0x0a, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
		0x21, 0x08, 0
	};
	std::fill_n(&edid[38], 16, 1); // unused standard timing slots
	// 640x480 at 60 Hz with negative horizontal and vertical sync.
	constexpr u8 timing[18] = { 0xd6, 9, 0x80, 0xa0, 0x20, 0xe0, 45, 0x10,
		16, 96, 0xa2, 0, 0x40, 0xf0, 0x10, 0, 0, 0x18 };
	std::copy_n(timing, 18, &edid[54]);
	edid[75] = 0xfc;
	std::copy_n("MAME VGA    \n", 13, &edid[77]);
	edid[93] = edid[111] = 0x10;
	for (u32 i = 0; i < 127; ++i)
		edid[127] -= edid[i];
	return edid;
}();

} // anonymous namespace

// Generic I2C controller. The transaction count excludes the address
// byte. Reads leave the address in the FIFO ahead of the response.
void rs780_device::gfx_i2c()
{
	const u32 transaction = m_gfx_regs[0x7d94 / 4];
	const bool start = BIT(transaction, 12);
	const u32 count = 1 + BIT(transaction, 16, 4);
	if (start)
		m_ddc_selected = ((m_gfx_regs[0x7d9c / 4] & 0xff) == 1) && ((m_ddc_fifo[0] >> 1) == 0x50);

	u32 status = 0x10; // transaction done
	if (!m_ddc_selected)
		status |= BIT(transaction, 8) ? 0x600 : 0x400;
	else if (BIT(transaction, 0))
	{
		for (u32 pos = start ? 1 : 0; pos < count; ++pos)
			m_ddc_fifo[pos] = EDID_BLOCK[m_ddc_offset++ & 127];
	}
	else if (count > u32(start))
		m_ddc_offset = m_ddc_fifo[start ? 1 : 0];

	if (BIT(transaction, 13))
		m_ddc_selected = false;
	m_gfx_regs[0x7d88 / 4] = status;
	m_gfx_regs[0x7d84 / 4] |= 1;
}

// R6xx interrupt handler. The XP driver programs a little-endian ring
// in the VM aperture. Pointers are byte offsets, the size is log2(dwords).
// Publish a complete vector before the write pointer and finally INTA.
void rs780_device::interrupt_event(u32 source)
{
	const u32 control = m_gfx_regs[0x3e00 / 4];
	const u32 ih = m_gfx_regs[0x3e18 / 4];
	const unsigned order = BIT(control, 1, 5);
	if (!BIT(control, 0) || (ih & 7) != 1 || !BIT(m_igp[0][1], 2) || order < 3 || order > 16)
		return;

	const u32 mask = (4U << order) - 16;
	u32 &wp = m_gfx_regs[0x3e0c / 4];
	const u32 offset = wp & mask;
	const u32 next = (offset + 16) & mask;
	const bool full = next == (m_gfx_regs[0x3e08 / 4] & mask);
	if (full && !BIT(control, 16))
		return;

	const u64 base = u64(m_gfx_regs[0x3e04 / 4]) << 8;
	// Each aligned vector fits inside a single translated page.
	u32 *const entry = igp_vm(base + offset, true);
	u32 *writeback = nullptr;
	if (BIT(control, 8))
	{
		const u64 addr = (u64(m_gfx_regs[0x3e10 / 4] & 0xff) << 32) | (m_gfx_regs[0x3e14 / 4] & ~3U);
		writeback = igp_vm(addr, true);
		if (!writeback)
			return;
	}
	if (!entry)
		return;
	entry[0] = source;
	entry[1] = entry[2] = entry[3] = 0; // primary pipe, context zero
	wp = next | (wp & 1) | u32(full);
	if (writeback)
		*writeback = wp;
	update_irq();
}

void rs780_device::update_irq()
{
	const u32 wp = m_gfx_regs[0x3e0c / 4];
	const u32 rp = m_gfx_regs[0x3e08 / 4];
	const bool pending = BIT(m_gfx_regs[0x3e00 / 4], 0) && BIT(m_gfx_regs[0x3e18 / 4], 0)
		&& ((wp ^ rp) & 0x3fff1);
	u32 &command = m_igp[0][1];
	command = (command & ~0x80000U) | (pending ? 0x80000 : 0);
	m_irq(pending && !BIT(command, 10));
}

void rs780_device::interrupt_control(u32 reg, u32 data, u32 mem_mask)
{
	u32 &value = m_gfx_regs[reg / 4];
	switch (reg)
	{
	case 0x3e00: // IH_RB_CNTL
		if (BIT(data & mem_mask, 31))
		{
			u32 &wp = m_gfx_regs[0x3e0c / 4];
			if (BIT(wp, 0) && BIT(value, 8) && BIT(m_igp[0][1], 2))
			{
				const u64 addr = (u64(m_gfx_regs[0x3e10 / 4] & 0xff) << 32) | (m_gfx_regs[0x3e14 / 4] & ~3U);
				if (u32 *const wb = igp_vm(addr, true))
					*wb = wp & ~1U;
			}
			wp &= ~1U;
		}
		mem_mask &= 0x7fffffff;
		break;
	case 0x3e08: // IH_RB_RPTR
		mem_mask &= 0x3fff0;
		break;
	case 0x3e0c: // IH_RB_WPTR initialisation
		mem_mask &= 0x3fff0;
		break;
	case 0x6158: // D1GRPH_INTERRUPT_STATUS
		if (BIT(data & mem_mask, 8))
			value &= ~1U;
		return;
	case 0x6534: // D1MODE_VBLANK_STATUS
		if (BIT(data & mem_mask, 4))
		{
			value &= ~0x10001U;
			m_gfx_regs[0x7ddc / 4] &= ~0x10U;
		}
		mem_mask &= 0x20000;
		break;
	case 0x7ddc: // DISP_INTERRUPT_STATUS
		mem_mask &= ~0x10U;
		break;
	case 0xc128: // CP_INT_STATUS
		value &= ~(data & mem_mask);
		return;
	}
	COMBINE_DATA(&value);
	update_irq();
}

// Cache-flush fences execute after earlier draws have completed. Both
// halves must be writable before committing a 64-bit fence or notifying
// the guest. The global GPU clock counter (DATA_SEL 3) is not modelled.
bool rs780_device::end_of_pipe(const u32 *args)
{
	const u32 selection = BIT(args[2], 29, 3);
	const u32 interrupt = BIT(args[2], 24, 2);
	if ((args[0] & 0x3f) != 0x14 || selection > 2 || interrupt == 3
			|| (interrupt == 1 && selection) || (interrupt == 2 && !selection))
		return false;
	if (selection)
	{
		const u64 address = (u64(args[2] & 0xff) << 32) | args[1];
		u32 *const lo = igp_vm(address, true);
		u32 *const hi = selection == 2 ? igp_vm(address + 4, true) : nullptr;
		if (!lo || (selection == 2 && !hi))
			return false;
		*lo = args[3];
		if (hi)
			*hi = args[4];
	}
	if (interrupt && BIT(m_gfx_regs[0xc124 / 4], 26))
	{
		m_gfx_regs[0xc128 / 4] |= 1U << 26;
		interrupt_event(181);
	}
	return true;
}

// D1GRPH_UPDATE (780G RRG, section 2.9). Host and command-processor
// reads see the programmed registers. Scanout sees the last update taken.
// A new address replaces a pending address unless the producer waits.
void rs780_device::display_update(bool horizontal)
{
	u32 &update = m_gfx_regs[0x6144 / 4];
	const bool enabled = BIT(m_gfx_regs[0x6080 / 4], 0);
	if (enabled && (BIT(update, 16) || BIT(m_gfx_regs[0x60e0 / 4], 0)))
		return;

	if (BIT(update, 0) && (!enabled || (!horizontal && (!BIT(update, 24) || !BIT(update, 1)))))
	{
		std::copy_n(&m_gfx_regs[0x6100 / 4], 3, &m_scanout[0]);
		std::copy_n(&m_gfx_regs[0x612c / 4], 4, &m_scanout[11]);
		update = (update & ~1U) | (enabled ? 2 : 0);
	}

	if (BIT(update, 2) && (!enabled || (horizontal == BIT(m_gfx_regs[0x6148 / 4], 0)
			&& (horizontal || !BIT(update, 28) || !BIT(update, 3)))))
	{
		std::copy_n(&m_gfx_regs[0x6110 / 4], 7, &m_scanout[4]);
		update = (update & ~4U) | ((enabled && !horizontal) ? 8 : 0);
		if (enabled)
		{
			m_gfx_regs[0x6158 / 4] |= 1;
			if (BIT(m_gfx_regs[0x615c / 4], 0))
				interrupt_event(9);
		}
	}
}

// Retry the saved command only when the display can have changed its
// result. Re-reading WPTR here also includes any subsequent doorbells.
void rs780_device::resume_display_wait()
{
	if (m_display_wait)
	{
		m_display_wait = false;
		igp_run_ring();
	}
}

void rs780_device::display_changed()
{
	const bool enabled = BIT(m_gfx_regs[0x6080 / 4], 0);
	// D1MODE_MASTER_UPDATE_MODE. Mode zero permits updates during
	// blanking. Approximate the programmed master update window in
	// modes 1 and 3 by its leading edge (see vblank). The precise
	// position and duration of mode 1 on RS780 are not known.
	const u32 mode = m_gfx_regs[0x60e4 / 4] & 3;
	if (!enabled || (screen().vblank() && mode != 1 && mode != 3))
		display_update(false);

	// Only schedule a scanline callback for a pending horizontal flip.
	// At most one timer can be outstanding, even for a burst of writes.
	const u32 update = m_gfx_regs[0x6144 / 4];
	if (enabled && BIT(update, 2) && BIT(m_gfx_regs[0x6148 / 4], 0)
			&& !BIT(update, 16) && !BIT(m_gfx_regs[0x60e0 / 4], 0))
	{
		if (!m_hblank_timer->enabled())
		{
			const int x = screen().visible_area().right() + 1;
			const int y = (screen().vpos() + (screen().hpos() >= x)) % screen().height();
			m_hblank_timer->adjust(screen().time_until_pos(y, x));
		}
	}
	else if (m_hblank_timer->enabled())
		m_hblank_timer->enable(false);
}

TIMER_CALLBACK_MEMBER(rs780_device::hblank)
{
	if (!screen().vblank() && native_display())
		screen().update_partial(screen().vpos());
	display_update(true);
	resume_display_wait();
}

void rs780_device::vblank(screen_device &screen, bool state)
{
	if (state)
	{
		display_update(false);
		if (BIT(m_gfx_regs[0x6080 / 4], 0))
		{
			m_gfx_regs[0x6534 / 4] |= 1;
			if (BIT(m_gfx_regs[0x6540 / 4], 0))
			{
				m_gfx_regs[0x6534 / 4] |= 0x10000;
				m_gfx_regs[0x7ddc / 4] |= 0x10;
				interrupt_event(1);
			}
		}
	}
	else
		m_gfx_regs[0x6144 / 4] &= ~0x0aU; // UPDATE_TAKEN ends with V_UPDATE
	resume_display_wait();
}

u32 rs780_device::igp_read(u32 *value)
{
	if (!value)
		return 0xffffffff;
	if (value == &m_gfx_regs[0xc154 / 4] || value == &m_gfx_regs[0xc160 / 4])
	{
		const bool pfp = value == &m_gfx_regs[0xc154 / 4];
		u32 &index = m_gfx_regs[(pfp ? 0xc150 : 0xc158) / 4];
		const u32 limit = pfp ? std::size(m_pfp_ram) : ME_WORDS;
		if (index >= limit)
			return 0xffffffff;
		const u32 result = pfp ? m_pfp_ram[index] : m_me_ram[index];
		if (!machine().side_effects_disabled())
			++index;
		return result;
	}
	if (value == &m_gfx_regs[0x7d98 / 4] && BIT(*value, 0))
	{
		const u32 result = 1 | (u32(m_ddc_fifo[m_ddc_pos]) << 8) | (u32(m_ddc_pos) << 16);
		if (!machine().side_effects_disabled())
			m_ddc_pos = (m_ddc_pos + 1) & 15;
		return result;
	}
	if (value == &m_gfx_regs[0x6494 / 4])
	{
		u32 &index = m_gfx_regs[0x6488 / 4];
		const u32 result = m_lut[m_gfx_regs[0x6498 / 4] & 1][index & 255];
		if (!machine().side_effects_disabled())
			index = (index + 1) & 255;
		return result;
	}
	// CG_RLC_REQ_AND_RSP. The RLC requests a clock transition in
	// bits 3:0. The clock generator returns completion in bits 7:4
	// until the requester drops the request. No clock ramp delay yet.
	if (value == &m_gfx_regs[0x07c4 / 4])
		return (*value & 0x0f) | ((*value & 0x0f) == 2 ? 0x10 : 0);
	// ATOMBIOS tests SPLL status (bit 29) after changing the reference
	// divider and reset state. Model completion synchronously for now.
	if (value == &m_gfx_regs[0x0600 / 4])
		return *value | 0x20000000;
	// Pixel PLLs report both lock bits once out of reset/power-down.
	if (value == &m_gfx_regs[0x0450 / 4] || value == &m_gfx_regs[0x0454 / 4])
		return (*value & ~0x00300000U) | ((*value & 3) ? 0 : 0x00300000);
	// ATOMBIOS uses 14 ticks per microsecond and 14000 per millisecond.
	if (value == &m_gfx_regs[0x3f54 / 4])
		return u32(machine().time().as_ticks(14'000'000)) - m_gfx_timer_base;
	if (value == &m_gfx_regs[0x6534 / 4])
		return *value | ((screen().vblank() && BIT(m_gfx_regs[0x6080 / 4], 0)) ? 0x1000U : 0);
	if (value == &m_gfx_regs[0x60a0 / 4])
		return (u32(screen().hpos()) << 16) | screen().vpos();
	if (value == &m_gfx_regs[0x609c / 4] || value == &m_gfx_regs[0x689c / 4])
		return screen().vblank() ? 1 : 0;
	if (value == &m_gfx_regs[0x60a4 / 4] || value == &m_gfx_regs[0x68a4 / 4])
		return screen().frame_number();
	return *value;
}

void rs780_device::igp_write(u32 *value, u32 data, u32 mem_mask)
{
	if (!value)
		return;
	const uintptr_t offset = uintptr_t(value) - uintptr_t(m_gfx_regs.get());
	switch (offset)
	{
	case 0x3e00: case 0x3e08: case 0x3e0c: case 0x3e18:
	case 0x6158: case 0x6534: case 0x7ddc: case 0xc128:
		interrupt_control(offset, data, mem_mask);
		return;
	}
	// The same entry point also handles VRAM and indexed MC writes.
	// Only the primary plane and its locks affect the attached monitor.
	if (value == &m_gfx_regs[0x6144 / 4])
		mem_mask &= 0x11010000; // status bits are read-only
	if (value == &m_gfx_regs[0x6148 / 4])
		mem_mask &= 1;
	if (value == &m_gfx_regs[0x6080 / 4] || value == &m_gfx_regs[0x60e0 / 4]
			|| value == &m_gfx_regs[0x6144 / 4] || value == &m_gfx_regs[0x6148 / 4])
	{
		COMBINE_DATA(value);
		display_changed();
		resume_display_wait();
		return;
	}
	if (offset >= 0x6100 && offset <= 0x6138)
	{
		COMBINE_DATA(value);
		const u32 index = value - &m_gfx_regs[0x6100 / 4];
		if (mem_mask && (index <= 2 || index >= 11))
			m_gfx_regs[0x6144 / 4] |= 1;
		else if (mem_mask && (index == 4 || index == 6 || (index >= 8 && index <= 10)))
			m_gfx_regs[0x6144 / 4] |= 4;
		display_changed();
		return;
	}
	// The driver streams both firmware images from address zero. Use
	// dword indices provisionally. The packet decoder does not execute
	// these microinstructions yet. CP soft reset preserves the uploads.
	if (value == &m_gfx_regs[0xc154 / 4] || value == &m_gfx_regs[0xc160 / 4])
	{
		const bool pfp = value == &m_gfx_regs[0xc154 / 4];
		u32 &index = m_gfx_regs[(pfp ? 0xc150 : 0xc15c) / 4];
		const u32 limit = pfp ? std::size(m_pfp_ram) : ME_WORDS;
		if (index < limit)
		{
			u32 *const word = pfp ? &m_pfp_ram[index] : &m_me_ram[index];
			COMBINE_DATA(word);
			++index;
		}
		return;
	}
	if (value == &m_gfx_regs[0x07c4 / 4])
		mem_mask &= 0x0f;
	// RV630 register guide, DC_LUT_AUTOFILL. The six write enables
	// select the blue, green and red components on each of two pipes.
	if (value == &m_gfx_regs[0x64a0 / 4] || value == &m_gfx_regs[0x6494 / 4])
	{
		const bool fill = value == &m_gfx_regs[0x64a0 / 4];
		if (fill && !(data & mem_mask & 1))
			return;
		u32 &index = m_gfx_regs[0x6488 / 4];
		for (u32 pipe = 0; pipe < 2; ++pipe)
		{
			if (!fill && pipe != (m_gfx_regs[0x6480 / 4] & 1))
				continue;
			u32 enabled = 0;
			for (u32 n = 0; n < 3; ++n)
				if (BIT(m_gfx_regs[0x649c / 4], (1 - pipe) * 3 + n))
					enabled |= 0x3ff << (10 * n);
			if (fill)
			{
				for (u32 n = 0; n < 256; ++n)
				{
					const u32 ramp = ((n << 2) | (n >> 6)) * 0x100401U;
					m_lut[pipe][n] = (m_lut[pipe][n] & ~enabled) | (ramp & enabled);
				}
			}
			else
			{
				u32 &entry = m_lut[pipe][index & 255];
				enabled &= mem_mask;
				entry = (entry & ~enabled) | (data & enabled);
			}
		}
		if (fill)
			*value = 2;
		else
			index = (index + 1) & 255;
		return;
	}
	if (value == &m_gfx_regs[0x7d84 / 4])
	{
		if (data & mem_mask & 2)
		{
			*value &= ~1U;
			m_gfx_regs[0x7d88 / 4] &= ~0x10U;
		}
		mem_mask &= 4;
	}
	COMBINE_DATA(value);
	if (value == &m_gfx_regs[0x7d80 / 4])
	{
		if (data & mem_mask & 2)
		{
			m_ddc_pos = 0;
			m_ddc_selected = false;
			m_gfx_regs[0x7d88 / 4] = 0;
			m_gfx_regs[0x7d84 / 4] &= ~1U;
		}
		else if (data & mem_mask & 1)
			gfx_i2c();
		*value &= ~1U;
	}
	if (value == &m_gfx_regs[0x7d98 / 4])
	{
		if (BIT(*value, 31))
			m_ddc_pos = BIT(*value, 16, 4);
		if (!BIT(*value, 0))
		{
			m_ddc_fifo[m_ddc_pos] = *value >> 8;
			m_ddc_pos = (m_ddc_pos + 1) & 15;
		}
	}
	if (value == &m_gfx_regs[0x8020 / 4] && BIT(*value, 0))
	{
		m_gfx_regs[0x8700 / 4] = m_gfx_regs[0xc114 / 4] = 0;
		std::fill_n(m_cp_init, std::size(m_cp_init), 0);
		std::fill_n(m_cp_control, std::size(m_cp_control), 0);
		std::fill_n(m_cp_bitmap, std::size(m_cp_bitmap), 0);
		std::fill_n(m_cp_state.get(), CONTEXT_WORDS, 0);
		m_ib_position = 0;
		m_display_wait = false;
	}
	if (value == &m_gfx_regs[0xc108 / 4] && BIT(m_gfx_regs[0xc104 / 4], 31))
		m_gfx_regs[0x8700 / 4] = *value;
	if (value == &m_gfx_regs[0xc114 / 4] || value == &m_gfx_regs[0x86d8 / 4])
		igp_run_ring();
	if (value == &m_gfx_regs[0x3f50 / 4])
		m_gfx_timer_base = u32(machine().time().as_ticks(14'000'000)) - *value;
}

bool rs780_device::native_display() const
{
	// The VGA plane can cover the native graphics plane during boot.
	return !BIT(m_gfx_regs[0x330 / 4], 0) && (m_gfx_regs[0x6080 / 4] & m_scanout[0] & 1);
}

u32 rs780_device::screen_update(bitmap_rgb32 &bitmap, const rectangle &cliprect)
{
	const u32 control = scanout(0x6104);
	const bool indexed = (control & 0x703) == 0;
	const bool rgb565 = (control & 0x703) == 0x101;
	const bool argb8888 = (control & 0x703) == 2;
	const u32 pitch = scanout(0x6120) & 0x7fff;
	const u32 xoff = scanout(0x6124) & 0x3fff;
	const u32 yoff = scanout(0x6128) & 0x3fff;
	const u32 xstart = scanout(0x612c) & 0x3fff;
	const u32 ystart = scanout(0x6130) & 0x3fff;
	const u32 xend = scanout(0x6134) & 0x3fff;
	const u32 yend = scanout(0x6138) & 0x3fff;
	bitmap.fill(rgb_t::black(), cliprect);
	const u32 mode = BIT(control, 20, 4);
	if ((!indexed && !rgb565 && !argb8888) || xend <= xstart || yend <= ystart || !pitch)
		return 0;
	if (mode > 1 && (!argb8888 || (mode != 2 && mode != 4 && mode != 8) || pitch % (mode == 2 ? 8 : 32)))
		return 0;

	const u64 surface = scanout(0x6110) & ~255U;
	if (surface < igp_fb_base())
		return 0;
	const u64 base = surface - igp_fb_base();
	const u32 stride = indexed ? 1 : rgb565 ? 2 : 4;
	// Display tiling keeps the low two X bits consecutive. VRAM and
	// sideport boundaries are page aligned for the grouped path.
	const bool grouped = argb8888 && !((m_ram_base | m_extram.bytes()) & 0xfff);
	auto display = [control](u32 pixel)
	{
		if (BIT(control, 16))
			pixel = (pixel & 0x00ff00) | ((pixel & 0xff) << 16) | ((pixel >> 16) & 0xff);
		return 0xff000000 | pixel;
	};
	for (int y = cliprect.top(); y <= cliprect.bottom() && u32(y) < yend - ystart; ++y)
	{
		u32 *const row = &bitmap.pix(y);
		const u64 line = u64(y + yoff + ystart) * pitch;
		for (int x = cliprect.left(); x <= cliprect.right() && u32(x) < xend - xstart; ++x)
		{
			const u32 col = x + xoff + xstart;
			const u64 addr = base + (mode <= 1 ? (line + col) * stride : igp_element(col, y + yoff + ystart, pitch, mode));
			const u32 *const word = igp_vram(addr);
			if (col >= pitch || !word)
				break;
			if (grouped && !(col & 3) && !(addr & 15) && col + 4 <= pitch
				&& x + 3 <= cliprect.right() && u32(x) + 4 <= xend - xstart)
			{
				for (int i = 0; i < 4; ++i)
					row[x + i] = display(word[i]);
				x += 3;
				continue;
			}
			u32 pixel = *word;
			if (indexed)
			{
				const u8 pen = pixel >> ((addr & 3) * 8);
				const u32 packed = m_lut[scanout(0x6108) & 1][pen];
				pixel = rgb_t(u8(packed >> 22), u8(packed >> 12), u8(packed >> 2));
			}
			else if (rgb565)
			{
				pixel >>= (addr & 2) * 8;
				pixel = rgb_t(pal5bit(pixel >> 11), pal6bit(pixel >> 5), pal5bit(pixel));
			}
			row[x] = display(pixel);
		}
	}
	return 0;
}
