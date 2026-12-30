import struct
import sys
from pathlib import Path


def main(src: str, dst: str) -> None:
    png = Path(src).read_bytes()
    assert png[:8] == bytes([0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A]), "not a PNG"

    # A single 256x256 entry.  Windows stores a 256px icon as an embedded PNG and
    # marks its width/height bytes as 0 in the directory.
    entry = struct.pack(
        "<BBBBHHII",
        0, 0, 0, 1, 32, 1, len(png), 22,
    )
    out = struct.pack("<HHH", 0, 1, 1) + entry + png
    Path(dst).write_bytes(out)


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
