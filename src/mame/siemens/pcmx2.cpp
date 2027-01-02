// license:BSD-3-Clause
// copyright-holders:Patrick Mackinlay

/*
 * Siemens PC-MX2
 *
 * Sources:
 *  - http://www.cpu-ns32k.net/Siemens.html
 *  - https://oldcomputers-ddns.org/public/pub/rechner/siemens/mx-rm/pc-mx2/manuals/pc-mx2_betriebsanleitung_1987_(v2-1a).pdf
 *  - https://oldcomputers-ddns.org/public/pub/rechner/siemens/mx-rm/pc-mx2/manuals/pc-mx2_pc2000_9780_logik.pdf
 *
 * TODO:
 *  - front panel
 *  - Interphase Storager: no SINIX release for this machine has a driver for it
 *
 * The system console is a 97801 terminal on SERAD port 0, at 38400 baud, 7 data bits, odd parity.
 * SINIX boots from a hard disk or diskette on the DTC 86-1 host adaptor's OMTI 5400; with the
 * CPUAP boot option set to Monitor, Enter at the "*" prompt lists the monitor commands.
 */

#include "emu.h"

#include "bus/multibus/multibus.h"
#include "bus/multibus/cpuap.h"
#include "bus/multibus/dtc86.h"
//#include "bus/multibus/dueai.h"
#include "bus/multibus/serad.h"

#define VERBOSE 0
#include "logmacro.h"

namespace {

class pcmx2_state : public driver_device
{
public:
	pcmx2_state(machine_config const &mconfig, device_type type, char const *tag)
		: driver_device(mconfig, type, tag)
		, m_bus(*this, "bus")
	{
	}

protected:
	// driver_device overrides
	virtual void machine_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;

public:
	// machine config
	void pcmx2(machine_config &config);

private:
	required_device<multibus_device> m_bus;
};

void pcmx2_state::machine_start()
{
}

void pcmx2_state::machine_reset()
{
}

static void pcmx2_cards(device_slot_interface &device)
{
	device.option_add("cpuap", CPUAP);
	device.option_add("dtc86", MULTIBUS_DTC86);
	//device.option_add("dueai", DUEAI);
	device.option_add("serad", SERAD);
}

void pcmx2_state::pcmx2(machine_config &config)
{
	MULTIBUS(config, m_bus, 20_MHz_XTAL / 2);

	// the host allows the SERAD about a millisecond to answer a request through its mailbox
	config.set_maximum_quantum(attotime::from_usec(50));

	MULTIBUS_SLOT(config, "slot1", m_bus, pcmx2_cards, "dtc86", false); // DTC 86-1 and OMTI 5400: hard disk, diskette, tape
	MULTIBUS_SLOT(config, "slot2", m_bus, pcmx2_cards, nullptr, false);
	MULTIBUS_SLOT(config, "slot3", m_bus, pcmx2_cards, "serad", false);
	MULTIBUS_SLOT(config, "slot4", m_bus, pcmx2_cards, nullptr, false);
	MULTIBUS_SLOT(config, "slot5", m_bus, pcmx2_cards, nullptr, false);
	MULTIBUS_SLOT(config, "slot6", m_bus, pcmx2_cards, "cpuap", false);
	MULTIBUS_SLOT(config, "slot7", m_bus, pcmx2_cards, nullptr, false); // MEM
	MULTIBUS_SLOT(config, "slot8", m_bus, pcmx2_cards, nullptr, false);
}

ROM_START(pcmx2)
ROM_END

}

/*   YEAR   NAME   PARENT  COMPAT  MACHINE  INPUT  CLASS        INIT        COMPANY    FULLNAME  FLAGS */
COMP(1985,  pcmx2, 0,      0,      pcmx2,   0,     pcmx2_state, empty_init, "Siemens", "PC-MX2", MACHINE_NO_SOUND_HW)
