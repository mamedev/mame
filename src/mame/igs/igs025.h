// license:BSD-3-Clause
// copyright-holders:David Haywood, ElSemi, Luca Elia

#ifndef MAME_IGS_IGS025_H
#define MAME_IGS_IGS025_H

#pragma once

class igs025_device : public device_t
{
public:
	igs025_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock = 0);

	// ports
	template <uint32_t N> auto in_port_cb() { return m_in_port_cb[N].bind(); }
	template <uint32_t N> auto out_port_cb() { return m_out_port_cb[N].bind(); }

	// configuration

	// the string protection data comes from the device region, or from this callback when set
	using igs025_source_read_delegate = device_delegate<uint8_t (uint32_t region, uint8_t addr)>;
	template <typename... T> void set_source_cb(T &&... args) { m_source_cb.set(std::forward<T>(args)...); }

	// the parametric bitswap protection is only present when configured (register 3 is not a port then)
	template <uint32_t N> void set_bitswap_m3_bits(uint8_t b0, uint8_t b1, uint8_t b2, uint8_t b3);
	void set_bitswap_mf_bits(uint8_t b0, uint8_t b1, uint8_t b2, uint8_t b3);
	void set_bitswap_val_xor(uint16_t val_xor);

	void set_version(uint32_t version) { m_version = version; }

	// runtime configuration
	void set_game_id(uint32_t id) { m_game_id = id; m_has_game_id = true; }
	void set_region(uint32_t region) { m_region = region; }

	// host interface: a register index, then the register data
	void address_w(uint8_t data);
	uint8_t data_r();
	void data_w(uint8_t data);

protected:
	virtual void device_resolve_objects() override ATTR_COLD;
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override ATTR_COLD;

private:
	devcb_read8::array<4> m_in_port_cb;
	devcb_write8::array<4> m_out_port_cb;

	igs025_source_read_delegate m_source_cb;
	optional_region_ptr<uint8_t> m_string_data;

	bool m_has_bitswap;
	bool m_has_game_id;

	uint32_t m_game_id;
	uint32_t m_version;
	uint32_t m_region;

	uint8_t m_address;
	uint8_t m_port_out[4];
	uint8_t m_dir[4];
	uint8_t m_key[5];

	// string protection
	uint16_t m_prot_hold;
	uint16_t m_prot_hilo;
	uint8_t m_prot_hilo_select;
	uint32_t m_prot_ptr;

	// parametric bitswap protection
	uint8_t m_bitswap_m3_bits[4][4];
	uint8_t m_bitswap_mf_bits[4];
	uint16_t m_bitswap_val_xor;
	uint8_t m_bitswap_m3;
	uint8_t m_bitswap_mf;
	uint16_t m_bitswap_val;
	uint16_t m_bitswap_word;

	void update_port_output(uint8_t port);

	uint8_t string_result_r();
	void string_hold_w(uint8_t bit, uint8_t data);
	void string_advance();

	uint8_t bitswap_result_r();
	void bitswap_word_w(uint8_t data);
	void bitswap_mode_f_w();
	void bitswap_mode_3_w();
	void bitswap_w(uint8_t bit, uint8_t data);
	void bitswap_reset_w();
};

template <uint32_t N> void igs025_device::set_bitswap_m3_bits(uint8_t b0, uint8_t b1, uint8_t b2, uint8_t b3)
{
	m_has_bitswap = true;
	m_bitswap_m3_bits[N][0] = b0;
	m_bitswap_m3_bits[N][1] = b1;
	m_bitswap_m3_bits[N][2] = b2;
	m_bitswap_m3_bits[N][3] = b3;
}

DECLARE_DEVICE_TYPE(IGS025, igs025_device)

#endif // MAME_IGS_IGS025_H
