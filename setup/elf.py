"""Reads the program files (ELF) that the GameCube and Wii U tools make."""
import collections, struct

Section = collections.namedtuple('Section', 'name kind flags address start size link')
Symbol = collections.namedtuple('Symbol', 'name address size kind section')
Relocation = collections.namedtuple('Relocation', 'at kind symbol target')  # A place that holds (a part of) target's address

DATA, SYMBOLS, RELOCATIONS = 1, 2, 4  # Kinds of sections
IN_MEMORY = 2  # A flag


class Elf:
    def __init__(self, path):
        self.bytes = path.read_bytes()
        table, = struct.unpack_from('>I', self.bytes, 32)
        count, names = struct.unpack_from('>HH', self.bytes, 48)
        raw = [struct.unpack_from('>10I', self.bytes, table + 40 * i) for i in range(count)]
        self.sections = [Section(self.text(raw[names][4] + s[0]), *s[1:7]) for s in raw]

        table = next(s for s in self.sections if s.kind == SYMBOLS)
        texts = self.sections[table.link].start
        self.symbols = []
        for at in range(table.start, table.start + table.size, 16):
            name, address, size, info, _, section = struct.unpack_from('>IIIBBH', self.bytes, at)
            self.symbols.append(Symbol(self.text(texts + name) if name else '', address, size, info & 15, section))

    def text(self, at):
        return self.bytes[at:self.bytes.index(b'\0', at)].decode()

    def contents(self, section):
        return self.bytes[section.start:section.start + section.size]

    def relocations(self):
        for s in self.sections:
            if s.kind != RELOCATIONS:
                continue
            for i in range(s.start, s.start + s.size, 12):
                at, info, extra = struct.unpack_from('>IIi', self.bytes, i)
                symbol = self.symbols[info >> 8]
                yield Relocation(at, info & 255, symbol, (symbol.address + extra) & 0xFFFFFFFF)
