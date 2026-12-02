#!/usr/bin/env python3
"""Builds a tiny Game Boy ROM for testing EmuStation without any commercial or third-party game.

    python3 tools/make_test_rom.py out.gb

What it does (enough to exercise launch, video, input, battery saves and save states):
  - scrolls a checkerboard to the right every frame (proves video is updating)
  - D-pad scrolls faster / vertically (proves input reaches the core)
  - holding A inverts the palette, holding B shows a darker palette
  - increments a byte in cartridge RAM every frame (MBC1+RAM+BATTERY, so a .srm is written)

Hand-assembled SM83 code; the header's logo area is left blank (Gambatte without a boot ROM
does not check it).
"""
import sys


class Asm:
    def __init__(self, origin):
        self.origin = origin
        self.code = bytearray()
        self.labels = {}
        self.fixups = []  # (offset, label) for jr

    def pc(self):
        return self.origin + len(self.code)

    def label(self, name):
        self.labels[name] = self.pc()

    def b(self, *bs):
        self.code += bytes(bs)

    def jr(self, opcode, name):
        self.b(opcode, 0)
        self.fixups.append((len(self.code) - 1, name))

    def resolve(self):
        for off, name in self.fixups:
            rel = self.labels[name] - (self.origin + off + 1)
            assert -128 <= rel <= 127, name
            self.code[off] = rel & 0xFF
        return bytes(self.code)


JR, JR_Z, JR_NZ = 0x18, 0x28, 0x20


def lo(v): return v & 0xFF
def hi(v): return (v >> 8) & 0xFF


def build():
    rom = bytearray(32 * 1024)
    tiles_at, map_at = 0x1000, 0x1100

    a = Asm(0x150)
    a.b(0xF3)                                   # di
    a.b(0x31, 0xFE, 0xFF)                       # ld sp,$FFFE
    a.b(0x3E, 0x0A, 0xEA, 0x00, 0x00)           # ld a,$0A ; ld ($0000),a  -> enable cart RAM
    a.label("vbl0")
    a.b(0xF0, 0x44, 0xFE, 0x90)                 # ldh a,(LY) ; cp 144
    a.jr(JR_NZ, "vbl0")
    a.b(0xAF, 0xE0, 0x40)                       # xor a ; ldh (LCDC),a   -> LCD off
    # copy 48 bytes of tiles to $8000
    a.b(0x11, lo(tiles_at), hi(tiles_at))       # ld de,tiles
    a.b(0x21, 0x00, 0x80)                       # ld hl,$8000
    a.b(0x01, 48, 0)                            # ld bc,48
    a.label("cpt")
    a.b(0x1A, 0x22, 0x13, 0x0B, 0x78, 0xB1)     # ld a,(de); ld (hl+),a; inc de; dec bc; ld a,b; or c
    a.jr(JR_NZ, "cpt")
    # copy 1024-byte map to $9800
    a.b(0x11, lo(map_at), hi(map_at))
    a.b(0x21, 0x00, 0x98)
    a.b(0x01, 0x00, 0x04)
    a.label("cpm")
    a.b(0x1A, 0x22, 0x13, 0x0B, 0x78, 0xB1)
    a.jr(JR_NZ, "cpm")
    a.b(0x3E, 0xE4, 0xE0, 0x47)                 # ld a,$E4 ; ldh (BGP),a
    a.b(0x3E, 0x91, 0xE0, 0x40)                 # ld a,$91 ; ldh (LCDC),a -> LCD on, BG on

    a.label("loop")
    a.label("vbl")
    a.b(0xF0, 0x44, 0xFE, 0x90)
    a.jr(JR_NZ, "vbl")
    # d-pad -> b (bit0 right, 1 left, 2 up, 3 down; 1 = pressed)
    a.b(0x3E, 0x20, 0xE0, 0x00, 0xF0, 0x00, 0xF0, 0x00, 0x2F, 0xE6, 0x0F, 0x47)
    # scx: +1 every frame, +2 more for right, -3 for left
    a.b(0xF0, 0x43, 0x3C, 0x4F)                 # ldh a,(SCX); inc a; ld c,a
    a.b(0xCB, 0x40); a.jr(JR_Z, "n1"); a.b(0x0C, 0x0C)
    a.label("n1")
    a.b(0xCB, 0x48); a.jr(JR_Z, "n2"); a.b(0x0D, 0x0D, 0x0D, 0x0D)
    a.label("n2")
    a.b(0x79, 0xE0, 0x43)                       # ld a,c ; ldh (SCX),a
    a.b(0xF0, 0x42, 0x4F)                       # ldh a,(SCY); ld c,a
    a.b(0xCB, 0x50); a.jr(JR_Z, "n3"); a.b(0x0D, 0x0D)
    a.label("n3")
    a.b(0xCB, 0x58); a.jr(JR_Z, "n4"); a.b(0x0C, 0x0C)
    a.label("n4")
    a.b(0x79, 0xE0, 0x42)
    # buttons -> palette (bit0 A, bit1 B)
    a.b(0x3E, 0x10, 0xE0, 0x00, 0xF0, 0x00, 0xF0, 0x00, 0x2F, 0xE6, 0x0F, 0x47)
    a.b(0x3E, 0xE4)                             # default palette
    a.b(0xCB, 0x40); a.jr(JR_Z, "p1"); a.b(0x3E, 0x1B)   # A: inverted
    a.label("p1")
    a.b(0xCB, 0x48); a.jr(JR_Z, "p2"); a.b(0x3E, 0xFF)   # B: dark
    a.label("p2")
    a.b(0xE0, 0x47)
    # battery RAM frame counter
    a.b(0x21, 0x00, 0xA0, 0x34)                 # ld hl,$A000 ; inc (hl)
    a.label("w2")
    a.b(0xF0, 0x44, 0xFE, 0x90)
    a.jr(JR_Z, "w2")
    a.jr(JR, "loop")
    code = a.resolve()
    rom[0x150:0x150 + len(code)] = code

    # entry point
    rom[0x100:0x104] = bytes([0x00, 0xC3, 0x50, 0x01])   # nop ; jp $0150
    title = b"EMUSTATIONTEST"
    rom[0x134:0x134 + len(title)] = title
    rom[0x147] = 0x03   # MBC1 + RAM + BATTERY
    rom[0x148] = 0x00   # 32 KiB
    rom[0x149] = 0x02   # 8 KiB RAM
    rom[0x14A] = 0x01   # non-Japanese
    chk = 0
    for i in range(0x134, 0x14D):
        chk = (chk - rom[i] - 1) & 0xFF
    rom[0x14D] = chk

    # tiles: 0 blank, 1 light checker, 2 dark solid with border
    tile1 = bytes([0xAA, 0x00, 0x55, 0x00] * 4)
    tile2 = bytes([0xFF, 0xFF] + [0x81, 0xFF] * 6 + [0xFF, 0xFF])
    rom[tiles_at:tiles_at + 48] = bytes(16) + tile1 + tile2
    rom[map_at:map_at + 1024] = bytes(1 + (((i >> 5) + i) & 1) for i in range(1024))

    g = sum(rom) - rom[0x14E] - rom[0x14F]
    rom[0x14E], rom[0x14F] = hi(g), lo(g)
    return bytes(rom)


if __name__ == "__main__":
    out = sys.argv[1] if len(sys.argv) > 1 else "emustation_test.gb"
    with open(out, "wb") as f:
        f.write(build())
    print("wrote", out)
