#!/usr/bin/env python3
"""Normalize PS4 package artwork to OpenOrbis' required PNG format."""
from pathlib import Path
import sys
from PIL import Image

def normalize(path: Path, size: tuple[int, int]) -> None:
    if not path.is_file():
        raise SystemExit(f"Missing required image: {path}")
    # Ubuntu's distro Pillow may predate Image.Resampling (introduced in 9.1).
    # Keep compatibility with both older and newer Pillow releases.
    lanczos = getattr(getattr(Image, "Resampling", Image), "LANCZOS")
    with Image.open(path) as source:
        image = source.convert("RGB")
        if image.size != size:
            image = image.resize(size, lanczos)
        image.save(path, format="PNG", optimize=True)
    with Image.open(path) as check:
        if check.size != size or check.mode != "RGB" or check.format != "PNG":
            raise SystemExit(f"Artwork validation failed: {path}: {check.size}, {check.mode}, {check.format}")
    print(f"Validated {path}: {size[0]}x{size[1]} RGB PNG")

def main() -> None:
    if len(sys.argv) != 2:
        raise SystemExit("usage: prepare_assets.py <staging-directory>")
    root = Path(sys.argv[1])
    normalize(root / "sce_sys" / "icon0.png", (512, 512))
    normalize(root / "sce_sys" / "pic0.png", (1920, 1080))

if __name__ == "__main__":
    main()
