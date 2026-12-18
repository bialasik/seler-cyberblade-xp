"""Wyodrębnia VBIOS z aktualizacji Tecry 8200 lub Satellite A20/A25.

Obsługiwane obrazy opisano w docs/17 i docs/18. Format bloków opisany w
https://github.com/LongSoft/ToshibaComExtractor/blob/master/comextract.c
"""
import argparse
from hashlib import sha256
from pathlib import Path


TECRA_ROM = "f9d186c218a3c223708ffdfa85c665cbcc8d22a6baa68c674370925715a86406"
SATELLITE_ROM = "d30eba423dd77f93f6a55326e08800b9685997808f7adb77fc5987780595c467"
# SHA-256 pliku COM -> rozmiar po dekompresji, początek VBIOS, SHA-256 ROM-u.
IMAGES = {
    "981946c8f2bd44a1eca055845884ab20a0b999237e78b75e3769681bd365a715":
        (0x80000, 0x40000, TECRA_ROM),       # 4820v16
    "4b82daf51778de8150cc1d2ee70a6baa149708fc4d21d12450dd230619fee614":
        (0x5A000, 0x40000, SATELLITE_ROM),   # 1a20v12
    "a7611d452e048ca788862f04c598de98becb4e03d34f1d5f90c28e0df9faedf9":
        (0x5B000, 0x41000, SATELLITE_ROM),   # 1a20v14
}


def decode_block(data, start, output):
    # Po znaczniku 01 są trzy bajty długości, drzewo prefiksowe i symbole.
    length = int.from_bytes(data[start + 1:start + 4], "big")
    cursor = (start + 4) * 8

    def bit():
        nonlocal cursor
        byte, shift = divmod(cursor, 8)
        cursor += 1
        return (data[byte] >> (7 - shift)) & 1

    def tree():
        if bit():
            return tree(), tree()
        return sum(bit() << i for i in reversed(range(8)))

    root = tree()
    for _ in range(length):
        symbol = root
        while isinstance(symbol, tuple):
            symbol = symbol[bit()]
        output.append(symbol)
    return (cursor + 7) // 8


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("com", type=Path)
    parser.add_argument("rom", type=Path, help="nowy plik w katalogu work/")
    args = parser.parse_args()
    with args.com.open("rb") as source:
        data = source.read(254765 + 1)
    image = IMAGES.get(sha256(data).hexdigest())
    if image is None:
        parser.error("Nieznany obraz COM. Obsługiwane pakiety to 4820v16, 1a20v12 i 1a20v14")
    size, offset, rom_hash = image

    system = bytearray()
    pos = 0x100
    while data[pos] == 1:
        pos = decode_block(data, pos, system)
    if pos != len(data) - 1 or data[pos] != 0 or len(system) != size:
        parser.error("Niepoprawny koniec obrazu systemowego")

    rom = system[offset:offset + 0xC000]
    if sha256(rom).hexdigest() != rom_hash:
        parser.error("Błąd dekodowania VBIOS")
    with args.rom.open("xb") as target:
        target.write(rom)
    print(f"{args.rom}  {len(rom)} B  SHA-256 {rom_hash}")


if __name__ == "__main__":
    main()
