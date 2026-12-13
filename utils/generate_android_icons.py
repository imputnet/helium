#!/usr/bin/env python3
"""Generate Android launcher icon assets from Helium's canonical app icon."""

from pathlib import Path
from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
SOURCE = ROOT / "resources/branding/app_icon/raw.png"
OUTPUT = ROOT / "resources/android_icons"
BACKGROUND = (52, 80, 209)
SIZES = {
    "mdpi": 48,
    "hdpi": 72,
    "xhdpi": 96,
    "xxhdpi": 144,
    "xxxhdpi": 192,
}


def make_foreground(source):
    """Extract the white Helium mark as a transparent adaptive-icon layer."""
    pixels = source.convert("RGBA")
    output = Image.new("RGBA", pixels.size, (255, 255, 255, 0))
    src = pixels.load()
    dst = output.load()
    for row in range(pixels.height):
        for column in range(pixels.width):
            red, green, blue, original_alpha = src[column, row]
            # The source artwork uses a #3450D1 field and near-white artwork.
            coverage = max(0.0, min(1.0, (min(red, green, blue) - 52) / 199))
            alpha = round(coverage * original_alpha)
            dst[column, row] = (255, 255, 255, alpha)
    return output


def save_scaled(image, path, size):
    """Resize and save one icon resource at its Android density size."""
    path.parent.mkdir(parents=True, exist_ok=True)
    image.resize((size, size), Image.Resampling.LANCZOS).save(path, optimize=True)


def main():
    """Generate legacy, adaptive foreground, and adaptive background icons."""
    if not SOURCE.is_file():
        raise FileNotFoundError(f"Helium app icon source is missing: {SOURCE}")
    source = Image.open(SOURCE).convert("RGBA")
    if source.width != source.height:
        raise ValueError("The canonical Android app icon must be square.")

    foreground = make_foreground(source)
    background = Image.new("RGBA", source.size, (*BACKGROUND, 255))

    for density, size in SIZES.items():
        folder = OUTPUT / f"mipmap-{density}"
        save_scaled(source, folder / "app_icon.png", size)
        save_scaled(foreground, folder / "layered_app_icon.png", size)
        save_scaled(background, folder / "layered_app_icon_background.png", size)

    print(f"Generated Helium Android launcher icons in {OUTPUT}")


if __name__ == "__main__":
    main()
