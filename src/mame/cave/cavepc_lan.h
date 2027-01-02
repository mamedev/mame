// license:BSD-3-Clause
// copyright-holders:
// RS780 GPP port 10 and the board's RTL8168C/8111C. The PCI topology,
// revision and subsystem ID are from XP's PCI enumeration. PHY and MAC
// registers follow the r8169 definitions. No network cable is attached.
// This models device discovery and initialization, not packet DMA.

class cavepc_lan_device : public device_t
{
public:
	// 00:24:1D:2A:7D:D5 on the original deathsm2 board, in ID register order.
	static constexpr u32 FACTORY_MAC_LO = 0x2a1d2400;
	static constexpr u16 FACTORY_MAC_HI = 0xd57d;

	cavepc_lan_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock);
	auto irq() { return m_irq.bind(); }

	bool secondary(u8 bus) const
	{
		return bus && bus == BIT(m_port[6], 8, 8) && bus <= BIT(m_port[6], 16, 8);
	}

	u32 port_r(u8 reg) const
	{
		return reg == 0xe4 ? m_link[m_port[0xe0 / 4] & 0xff] : m_port[reg / 4];
	}

	void port_w(u8 reg, u32 data, u32 mem_mask)
	{
		switch (reg)
		{
		case 0x04: mem_mask &= 0x0000ffff; break;
		case 0x0c: mem_mask &= 0x0000ffff; break;
		case 0x18: case 0x28: case 0x2c: case 0x30: case 0xe0: break;
		case 0x1c: mem_mask &= 0x0000f0f0; break;
		case 0x20: case 0x24: mem_mask &= 0xfff0fff0; break;
		case 0x3c: mem_mask &= 0xffff00ff; break;
		case 0x60: case 0x68: mem_mask &= 0xffff; break;
		case 0xe4:
		{
			const u8 index = m_port[0xe0 / 4];
			if (index == 0xa5)
				return;
			if (index == 0xa2)
			{
				mem_mask &= ~0x70U;
				data &= ~0x100U;
			}
			COMBINE_DATA(&m_link[index]);
			return;
		}
		default: return;
		}
		COMBINE_DATA(&m_port[reg / 4]);
	}

	u32 config_r(u8 reg) const { return m_config[reg / 4]; }
	void config_w(u8 reg, u32 data, u32 mem_mask)
	{
		switch (reg)
		{
		case 0x04: mem_mask &= 0x0577; break;
		case 0x0c: mem_mask &= 0xffff; break;
		case 0x10: mem_mask &= 0xffffff00; break; // I/O
		case 0x18: mem_mask &= 0xfffff000; break; // 64-bit MMIO
		case 0x20: mem_mask &= 0xffff0000; break; // MSI-X table aperture
		case 0x1c: case 0x24: break;
		case 0x3c: mem_mask &= 0xff; break;
		case 0x44: mem_mask &= 0x0103; break;
		case 0x78: case 0x80: mem_mask &= 0xffff; break;
		default: return;
		}
		COMBINE_DATA(&m_config[reg / 4]);
		update_irq();
	}

	bool io(u32 port) const
	{
		return enabled(0) && (port & ~0xffU) == (m_config[4] & ~0xffU)
			&& (port >> 12) >= BIT(m_port[7], 4, 4) && (port >> 12) <= BIT(m_port[7], 12, 4);
	}

	bool mmio(u32 address) const
	{
		if (!enabled(1) || m_config[7] || (address & ~0xfffU) != (m_config[6] & ~0xfffU))
			return false;
		for (unsigned i : { 8U, 9U })
			if ((address >> 20) >= BIT(m_port[i], 4, 12) && (address >> 20) <= BIT(m_port[i], 20, 12))
				return true;
		return false;
	}

	u32 read(u32 reg) const { return reg < 0x100 ? m_mac[reg / 4] : 0xffffffff; }
	void write(u32 reg, u32 data, u32 mem_mask)
	{
		if (reg >= 0x100)
			return;
		u32 &value = m_mac[reg / 4];
		switch (reg)
		{
		case 0x00: case 0x04: // IDR0-IDR5 are writable only in 9346CR configuration mode
			if ((m_mac[0x50 / 4] & 0xc0) != 0xc0)
				return;
			if (reg == 0x04)
				mem_mask &= 0xffff;
			break;
		case 0x34: // ChipCmd: reset self-clears, receiver has no queued data
			if (data & mem_mask & 0x10000000)
			{
				reset_mac();
				return;
			}
			mem_mask &= 0x0cffffff;
			break;
		case 0x38: // TxPoll: force a software interrupt
			if (data & mem_mask & 1)
				m_mac[0x3c / 4] |= 0x01000000;
			mem_mask &= 0xffffff00;
			break;
		case 0x3c: // IMR and write-one-to-clear ISR
			value &= ~(data & mem_mask & 0xffff0000);
			mem_mask &= 0xffff;
			break;
		case 0x40: mem_mask &= ~0x7cf00000U; break; // TxConfig XID
		case 0x50: mem_mask &= ~1U; break; // no external serial EEPROM
		case 0x6c: mem_mask &= 0xffffff00U; break; // PHYstatus, no link
		}
		COMBINE_DATA(&value);
		if ((reg == 0x60 || reg == 0x80) && BIT(mem_mask, 31))
		{
			const unsigned index = BIT(value, 16, 5);
			u16 &word = reg == 0x60 ? m_phy[m_page][index] : m_ephy[index];
			if (BIT(value, 31))
			{
				if (reg == 0x60 && index == 31)
					m_page = value & 7;
				else if (reg == 0x60 && !m_page && !index)
				{
					if (BIT(value, 15))
						reset_phy();
					else
						word = value & 0x7dff; // reset and restart auto-negotiation are strobes
				}
				else if (reg != 0x60 || m_page || index > 3)
					word = value;
				value &= 0x7fffffff;
			}
			else
				value = 0x80000000 | (index << 16) | ((reg == 0x60 && index == 31) ? m_page : word);
		}
		if (reg == 0x68 && BIT(mem_mask, 31)) // CSI configuration-space access
		{
			const unsigned addr = value & 0xffc;
			if (BIT(value, 31))
			{
				u32 mask = 0;
				for (int i = 0; i < 4; ++i)
					if (BIT(value, 12 + i))
						mask |= 0xffU << (8 * i);
				if (addr < 0x100)
					config_w(addr, m_mac[0x64 / 4], mask);
				value &= 0x7fffffff;
			}
			else
			{
				m_mac[0x64 / 4] = addr < 0x100 ? config_r(addr) : 0;
				value |= 0x80000000;
			}
		}
		update_irq();
	}

protected:
	virtual void device_start() override
	{
		save_item(NAME(m_port));
		save_item(NAME(m_link));
		save_item(NAME(m_config));
		save_item(NAME(m_mac));
		save_item(NAME(m_phy));
		save_item(NAME(m_ephy));
		save_item(NAME(m_page));
	}

	virtual void device_reset() override
	{
		std::fill_n(m_port, std::size(m_port), 0);
		std::fill_n(m_config, std::size(m_config), 0);
		std::fill_n(m_link, std::size(m_link), 0);
		m_port[0] = 0x96091022;
		m_port[1] = 0x00100000;
		m_port[2] = 0x06040000;
		m_port[3] = 0x00010000;
		m_port[7] = 0x000001f1;
		m_port[8] = 0x0000fff0;
		m_port[9] = 0x0001fff1;
		m_port[0x34 / 4] = 0x58;
		m_port[0x58 / 4] = 0x00410010;
		m_port[0x64 / 4] = 0x11; // maximum x1, Gen1
		m_port[0x68 / 4] = 0x00110000;
		m_link[0xa5] = 0x10; // LTSSM L0
		m_link[0xa2] = 0x11;
		m_config[0] = 0x816810ec;
		m_config[1] = 0x00100000;
		m_config[2] = 0x02000002;
		m_config[4] = 1;
		m_config[6] = 0x0c;
		m_config[8] = 0x0c;
		m_config[0x2c / 4] = 0xe0001458;
		m_config[0x34 / 4] = 0x40;
		m_config[0x3c / 4] = 0x1ff;
		m_config[0x40 / 4] = 0x00037001; // PM capability -> PCI Express
		m_config[0x70 / 4] = 0x00010010;
		m_config[0x7c / 4] = 0x11;
		m_config[0x80 / 4] = 0x00110000;
		reset_phy();
		reset_mac();
	}

private:
	bool enabled(unsigned bit) const
	{
		return secondary(BIT(m_port[6], 8, 8)) && BIT(m_port[1] & m_config[1], bit)
			&& !BIT(m_port[0x3c / 4], 22) && !(m_config[0x44 / 4] & 3);
	}
	void update_irq()
	{
		const u32 status = m_mac[0x3c / 4];
		m_irq(!BIT(m_config[1], 10) && !(m_config[0x44 / 4] & 3) && ((status >> 16) & status));
	}
	void reset_mac()
	{
		std::fill_n(m_mac, std::size(m_mac), 0);
		m_mac[0] = FACTORY_MAC_LO;
		m_mac[1] = FACTORY_MAC_HI;
		m_mac[0x34 / 4] = 0x01000000;
		m_mac[0x40 / 4] = 0x3c000600; // RTL8168C, XID 3c0
		m_mac[0x50 / 4] = 0x00010001;
		m_mac[0x6c / 4] = 0; // copper interface, no link
		update_irq();
	}
	void reset_phy()
	{
		for (auto &page : m_phy)
			std::fill_n(page, std::size(page), 0);
		std::fill_n(m_ephy, std::size(m_ephy), 0);
		m_page = 0;
		m_phy[0][0] = 0x1140;
		m_phy[0][1] = 0x7909;
		m_phy[0][2] = 0x001c;
		m_phy[0][3] = 0xc912;
		m_phy[0][4] = 0x0de1;
		m_phy[0][9] = 0x0200;
		m_phy[0][15] = 0x3000;
	}

	devcb_write_line m_irq;
	u32 m_port[64]{}, m_link[256]{}, m_config[64]{}, m_mac[64]{};
	u16 m_phy[8][32]{}, m_ephy[32]{};
	u8 m_page = 0;
};

DEFINE_DEVICE_TYPE_PRIVATE(CAVEPC_LAN, cavepc_lan_device, cavepc_lan_device, "cavepc_lan", "RS780 GPP and Realtek RTL8168C Ethernet")

cavepc_lan_device::cavepc_lan_device(const machine_config &mconfig, const char *tag, device_t *owner, u32 clock)
	: device_t(mconfig, CAVEPC_LAN, tag, owner, clock)
	, m_irq(*this)
{
}
