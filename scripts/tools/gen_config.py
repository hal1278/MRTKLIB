#!/usr/bin/env python3
"""Generate the checked-in C option tables. Run with --check to detect drift."""

import argparse
import json
import re
import sys
from pathlib import Path

from config_options import load_options

ROOT = Path(__file__).resolve().parents[2]
HEADER = "/* Generated from scripts/tools/config_options.toml by scripts/tools/gen_config.py. */\n"
C_TABLES = {"sysopts": "src/pos/mrtk_options.c", "rcvopts": "apps/rtkrcv/rtkrcv.c"}


# opt_t.format describes C storage. The TOML list forms still use string buffers.
FORMATS = {
    "int": 0,
    "flag": 0,
    "navsys": 0,
    "float": 1,
    "str": 2,
    "strlist": 2,
    "siglist": 2,
    "snr": 2,
    "bool": 3,
    "enum": 3,
}


def bindings(table, path):
    """Check the literal opt_t initializers without building the library.

    Reject unfamiliar rows rather than silently skipping a binding. The pointer
    expression stays in C and plays no part in generating the tables.
    """
    source = (ROOT / path).read_text(encoding="utf-8")
    start = re.search(rf"\bopt_t\s+{table}\s*\[\s*\]\s*=\s*\{{", source)
    if not start:
        raise ValueError(f"cannot find {table} in {path}")
    body = source[start.end() :].split("};", 1)[0]
    body = re.sub(r"/\*.*?\*/", "", body, flags=re.S)
    result = {}
    for row in body.split("}"):
        row = row.strip().lstrip(",").strip()
        if not row:
            continue
        match = re.fullmatch(r'\{\s*"([^"]*)"\s*,\s*([0-3])\s*,\s*[^,]+,\s*(.+?)\s*', row, re.S)
        if not match:
            raise ValueError(f"{table}: unrecognized option initializer {row!r}")
        name, fmt, comment = match.groups()
        if name in result:
            raise ValueError(f"{table}: duplicate binding {name}")
        result[name] = (int(fmt), comment)
    if not result or next(reversed(result)) != "":
        raise ValueError(f"{table}: expected an empty name at the end")
    del result[""]
    return result


def validate(data):
    """Check both directions between TOML paths and the C storage bindings."""
    options = data["option"]
    paths = set(data["deprecated"])
    stream_types = {}
    remaining = {table: bindings(table, path) for table, path in C_TABLES.items()}
    for name, opt in options.items():
        section, key = opt["path"].rsplit(".", 1)
        for path in {opt["path"], section + "." + opt.get("c_key", key)}:
            if path in paths:
                raise ValueError(f"{name}: duplicate TOML path {path}")
            paths.add(path)
        if section.startswith("streams."):
            kind = opt.get("reference_type", opt["type"])
            if stream_types.setdefault(key, kind) != kind:
                raise ValueError(f"{name}: inconsistent stream field type for {key}")
        if opt.get("convert") not in (None, "str", "stream_type", "nmeareq"):
            raise ValueError(f"{name}: unknown conversion {opt['convert']}")
        table = opt.get("table", "sysopts")
        if name not in remaining[table]:
            raise ValueError(f"{name}: missing binding in {table}")
        fmt, comment = remaining[table].pop(name)
        expected = FORMATS[opt["type"]]
        if "enum" in opt:
            if opt["type"] not in ("enum", "bool", "str"):
                raise ValueError(f"{name}: invalid enum type")
            expected = 3
        if expected != fmt:
            raise ValueError(f"{name}: expected format {expected}, found {fmt}")
        if fmt == 3 and (comment != opt.get("enum") or comment not in data["enum"][table]):
            raise ValueError(f"{name}: enum mismatch with {comment}")
        # Numeric annotations such as "0:all" list values, not units.
        has_unit = fmt in (0, 1) and comment.startswith('"') and ":" not in comment
        if ("unit" in opt or has_unit) and json.dumps(opt.get("unit", "")) != comment:
            raise ValueError(f"{name}: unit mismatch with {comment}")
    if stream_types.keys() != data["stream_description"].keys():
        raise ValueError("stream fields and descriptions differ")
    for alias, target in data["legacy_alias"].items():
        if alias in options or target not in options:
            raise ValueError(f"invalid legacy alias {alias} -> {target}")
        # Some aliases have their own opt_t, others are translated by loadopts().
        remaining["sysopts"].pop(alias, None)
    for name in data["legacy_only"]:
        if remaining["sysopts"].pop(name, None) is None:
            raise ValueError(f"expected a legacy-only system option for {name}")
    for table, extra in remaining.items():
        if extra:
            raise ValueError(f"{table}: missing TOML definitions for {', '.join(extra)}")


def c_row(*fields):
    """Quote each string in a table initializer."""
    return "    {" + ", ".join(json.dumps(field) for field in fields) + "},"


def c_tables(data):
    """Keep the two enum namespaces separate (SOLOPT differs between the two tables)."""
    for table, source in C_TABLES.items():
        labels = data["enum"][table]
        yield (
            Path(source).with_name(f"mrtk_{table}_enums.inc"),
            HEADER
            + "".join(f"#define {name} {json.dumps(values)}\n" for name, values in labels.items()),
        )

    lines = [HEADER, "static const toml_map_t toml_mapping[] = {"]
    paths = {}
    for name, opt in data["option"].items():
        section, key = opt["path"].rsplit(".", 1)
        key = opt.get("c_key", key)
        paths[name] = section, key
        lines.append(c_row(section, key, name))
    lines.extend(["    {NULL, NULL, NULL}", "};", "", "static const toml_alias_t toml_alias[] = {"])
    for old, name in data["deprecated"].items():
        section, key = old.rsplit(".", 1)
        new_section, new_key = paths[name]
        lines.append(c_row(section, key, new_section, new_key, name))
    lines.extend(["    {NULL, NULL, NULL, NULL, NULL}", "};", ""])
    yield Path("src/core/mrtk_toml_map.inc"), "\n".join(lines)


def main():
    """Check or update the generated C tables."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        data = load_options()
        validate(data)
        tables = list(c_tables(data))
    except (ValueError, KeyError) as error:
        parser.error(f"invalid option definitions: {error}")
    stale = False
    for path, content in tables:
        target = ROOT / path
        if target.is_file() and target.read_text(encoding="utf-8") == content:
            continue
        if args.check:
            print(f"{path} is stale. Run python scripts/tools/gen_config.py", file=sys.stderr)
            stale = True
        else:
            target.write_text(content, encoding="utf-8")
    return int(stale)


if __name__ == "__main__":
    sys.exit(main())
