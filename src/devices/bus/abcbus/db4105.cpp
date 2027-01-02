// license:BSD-3-Clause
// copyright-holders:Curt Coder
/**********************************************************************

    DataBoard 4105 SASI hard disk controller emulation

*********************************************************************/

/*

PCB Layout
----------

DATABOARD 4105-10

|-------------------------------------------|
|-  LS367   LS74    LS32    LS00    LS38 LED|
||                                         -|
||  LS367   LS06    LS38            LS14   ||
|C                                         C|
|N  ALS08   LS08    81LS96                 N|
|1                                         2|
||  81LS95  74S373  LS273           74S240 ||
||                                         -|
|-  SW1     DM8131  LS175           SW2     |
|-------------------------------------------|

Notes:
    All IC's shown.

    DM8131  - National Semiconductor DM8131N 6-Bit Unified Bus Comparator
    LED     - Power LED
    SW1     - Drive settings
    SW2     - Card address
    CN1     - 2x32 PCB header, ABC 1600 bus
    CN2     - 2x25 PCB header, Xebec S1410

*/

#include "emu.h"
#include "db4105.h"



//**************************************************************************
//  MACROS / CONSTANTS
//**************************************************************************

#define LOG 0

#define SASIBUS_TAG     "sasi"
#define DMA_O1  BIT(m_dma, 0)
#define DMA_O2  BIT(m_dma, 1)
#define DMA_O3  BIT(m_dma, 2)


//**************************************************************************
//  DEVICE DEFINITIONS
//**************************************************************************

DEFINE_DEVICE_TYPE(DATABOARD_4105, databoard_4105_device, "db4105", "DataBoard 4105-10 SASI controller")
DEFINE_DEVICE_TYPE(DATABOARD_4105_00, databoard_4105_00_device, "db4105_00", "DataBoard 4105-00 SASI controller")


//-------------------------------------------------
//  device_add_mconfig - add device configuration
//-------------------------------------------------

void databoard_4105_device::device_add_mconfig(machine_config &config)
{
	auto &sasi(NSCSI_BUS(config, "sasi"));
	NSCSI_CONNECTOR(config, "sasi:0", default_scsi_devices, "s1410");
	sasi.set_external_device(7, *this);
}


//-------------------------------------------------
//  INPUT_PORTS( databoard_4105 )
//-------------------------------------------------

INPUT_PORTS_START( databoard_4105 )
	PORT_START("1E")
	PORT_DIPNAME( 0x03, 0x03, "Stepping" ) PORT_DIPLOCATION("1E:8,7")
	PORT_DIPSETTING(    0x00, DEF_STR( Normal ) )
	PORT_DIPSETTING(    0x01, "Half (Seagate/Texas)" )
	PORT_DIPSETTING(    0x02, "Half (Tandon)" )
	PORT_DIPSETTING(    0x03, "Buffered" )
	PORT_DIPNAME( 0x0c, 0x04, "Heads" ) PORT_DIPLOCATION("1E:6,5")
	PORT_DIPSETTING(    0x00, "2" )
	PORT_DIPSETTING(    0x04, "4" )
	PORT_DIPSETTING(    0x08, "6" )
	PORT_DIPSETTING(    0x0c, "8" )
	// drive types from the 4105-10C manual, where 0x10, 0x20 and 0x60 are reserved
	// the ABC 1600 service manual lists the 4105-00 types, but does not name the card revision
	PORT_DIPNAME( 0x70, 0x30, "Drive Type" ) PORT_DIPLOCATION("1E:4,3,2")
	PORT_DIPSETTING(    0x00, "Seagate ST5xx" )
	PORT_DIPSETTING(    0x30, "Seagate ST4xx" )
	PORT_DIPSETTING(    0x40, "BASF 618x" )
	PORT_DIPSETTING(    0x50, "Shugart SA7xx" )
	PORT_DIPSETTING(    0x70, "Vertex V170" ) // ignores stepping and heads
	PORT_DIPNAME( 0x80, 0x00, "Drive Initialization" ) PORT_DIPLOCATION("1E:1")
	PORT_DIPSETTING(    0x00, "Required (Xebec/Western Digital)" )
	PORT_DIPSETTING(    0x80, "Not Required (Adaptec)" )

	PORT_START("5E")
	PORT_DIPNAME( 0x3f, 0x25, "Card Address" ) PORT_DIPLOCATION("5E:1,2,3,4,5,6")
	PORT_DIPSETTING(    0x25, "37" ) // ABC1600 internal
	PORT_DIPSETTING(    0x26, "38" ) // ABC1656
	PORT_DIPSETTING(    0x2d, "45" )

	PORT_START("S1")
	PORT_CONFNAME( 0x01, 0x01, "DMA Timing" )
	PORT_CONFSETTING(    0x00, "1043/1044" ) // a. TREN connected via delay circuit to OUT latch enable
	PORT_CONFSETTING(    0x01, "1045/1046" ) // b. TREN connected directly to OUT latch enable
INPUT_PORTS_END


//-------------------------------------------------
//  input_ports - device-specific input ports
//-------------------------------------------------

ioport_constructor databoard_4105_device::device_input_ports() const
{
	return INPUT_PORTS_NAME( databoard_4105 );
}


//-------------------------------------------------
//  INPUT_PORTS( databoard_4105_00 )
//-------------------------------------------------

INPUT_PORTS_START( databoard_4105_00 )
	PORT_INCLUDE( databoard_4105 )

	PORT_MODIFY("1E")
	PORT_DIPNAME( 0xf0, 0x30, "Drive Type" ) PORT_DIPLOCATION("1E:4,3,2,1")
	PORT_DIPSETTING(    0x00, "Seagate ST506" )
	PORT_DIPSETTING(    0x10, "Rodime RO100" )
	PORT_DIPSETTING(    0x20, "Shugart SA600" )
	PORT_DIPSETTING(    0x30, "Seagate ST412" )

	PORT_MODIFY("5E")
	PORT_BIT( 0x30, 0x20, IPT_CUSTOM )
	PORT_DIPNAME( 0x0f, 0x05, "Card Address" ) PORT_DIPLOCATION("S:1,2,3,4")
	PORT_DIPSETTING(    0x05, "37" )
	PORT_DIPSETTING(    0x06, "38" )
	PORT_DIPSETTING(    0x0d, "45" )

	PORT_MODIFY("S1")
	PORT_BIT( 0x01, 0x00, IPT_CUSTOM ) // TREN always connected via delay circuit
INPUT_PORTS_END

ioport_constructor databoard_4105_00_device::device_input_ports() const
{
	return INPUT_PORTS_NAME( databoard_4105_00 );
}



//**************************************************************************
//  LIVE DEVICE
//**************************************************************************

//-------------------------------------------------
//  databoard_4105_device - constructor
//-------------------------------------------------

databoard_4105_device::databoard_4105_device(const machine_config &mconfig, device_type type, const char *tag, device_t *owner, uint32_t clock) :
	device_t(mconfig, type, tag, owner, clock),
	nscsi_device_interface(mconfig, *this),
	device_abcbus_card_interface(mconfig, *this),
	m_1e(*this, "1E"),
	m_5e(*this, "5E"),
	m_cs(false),
	m_data_out(0),
	m_dma(0),
	m_req(false),
	m_drq(false),
	m_pren(1),
	m_prac(1),
	m_trrq(1)
{
}

databoard_4105_device::databoard_4105_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock) :
	databoard_4105_device(mconfig, DATABOARD_4105, tag, owner, clock)
{
}

databoard_4105_00_device::databoard_4105_00_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock) :
	databoard_4105_device(mconfig, DATABOARD_4105_00, tag, owner, clock)
{
}


//-------------------------------------------------
//  device_start - device-specific startup
//-------------------------------------------------

void databoard_4105_device::device_start()
{
	// state saving
	save_item(NAME(m_cs));
	save_item(NAME(m_data_out));
	save_item(NAME(m_dma));
	save_item(NAME(m_req));
	save_item(NAME(m_drq));
	save_item(NAME(m_pren));
	save_item(NAME(m_prac));
	save_item(NAME(m_trrq));
}


//-------------------------------------------------
//  device_reset - device-specific reset
//-------------------------------------------------

void databoard_4105_device::device_reset()
{
	m_cs = false;

	internal_reset();
}


void databoard_4105_device::internal_reset()
{
	write_dma_register(0);

	m_data_out = 0;

	m_scsi_bus->ctrl_w(m_scsi_refid, 0, S_SEL);

	m_scsi_bus->ctrl_w(m_scsi_refid, S_RST, S_RST);
	m_scsi_bus->ctrl_w(m_scsi_refid, 0, S_RST);

	m_scsi_bus->ctrl_wait(m_scsi_refid, S_BSY|S_REQ|S_CTL|S_MSG|S_INP, S_ALL);
}


//-------------------------------------------------
//  drq_phase - bus phases which raise a request
//-------------------------------------------------

bool databoard_4105_device::drq_phase() const
{
	// status phase, or data phase in CPU mode
	return (m_scsi_bus->ctrl_r() & S_CTL) ? (m_scsi_bus->ctrl_r() & S_INP) : !DMA_O2;
}

bool databoard_4105_00_device::drq_phase() const
{
	// 4105-00 does not have the LS00 at 4A, which adds the data phase in CPU mode
	return (m_scsi_bus->ctrl_r() & S_CTL) && (m_scsi_bus->ctrl_r() & S_INP);
}


//-------------------------------------------------
//  drq_status - DMA request bit in the status
//-------------------------------------------------

bool databoard_4105_device::drq_status() const
{
	return m_drq;
}

bool databoard_4105_00_device::drq_status() const
{
	// not gated by REQ
	return drq_phase();
}


void databoard_4105_device::update_dma()
{
	// TRRQ
	bool req = (m_scsi_bus->ctrl_r() & S_REQ) && !m_req;
	bool cd = m_scsi_bus->ctrl_r() & S_CTL;
	m_trrq = !(req && !cd);
	if (DMA_O2)
	{
		if (m_prac && !m_trrq)
		{
			// set REQ FF
			m_req = 1;

			update_ack();

			req = (m_scsi_bus->ctrl_r() & S_REQ) && !m_req;
			m_trrq = !(req && !cd);
		}
	}
	m_slot->trrq_w(DMA_O2 ? m_trrq : 1);

	// DRQ
	m_drq = drq_phase() && req;

	// IRQ
	m_slot->irq_w(!((DMA_O1 && m_drq) || (DMA_O3 && !DMA_O2)));
}


void databoard_4105_device::update_ack()
{
	m_scsi_bus->ctrl_w(m_scsi_refid, (m_scsi_bus->ctrl_r() & S_REQ && (m_scsi_bus->ctrl_r() & S_MSG || m_req)) ? S_ACK : 0, S_ACK);
}


void databoard_4105_device::write_dma_register(uint8_t data)
{
	/*

	    bit     description

	    0
	    1
	    2
	    3
	    4
	    5       CPU mode interrupt
	    6       DMA/CPU mode (1=DMA, 0=CPU)
	    7       DMA request interrupt enable

	*/

	m_dma = BIT(data, 5) << 2 | BIT(data, 6) << 1 | BIT(data, 7);
	if (LOG) logerror("%s DMA O1 %u O2 %u O3 %u\n", machine().describe_context(), DMA_O1, DMA_O2, DMA_O3);

	// PREN
	m_pren = !DMA_O2;
	m_slot->pren_w(m_pren);

	update_dma();
}


void databoard_4105_device::write_sasi_data(uint8_t data)
{
	m_data_out = data;

	if (!(m_scsi_bus->ctrl_r() & S_INP))
	{
		m_scsi_bus->data_w(m_scsi_refid, data);
	}

	// clock REQ FF
	m_req = m_scsi_bus->ctrl_r() & S_REQ;

	update_ack();
	update_dma();
}

void databoard_4105_device::scsi_ctrl_changed()
{
	if (m_scsi_bus->ctrl_r() & S_BSY)
		m_scsi_bus->ctrl_w(m_scsi_refid, 0, S_SEL);

	if (!(m_scsi_bus->ctrl_r() & S_REQ))
		// reset REQ FF
		m_req = 0;

	if (m_scsi_bus->ctrl_r() & S_INP)
		m_scsi_bus->data_w(m_scsi_refid, 0);
	else
		m_scsi_bus->data_w(m_scsi_refid, m_data_out);

	update_ack();
	update_dma();
}


//-------------------------------------------------
//  abcbus_cs -
//-------------------------------------------------

void databoard_4105_device::abcbus_cs(uint8_t data)
{
	// DM8131 only compares D0-D5
	m_cs = ((data & 0x3f) == m_5e->read());
}


//-------------------------------------------------
//  abcbus_csb -
//-------------------------------------------------

int databoard_4105_device::abcbus_csb()
{
	return !m_cs;
}


//-------------------------------------------------
//  abcbus_stat -
//-------------------------------------------------

uint8_t databoard_4105_device::abcbus_stat()
{
	uint8_t data = 0xff;

	if (m_cs)
	{
		/*

		    bit     description

		    0       REQ
		    1       C/D
		    2       BSY
		    3       I/O
		    4       0
		    5       DMA !O3
		    6       PREN
		    7       DMA request

		*/

		data = m_scsi_bus->ctrl_r() & S_REQ && !m_req;
		data |= m_scsi_bus->ctrl_r() & S_CTL ? 0 : 2;
		data |= m_scsi_bus->ctrl_r() & S_BSY ? 4 : 0;
		data |= m_scsi_bus->ctrl_r() & S_INP ? 0 : 8;

		data |= !DMA_O3 << 5;
		data |= !m_pren << 6;
		data |= !drq_status() << 7;
	}

	return data;
}


//-------------------------------------------------
//  abcbus_inp -
//-------------------------------------------------

uint8_t databoard_4105_device::abcbus_inp(offs_t offset)
{
	uint8_t data = 0xff;

	if (m_cs)
	{
		if (m_scsi_bus->ctrl_r() & S_BSY)
		{
			data = m_scsi_bus->data_r();
		}
		else
		{
			data = m_1e->read();
		}

		if (!machine().side_effects_disabled())
		{
			// clock REQ FF
			m_req = m_scsi_bus->ctrl_r() & S_REQ;

			update_ack();
			update_dma();

			if (LOG) logerror("%s INP %02x\n", machine().describe_context(), data);
		}
	}

	return data;
}


//-------------------------------------------------
//  abcbus_utp -
//-------------------------------------------------

void databoard_4105_device::abcbus_out(offs_t offset, uint8_t data)
{
	if (m_cs)
	{
		if (LOG) logerror("%s OUT %02x\n", machine().describe_context(), data);

		write_sasi_data(data);
	}
}


//-------------------------------------------------
//  abcbus_c1 -
//-------------------------------------------------

void databoard_4105_device::abcbus_c1(uint8_t data)
{
	if (m_cs)
	{
		if (LOG) logerror("%s SELECT\n", machine().describe_context());

		m_scsi_bus->ctrl_w(m_scsi_refid, S_SEL, S_SEL);
	}
}


//-------------------------------------------------
//  abcbus_c3 -
//-------------------------------------------------

void databoard_4105_device::abcbus_c3(uint8_t data)
{
	if (m_cs)
	{
		if (LOG) logerror("%s RESET\n", machine().describe_context());

		internal_reset();
	}
}


//-------------------------------------------------
//  abcbus_c4 -
//-------------------------------------------------

void databoard_4105_device::abcbus_c4(uint8_t data)
{
	if (m_cs)
	{
		if (LOG) logerror("%s DMA %02x\n", machine().describe_context(), data);

		write_dma_register(data);
	}
}


//-------------------------------------------------
//  abcbus_tren -
//-------------------------------------------------

uint8_t databoard_4105_device::abcbus_tren()
{
	uint8_t data = 0xff;

	if (DMA_O2)
	{
		if (m_scsi_bus->ctrl_r() & S_BSY)
		{
			data = m_scsi_bus->data_r();
		}

		if (!machine().side_effects_disabled())
		{
			// clock REQ FF
			m_req = m_scsi_bus->ctrl_r() & S_REQ;

			update_ack();
			update_dma();

			if (LOG) logerror("%s TREN R %02x\n", machine().describe_context(), data);
		}
	}

	return data;
}


//-------------------------------------------------
//  abcbus_tren -
//-------------------------------------------------

void databoard_4105_device::abcbus_tren(uint8_t data)
{
	if (DMA_O2)
	{
		if (LOG) logerror("%s TREN W %02x\n", machine().describe_context(), data);

		write_sasi_data(data);
	}
}


//-------------------------------------------------
//  abcbus_prac -
//-------------------------------------------------

void databoard_4105_device::abcbus_prac(int state)
{
	if (LOG) logerror("%s PRAC %u\n", machine().describe_context(), state);

	m_prac = state;

	update_dma();
}
