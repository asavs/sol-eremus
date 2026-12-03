"""Bundled free substitutes for the Windows fonts the original client names."""

from pathlib import Path
import shutil

ROOT = Path(__file__).resolve().parents[2]
FONTS = ROOT / "assets" / "fonts"

FAMILIES = {
    "liberation-sans": {"licence": "LICENSE", "family": "liberation-sans.hzt",
                        "regular": "LiberationSans-Regular.ttf", "bold": "LiberationSans-Bold.ttf"},
    "nanum-gothic": {"licence": "OFL.txt", "family": "nanum-gothic.hzt",
                     "regular": "NanumGothic-Regular.ttf", "bold": "NanumGothic-Bold.ttf"},
}

SUBSTITUTES = {
    "arial": ("liberation-sans", None),
    "arial black": ("liberation-sans", "bold"),
    "gulim": ("nanum-gothic", None),
    "굴림": ("nanum-gothic", None),
}


def resolve(name, bold=False):
    """Asset-root-relative path of the bundled face that stands in for a client font name."""
    try:
        family, weight = SUBSTITUTES[name.strip().casefold()]
    except KeyError:
        raise ValueError(f"no bundled substitute for font {name!r}") from None
    return f"fonts/{family}/{FAMILIES[family][weight or ('bold' if bold else 'regular')]}"


def stage_fonts(assets):
    """Copy every substitute face, its family manifest and its licence into a project's asset root."""
    for family, files in FAMILIES.items():
        target = assets / "fonts" / family
        target.mkdir(parents=True, exist_ok=True)
        for name in files.values():
            shutil.copyfile(FONTS / family / name, target / name)
