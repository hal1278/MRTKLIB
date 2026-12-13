#!/usr/bin/env python3
"""conf2toml.py — Convert MRTKLIB legacy .conf files to TOML format.

Usage:
    python conf2toml.py input.conf [-o output.toml]
    python conf2toml.py conf/claslib/*.conf          # batch mode

If -o is not given, writes to input_stem.toml alongside the input file.
Keep config_options.py and config_options.toml alongside this script.
"""

from __future__ import annotations

import argparse
import re
import sys
from collections import OrderedDict
from pathlib import Path
from typing import Any

if __package__:
    from .config_options import enum_values, load_options
else:
    from config_options import enum_values, load_options


def _conversion_tables():
    data = load_options()
    mapping = {}
    enums = {}
    for name, opt in data["option"].items():
        section, key = opt["path"].rsplit(".", 1)
        kind = opt.get("convert", opt["type"])
        mapping[name] = (section, key, kind)
        enum = opt.get("convert_enum", opt.get("enum"))
        if kind in ("enum", "bool") and enum:
            enums[name] = enum_values(data, opt, enum)

    for alias, name in data["legacy_alias"].items():
        mapping[alias] = mapping[name]
        if name in enums:
            enums[alias] = enums[name]
    return mapping, enums


_LEGACY_MAP, _ENUMS = _conversion_tables()

# Unlisted stream numbers and fields were also accepted by the original converter.
STREAM_KEY_RE = re.compile(
    r"^(inpstr|outstr|logstr)(\d+)-(type|path|format|nmeareq|nmealat|nmealon|nmeahgt)$"
)


def _resolve_enum(key: str, raw: str) -> str:
    """If raw is a bare integer and key has an enum def, resolve to string name."""
    if key not in _ENUMS:
        return raw
    try:
        ival = int(raw)
    except ValueError:
        return raw
    return _ENUMS[key].get(ival, raw)


def convert_value(raw: str, vtype: str, legacy_key: str = "") -> Any:
    """Convert a raw conf value string to a Python/TOML-compatible value."""
    raw = raw.strip()
    if vtype == "nmeareq":
        # Retain the existing boolean conversion for the three-state receiver option.
        return raw.lower() in ("on", "1")
    if vtype == "stream_type" and raw.lower() == "off":
        return "off"
    if vtype == "bool":
        # Resolve numeric enum values first
        resolved = _resolve_enum(legacy_key, raw) if legacy_key else raw
        if resolved.lower() in ("on", "1", "true"):
            return True
        if resolved.lower() in ("off", "0", "false"):
            return False
        return raw
    if vtype == "int":
        try:
            return int(raw)
        except ValueError:
            return raw
    if vtype == "float":
        try:
            return float(raw)
        except ValueError:
            return raw
    if vtype == "siglist":
        # Comma-separated signal codes → list of strings
        parts = [s.strip() for s in raw.split(",") if s.strip()]
        return parts if parts else []
    if vtype == "strlist":
        # Space-separated tokens (e.g. "G01 G02 +E05") → list of strings
        return raw.split()
    if vtype == "snr":
        parts = [s.strip() for s in raw.split(",") if s.strip()]
        return [float(x) if "." in x else int(x) for x in parts]
    if vtype == "navsys":
        try:
            val = int(raw)
        except ValueError:
            return raw
        # Convert bitmask to list of constellation names
        names = [
            (1, "GPS"),
            (2, "SBAS"),
            (4, "GLONASS"),
            (8, "Galileo"),
            (16, "QZSS"),
            (32, "BeiDou"),
            (64, "NavIC"),
        ]
        return [name for bit, name in names if val & bit]
    if vtype == "enum":
        # Resolve pure-integer values to their string names
        resolved = _resolve_enum(legacy_key, raw) if legacy_key else raw
        return resolved
    # str
    return raw


# ═══════════════════════════════════════════════════════════════════════════════
# TOML writer
# ═══════════════════════════════════════════════════════════════════════════════


def _toml_value(val: Any) -> str:
    """Format a Python value as a TOML value string."""
    if isinstance(val, bool):
        return "true" if val else "false"
    if isinstance(val, int):
        return str(val)
    if isinstance(val, float):
        # Use scientific notation for very small numbers
        if val != 0.0 and abs(val) < 0.001:
            return f"{val:.2e}"
        # Avoid unnecessary trailing zeros but keep at least one decimal
        s = f"{val:.15g}"
        if "." not in s and "e" not in s.lower():
            s += ".0"
        return s
    if isinstance(val, list):
        items = ", ".join(_toml_value(v) for v in val)
        return f"[{items}]"
    # String — quote it
    return f'"{val}"'


def write_toml(sections: dict[str, OrderedDict], out_path: Path, source_name: str = "") -> None:
    """Write a nested section dict as a TOML file."""
    lines: list[str] = []
    lines.append("# MRTKLIB Configuration (TOML v1.0.0)")
    if source_name:
        lines.append(f"# Converted from: {source_name}")
    lines.append("")

    # Stream and console sections follow the input order, after regular options.
    seen_sections = list(
        dict.fromkeys(
            sec
            for sec, _, _ in _LEGACY_MAP.values()
            if sec != "console" and not sec.startswith("streams.")
        )
    )
    for sec in sections:
        if sec not in seen_sections:
            seen_sections.append(sec)

    for section in seen_sections:
        if section not in sections:
            continue
        items = sections[section]
        if not items:
            continue

        lines.append(f"[{section}]")
        for key, (val, comment) in items.items():
            val_str = _toml_value(val)
            line = f"{key} = {val_str}"
            if comment:
                line += f"  # {comment}"
            lines.append(line)
        lines.append("")

    out_path.write_text("\n".join(lines) + "\n", encoding="utf-8")


# ═══════════════════════════════════════════════════════════════════════════════
# Parser
# ═══════════════════════════════════════════════════════════════════════════════


def parse_conf(path: Path) -> dict[str, OrderedDict]:
    """Parse a .conf file and return TOML sections dict.

    Returns: {section_name: OrderedDict{key: (value, comment)}}
    """
    sections: dict[str, OrderedDict] = {}

    def _ensure_section(sec: str) -> OrderedDict:
        if sec not in sections:
            sections[sec] = OrderedDict()
        return sections[sec]

    with open(path, "r", encoding="utf-8", errors="replace") as f:
        for line in f:
            line = line.rstrip("\n\r")

            # Strip inline comment (but preserve it for output)
            comment = ""
            m = re.match(r"^([^#]*?)\s*#\s*(.*)$", line)
            if m:
                line_data = m.group(1)
                comment = m.group(2).strip()
            else:
                line_data = line

            line_data = line_data.strip()
            if not line_data:
                continue

            # Parse key=value
            if "=" not in line_data:
                continue
            key, _, raw_val = line_data.partition("=")
            key = key.strip()
            raw_val = raw_val.strip()

            if key in _LEGACY_MAP:
                sec, tkey, vtype = _LEGACY_MAP[key]
            elif sm := STREAM_KEY_RE.match(key):
                prefix, idx, tkey = sm.groups()
                group = {"inpstr": "input", "outstr": "output", "logstr": "log"}[prefix]
                # Reuse the input names even for nonstandard field combinations.
                sec = _LEGACY_MAP.get(f"{prefix}{idx}-type", (f"streams.{group}.stream{idx}",))[0]
                vtype = _LEGACY_MAP[f"inpstr2-{tkey}"][2]
            else:
                sec, tkey, vtype = "unknown", key, "str"

            sect = _ensure_section(sec)
            if key == "stats-prndcb" and tkey in sect:
                continue
            sect[tkey] = (convert_value(raw_val, vtype, legacy_key=key), comment)

    return sections


# ═══════════════════════════════════════════════════════════════════════════════
# CLI
# ═══════════════════════════════════════════════════════════════════════════════


def convert_file(conf_path: Path, out_path: Path | None = None) -> Path:
    """Convert a single .conf file to .toml."""
    if out_path is None:
        out_path = conf_path.with_suffix(".toml")

    sections = parse_conf(conf_path)
    write_toml(sections, out_path, source_name=conf_path.name)
    return out_path


def main() -> int:
    """Convert the input files specified on the command line."""
    parser = argparse.ArgumentParser(
        description="Convert MRTKLIB legacy .conf files to TOML format."
    )
    parser.add_argument("input", nargs="+", type=Path, help=".conf file(s)")
    parser.add_argument(
        "-o", "--output", type=Path, default=None, help="output .toml file (single input only)"
    )
    args = parser.parse_args()

    if args.output and len(args.input) > 1:
        print("ERROR: -o can only be used with a single input file", file=sys.stderr)
        return 1

    for conf_path in args.input:
        if not conf_path.exists():
            print(f"ERROR: {conf_path} not found", file=sys.stderr)
            return 1

        out = convert_file(conf_path, args.output)
        print(f"  {conf_path} → {out}")

    return 0


if __name__ == "__main__":
    sys.exit(main())
