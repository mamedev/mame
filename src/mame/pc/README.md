# **src/mame/pc**

Generic folder with MAME drivers for IBM PC, PC compatibles, or PC-based arcade hardware.

## POST error codes

ISA debug port $80, `wpiset 0x80,1,w,1,{printf "%02x",wpdata;g}`.
- [Phoenix BIOS enum in pcipc](pcipc.cpp#L100)
- [Phoenix v4.0 BIOS enum in pcipc](pcipc.cpp#L223)
- [Award BIOS enum in pcipc](pcipc.cpp#L395)

### Quadtel BIOS

| code | meaning |
|-|-|
| 02 | Flag test |
| 04 | Register test |
| 06 | System hardware initialization |
| 08 | Initialize chip set registers |
| 0A | BIOS ROM checksum |
| 0C | DMA page register test |
| 0E | 8254 timer test |
| 10 | 8254 timer initialization |
| 12 | 8237 DMA controller test |
| 14 | 8237 DMA initialization |
| 16 | Initialize 8259/Reset coprocessor |
| 18 | 8259 interrupt controller test |
| 1A | Memory refresh test |
| 1C | Base 64(0?)KB address test |
| 1E | Base 64(0?)KB memory test |
| 20 | Base 64(0?)KB test (upper 16 bits) |
| 22 | 8742 Keyboard self test |
| 24 | MC146818 CMOS test |
| 26 | Start first protected mode test |
| 28 | Memory Sizing test |
| 2A | Autosize memory chips |
| 2C | Chip interleave enable test |
| 2E | First protected mode test exit |
| 30 | Unexpected shutdown |
| 32 | System board memory size |
| 34 | Relocate shadow RAM if configured |
| 36 | Configure EMS system |
| 38 | Configure wait states |

## Troubleshooting

### Motherboard

- Booting in Award BootBlock: implement shadow RAM;
- "Unknown" CPU reported in POST info messages: Phoenix BIOSes (at least) r/w that info thru CMOS;
- DOS (up to Win98) startup stuck while looping around on clearly incorrect conventional memory opcodes: fix A20, chipset possibly has fast A20 mechanism at I/O $92;
- Running awfully slow with moderate CPU clocks: don't use `DERIVED_CLOCK` with PIT;
- DMA16 diagnose test fails for Sound Blaster 16 mounted thru `-isaN sb16_lle`: check that chipset r/w high byte properly in channels, like this [PR patch](https://github.com/mamedev/mame/pull/16542/changes);
- "Floppy disk error(80)" or problems with secondary IDE at POST: check that chipset and/or Super I/O used don't clash mapping at $3f0-$3f7;

### PCI

- PCI targets with OHCI (and probably EHCI) may crash at startup: implement USB chipset, requires relocatable BAR that will default to RAM $0 if not implemented properly;
- Award System Config shows N/A for PCI card IRQs: check PCI config space numbering, use cards with confirmed good line/pin setup;
- Early PCI hosts make no dword access to PCI config space, ISA video card works but PCI don't: check that
it r/w at $c000 then implement [Configuration Space Access Mechanism 2](https://wiki.osdev.org/PCI#Configuration_Space_Access_Mechanism_#2) if it does;

### VGA

- Virtual Pool draws garbage when selecting a VESA driver: implement `unchained_mem_r/_w` on top of
a working linear banking (Scitech Doctor tests, sc2000, Scorched Earth);
