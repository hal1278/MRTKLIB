#!/usr/bin/env python3
"""Generate the TOML configuration reference from scripts/tools/config_options.toml.

Usage:
    python scripts/docs/gen_config_ref.py > docs/reference/config-options.md
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "tools"))
from config_options import enum_values, load_options  # noqa: E402


def description(data, opt):
    """List the preferred enum labels unless the description already annotates them."""
    text = opt["description"]
    if opt["type"] == "enum" and not opt.get("annotated"):
        values = enum_values(data, opt, opt["enum"])
        text += " " + " · ".join(f"`{value}`" for value in values.values())
    return text


def type_label(vtype: str) -> str:
    """Convert internal type to display label."""
    labels = {
        "enum": "enum",
        "int": "integer",
        "float": "float",
        "str": "string",
        "bool": "boolean",
        "snr": "array[int]",
        "navsys": "string[]",
        "siglist": "string[]",
        "strlist": "string[]",
    }
    return labels.get(vtype, vtype)


def main() -> int:
    """Print the option reference in documentation order."""
    data = load_options()
    sections = {}
    stream_types = {}
    for opt in data["option"].values():
        section, key = opt["path"].rsplit(".", 1)
        if section.startswith("streams."):
            stream_types[key] = opt.get("reference_type", opt["type"])
        else:
            sections.setdefault(section, []).append((key, opt))
    console = sections.pop("console")

    # Section display names
    section_names = {
        "positioning": "Positioning",
        "positioning.clas": "Positioning — CLAS",
        "positioning.spp": "Positioning — SPP",
        "positioning.madoca": "Positioning — MADOCA",
        "positioning.ppp": "Positioning — PPP",
        "positioning.clas.ambiguities": "Positioning — CLAS Ambiguities",
        "positioning.clas.resilience": "Positioning — CLAS Resilience",
        "positioning.relative": "Positioning — Relative",
        "positioning.snr_mask": "Positioning — SNR Mask",
        "positioning.corrections": "Positioning — Corrections",
        "positioning.atmosphere": "Positioning — Atmosphere",
        "ambiguity_resolution": "Ambiguity Resolution",
        "ambiguity_resolution.thresholds": "Ambiguity Resolution — Thresholds",
        "ambiguity_resolution.counters": "Ambiguity Resolution — Counters",
        "ambiguity_resolution.partial_ar": "Ambiguity Resolution — Partial AR",
        "ambiguity_resolution.hold": "Ambiguity Resolution — Hold",
        "rejection": "Rejection Criteria",
        "slip_detection": "Slip Detection",
        "kalman_filter": "Kalman Filter",
        "kalman_filter.measurement_error": "Kalman Filter — Measurement Error",
        "kalman_filter.initial_std": "Kalman Filter — Initial Std. Deviation",
        "kalman_filter.process_noise": "Kalman Filter — Process Noise",
        "positioning.clas.adaptive_filter": "Positioning — CLAS Adaptive Filter",
        "signals": "Positioning — Signal Selection",
        "input.rinex": "Input — RINEX",
        "input.rtcm": "Input — RTCM",
        "input.sbas": "Input — SBAS",
        "antenna.rover": "Antenna — Rover",
        "antenna.base": "Antenna — Base",
        "output": "Output",
        "files": "Files",
        "server": "Server Runtime (rtkrcv)",
    }

    # Explicit section emission order (readability grouping). The `positioning`
    # cluster is ordered engine-agnostic first (SNR/atmosphere/corrections),
    # then per-engine (SPP → Relative → PPP → Signal Selection → MADOCA), then
    # the CLAS family (CLAS → Ambiguities → Resilience → Adaptive Filter). Any
    # section present in the option table but missing here is appended at the end so a
    # new section can never silently vanish from the reference.
    section_order = [
        "positioning",
        "positioning.snr_mask",
        "positioning.atmosphere",
        "positioning.corrections",
        "positioning.spp",
        "positioning.relative",
        "positioning.ppp",
        "signals",
        "positioning.madoca",
        "positioning.clas",
        "positioning.clas.ambiguities",
        "positioning.clas.resilience",
        "positioning.clas.adaptive_filter",
        "ambiguity_resolution",
        "ambiguity_resolution.thresholds",
        "ambiguity_resolution.counters",
        "ambiguity_resolution.partial_ar",
        "ambiguity_resolution.hold",
        "rejection",
        "slip_detection",
        "kalman_filter",
        "kalman_filter.measurement_error",
        "kalman_filter.initial_std",
        "kalman_filter.process_noise",
        "input.rinex",
        "input.rtcm",
        "input.sbas",
        "antenna.rover",
        "antenna.base",
        "output",
        "files",
        "server",
    ]
    ordered_sections = [s for s in section_order if s in sections]
    ordered_sections += [s for s in sections if s not in section_order]
    sections = {s: sections[s] for s in ordered_sections}

    lines: list[str] = []
    lines.append("# Configuration Options Reference")
    lines.append("")
    lines.append("TOML configuration options available in MRTKLIB.")
    lines.append("Options are grouped by their TOML section.")
    lines.append("")
    lines.append('!!! tip "Auto-generated"')
    lines.append("    This page is auto-generated from the internal option mapping table.")
    lines.append(
        "    Run `python scripts/docs/gen_config_ref.py > docs/reference/config-options.md` to "
        "regenerate."
    )
    lines.append("")

    # Mode abbreviation legend
    lines.append("## Mode Abbreviations")
    lines.append("")
    lines.append("| Abbreviation | Positioning Mode(s) |")
    lines.append("|:-------------|:--------------------|")
    lines.append("| **All** | All modes |")
    lines.append("| **SPP** | Single Point Positioning (`single`) |")
    lines.append("| **DGPS** | Differential GPS (`dgps`) |")
    lines.append("| **RTK** | `kinematic` · `static` · `movingbase` · `fixed` |")
    lines.append("| **PPP** | `ppp-kine` · `ppp-static` · `ppp-fixed` |")
    lines.append("| **PPP-RTK** | `ppp-rtk` (CLAS PPP-RTK) |")
    lines.append("| **SSR2OSR** | `ssr2osr` · `ssr2osr-fixed` |")
    lines.append(
        "| **VRS** | `vrs-rtk` — a CLAS-only mode: it builds CLAS-derived OSR and "
        "double-differences it like RTK (`correction = qzs-clas`, not a generic RTK base "
        "station). |"
    )
    lines.append("| **RT** | Real-time only (`mrtk run` / `rtkrcv`) |")
    lines.append("| **PP** | Post-processing only (`mrtk post` / `rnx2rtkp`) |")
    lines.append("")

    # Generate each section
    for section, entries in sections.items():
        display = section_names.get(section, section)

        lines.append(f"## {display}")
        lines.append("")
        lines.append(f"TOML section: `[{section}]`")
        lines.append("")
        if section == "signals":
            lines.append(
                "> **Legacy preset form.** These per-constellation presets are the older, coarser "
                "signal-selection surface (no per-code control, no GLONASS entry). Prefer "
                "[`[positioning].signals`](#positioning) for new configurations; when `signals` "
                "is set it "
                "overrides this section. GLONASS L2 code selection (e.g. L2C/A vs L2P) can only "
                "be expressed "
                "via `[positioning].signals`. Without it, GLONASS L2 is L2C/A first, L2P "
                "otherwise, in the "
                "RINEX reader (per file, from the header), RTCM3 MSM (per message) and the SBF / "
                "NovAtel / "
                "Javad / BINEX decoders (per satellite and epoch; a GLONASS L2 code listed in "
                "`signals` takes precedence) "
                "([#665](https://github.com/h-shiono/MRTKLIB/issues/665)). `mrtk run` has no key "
                "for receiver "
                "options, so the legacy `-RL2P` (L2P first) applies to `mrtk convert -ro` and "
                "`mrtk relay -opt` "
                "only; in real time, list `R2P` in a full `signals` list instead."
            )
            lines.append("")
        lines.append("| TOML Key | Type | Modes | Description |")
        lines.append("|:---------|:-----|:------|:------------|")

        for toml_key, opt in entries:
            vtype = opt["type"]
            tl = type_label(vtype)
            modes = opt["modes"]
            desc = description(data, opt)
            if vtype == "navsys":
                if '["' not in desc:
                    desc += ' e.g. `["GPS", "Galileo", "QZSS"]`'
            elif vtype == "siglist":
                if '["' not in desc:
                    desc += ' e.g. `["G1C", "G2W", "E1C"]`'
            elif vtype == "strlist":
                if '["' not in desc:
                    desc += ' e.g. `["G01", "G02"]`'
            elif vtype == "snr":
                if "9-element" not in desc:
                    desc += " 9-element array (0–45 dBHz per 5° elevation bin)."
            lines.append(f"| `{toml_key}` | {tl} | {modes} | {desc} |")

        lines.append("")

        # Section-specific supplementary notes
        if section == "positioning":
            lines.append(
                "> **Recommended surface.** `[positioning].signals` is the preferred way to "
                "select signals. "
                "The `[signals]` section (`gps`/`qzs`/`galileo`/`bds2`/`bds3` presets) and "
                "`frequency` are the "
                "older, coarser mechanism (no per-code control, and **no GLONASS entry**, which "
                "is why GLONASS "
                "L2 code selection requires `signals`). When `signals` is set it takes precedence."
            )
            lines.append("")
            lines.append("### Frequency Index Mapping")
            lines.append("")
            lines.append(
                "The `frequency` option selects how many frequency slots to use (`l1` = 1, "
                "`l1+2` = 2, etc.)."
            )
            lines.append("Each slot maps to a different signal depending on the constellation:")
            lines.append("")
            lines.append("| | L1 (idx 0) | L2 (idx 1) | L3 (idx 2) | L4 (idx 3) | L5 (idx 4) |")
            lines.append("|:---|:-----------|:-----------|:-----------|:-----------|:-----------|")
            lines.append("| **GPS** | L1 | L2 | L5 | — | — |")
            lines.append("| **GLONASS** | G1 | G2 | G3 | — | — |")
            lines.append("| **Galileo** | E1 | E5a | E5b | E6 | E5a+b |")
            lines.append("| **QZSS** | L1 | L5 | L2 | L6 | — |")
            lines.append("| **BDS** | B1I/B1C/B1A | B3I/B3A | B2I/B2b | B2a | B2a+b |")
            lines.append("| **SBAS** | L1 | L5 | — | — | — |")
            lines.append("| **NavIC** | L5 | S | — | — | — |")
            lines.append("")
            lines.append('!!! warning "CLAS PPP-RTK: Use `l1+2` (nf=2)"')
            lines.append("    With `l1+2`, GPS uses L1+L2 and Galileo uses E1+E5a.")
            lines.append("    CLAS does not provide E5b bias corrections. Using `l1+2+3` (nf=3)")
            lines.append("    adds the E5b slot without valid bias, causing false cycle slips on")
            lines.append("    Galileo and degrading fix rate from >99% to ~67%.")
            lines.append("")

    # Stream configuration
    lines.append("## Streams")
    lines.append("")
    lines.append("TOML section: `[streams]` — **Real-time only** (`mrtk run` / `rtkrcv`)")
    lines.append("")
    lines.append("Stream configuration uses a hierarchical structure:")
    lines.append("")
    lines.append("```toml")
    lines.append("[streams.input.rover]")
    lines.append('type = "serial"')
    lines.append('path = "ttyACM0:115200"')
    lines.append('format = "ubx"')
    lines.append("")
    lines.append("[streams.input.correction]")
    lines.append('type = "file"')
    lines.append('path = "correction.l6::T::+1"')
    lines.append('format = "clas"')
    lines.append("")
    lines.append("[streams.output.stream1]")
    lines.append('type = "file"')
    lines.append('path = "output.pos"')
    lines.append("")
    lines.append("[streams.log.stream1]")
    lines.append('type = "file"')
    lines.append('path = "rover.log"')
    lines.append("```")
    lines.append("")
    lines.append("| Key | Type | Description |")
    lines.append("|:----|:-----|:------------|")
    for key, desc in data["stream_description"].items():
        lines.append(f"| `{key}` | {type_label(stream_types[key])} | {desc} |")
    lines.append("")

    # Console configuration
    lines.append("## Console (rtkrcv)")
    lines.append("")
    lines.append("TOML section: `[console]` — **Real-time only** (`mrtk run` / `rtkrcv`)")
    lines.append("")
    lines.append("Interactive rtkrcv console (telnet) settings.")
    lines.append("")
    lines.append("| TOML Key | Type | Modes | Description |")
    lines.append("|:---------|:-----|:------|:------------|")
    for key, opt in console:
        lines.append(
            f"| `{key}` | {type_label(opt['type'])} | {opt['modes']} | {description(data, opt)} |"
        )
    lines.append("")

    print("\n".join(lines))
    return 0


if __name__ == "__main__":
    sys.exit(main())
