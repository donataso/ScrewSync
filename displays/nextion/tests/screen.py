from pathlib import Path

from nxwright.testing import SourceFolderRunner

SCREEN = SourceFolderRunner(Path(__file__).resolve().parent.parent / "5in")


def run(events, values, text=None, page="page0"):
    return SCREEN.run(page, [tuple(e.split(".")) for e in events], {"tmJog.en": 0, **values}, text=text,
                      blank_fields=True)


def commands(values):
    """The command lines sent, each from its 7C lead to its FF FF FF end."""
    lines = []
    for kind, arg in values.get("sent", []):
        if kind == "printh" and arg == "7C":
            lines.append("")
        elif kind != "printh":
            lines[-1] += kind
    return lines
