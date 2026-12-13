"""Shared definitions for the C table generator, .conf converter and option reference."""

import tomllib
from pathlib import Path


def load_options():
    """Read the option catalog relative to the script, independent of the working directory."""
    with Path(__file__).with_suffix(".toml").open("rb") as source:
        return tomllib.load(source)


def enum_values(data, opt, name):
    """Get preferred output labels. Additional labels for the same ID are input aliases."""
    values = {}
    for entry in data["enum"][opt.get("table", "sysopts")][name].split(","):
        number, label = entry.split(":", 1)
        values.setdefault(int(number), label)
    return values
