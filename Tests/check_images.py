"""Check image equivalence, vectors, and compiled HID and CDC USB descriptors."""

from pathlib import Path
import struct

FLASH = 0x08000000
FLASH_SIZE = 128 * 1024
ROOT = Path(__file__).resolve().parents[1]


def read_hex(path, entry):
    output = bytearray()
    upper = 0
    eof = False
    for line in path.read_text(encoding="ascii").splitlines():
        assert line.startswith(":") and not eof
        record = bytes.fromhex(line[1:])
        count, address, kind = struct.unpack_from(">BHB", record)
        data = record[4:-1]
        assert count == len(data) and sum(record) % 256 == 0
        if kind == 0:
            assert upper + address == FLASH + len(output)
            output.extend(data)
        elif kind == 1:
            assert count == 0 and address == 0
            eof = True
        elif kind == 4:
            assert count == 2 and address == 0
            upper = int.from_bytes(data, "big") << 16
        elif kind == 5:
            assert count == 4 and address == 0 and int.from_bytes(data, "big") == entry
        else:
            raise AssertionError(f"Unexpected HEX record type {kind}")
    assert eof
    return output


def check_elf(elf, image, is_demo):
    ident, mode, machine, _, entry, phoff, shoff, _, _, phsize, phcount, shsize, shcount, _ = (
        struct.unpack_from("<16sHHIIIIIHHHHHH", elf)
    )
    assert ident[:7] == b"\x7fELF\x01\x01\x01" and (mode, machine) == (2, 40)
    assert phsize == 32 and shsize == 40
    load = []
    for index in range(phcount):
        kind, offset, virtual, physical, size, _, _, _ = struct.unpack_from("<8I", elf, phoff + phsize * index)
        if kind == 1 and size:
            load.append((physical, elf[offset:offset + size]))
    assert load == [(FLASH, image)]

    sections = [struct.unpack_from("<10I", elf, shoff + shsize * i) for i in range(shcount)]
    symbol_table = next(section for section in sections if section[1] == 2)
    strings = sections[symbol_table[6]]
    names = elf[strings[4]:strings[4] + strings[5]]
    symbols = {}
    for offset in range(symbol_table[4], symbol_table[4] + symbol_table[5], symbol_table[9]):
        name, address, size, info, _, section = struct.unpack_from("<IIIBBH", elf, offset)
        if name and section:
            label = names[name:names.index(0, name)].decode("ascii")
            symbols[label] = (address, size, info, section)

    def symbol_data(label):
        address, size, _, index = symbols[label]
        section = sections[index]
        offset = address - section[3] + section[4]
        assert 0 <= address - section[3] <= section[5] - size
        return elf[offset:offset + size]

    stack, reset = struct.unpack_from("<II", image)
    assert 0x24000000 < stack <= 0x24080000 and stack % 8 == 0
    assert reset == symbols["Reset_Handler"][0] and reset % 2 == 1
    for slot, name in ((15, "SysTick_Handler"), (117, "OTG_FS_IRQHandler")):
        assert struct.unpack_from("<I", image, slot * 4)[0] == symbols[name][0]
        assert FLASH <= symbols[name][0] < FLASH + len(image)
    if is_demo:
        assert "g_sbus_diagnostic" not in symbols
    else:
        assert struct.unpack_from("<I", image, 54 * 4)[0] == symbols["USART2_IRQHandler"][0]
        assert "g_sbus_diagnostic" in symbols

    report = symbol_data("report_descriptor")[:-3]
    assert report == bytes.fromhex(
        "05 01 09 04 A1 01 09 30 09 31 09 32 09 35 09 33 09 34 "
        "16 00 80 26 FF 7F 75 10 95 06 81 02 "
        "05 09 19 01 29 20 15 00 25 01 75 01 95 20 81 02 C0"
    )
    config = symbol_data("config_descriptor")
    assert symbol_data("device_descriptor")[:18] == bytes.fromhex(
        "12 01 00 02 00 00 00 40 09 12 01 00 00 01 01 02 03 01"
    )
    assert config[0:9] == bytes.fromhex("09 02 22 00 01 01 00 80 32")
    assert config[9:18] == bytes.fromhex("09 04 00 00 01 03 00 00 00")
    assert config[18:27] == bytes((9, 0x21, 0x11, 1, 0, 1, 0x22, len(report), 0))
    assert config[27:34] == bytes.fromhex("07 05 81 03 10 00 01")
    if is_demo:
        assert "cdc_device_descriptor" not in symbols
    else:
        assert symbol_data("cdc_device_descriptor")[:18] == bytes.fromhex(
            "12 01 00 02 02 02 00 40 09 12 02 00 00 01 01 02 03 01"
        )
        assert symbol_data("cdc_config_descriptor")[:67] == bytes.fromhex(
            "09 02 43 00 02 01 00 80 32 "
            "09 04 00 00 01 02 02 01 00 05 24 00 10 01 05 24 01 00 01 "
            "04 24 02 02 05 24 06 00 01 07 05 82 03 10 00 10 "
            "09 04 01 00 02 0A 00 00 00 07 05 01 02 40 00 00 07 05 81 02 40 00 00"
        )
    return entry


def verify_firmware(stem, is_demo):
    image = stem.with_suffix(".bin").read_bytes()
    assert 0 < len(image) <= FLASH_SIZE
    entry = check_elf(stem.with_suffix(".elf").read_bytes(), image, is_demo)
    assert read_hex(stem.with_suffix(".hex"), entry) == image
    classes = "HID" if is_demo else "HID/CDC"
    print(f"{stem.name}: {len(image)} bytes at 0x{FLASH:08X}, ELF/HEX/BIN and {classes} descriptors match")


if __name__ == "__main__":
    for name in ("sbus_joystick", "usb_demo"):
        verify_firmware(ROOT / "Firmware" / name, name == "usb_demo")
