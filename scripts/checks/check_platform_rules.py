#!/usr/bin/env python3
"""Check shared-code platform boundaries using macros from the selected compilers."""

import argparse
import re
import shlex
import subprocess
import sys
from bisect import bisect_right
from pathlib import Path

# External dependency headers do not define the operating system boundary.
EXTERNAL_HEADERS = {"yyjson.h", "civetweb.h"}
STANDARD_HEADERS = {
    "assert.h",
    "complex.h",
    "ctype.h",
    "errno.h",
    "fenv.h",
    "float.h",
    "inttypes.h",
    "iso646.h",
    "limits.h",
    "locale.h",
    "math.h",
    "setjmp.h",
    "signal.h",
    "stdalign.h",
    "stdarg.h",
    "stdatomic.h",
    "stdbool.h",
    "stddef.h",
    "stdint.h",
    "stdio.h",
    "stdlib.h",
    "stdnoreturn.h",
    "string.h",
    "tgmath.h",
    "threads.h",
    "time.h",
    "uchar.h",
    "wchar.h",
    "wctype.h",
}
PLATFORM_MACROS = {
    "__APPLE__",
    "__MACH__",
    "_MSC_VER",
    "__FreeBSD__",
    "__CYGWIN__",
    "__MINGW32__",
    "__MINGW64__",
    "_WIN32",
    "_WIN64",
    "__linux__",
    "__unix__",
}
ALLOWED_COMPILER_MACROS = {"__GNUC__", "__clang__", "__cplusplus"}
# Project macros that collide with system names belong here, with a reason.
ALLOWED_PROJECT_MACROS = {}
EXCEPTIONS = {
    # Removed when the serial device moves into the platform layer.
    ("src/stream/mrtk_stream.c", "CRTSCTS"): "serial device",
    # Removed when the serial device moves into the platform layer.
    ("src/stream/mrtk_stream.c", "B460800"): "serial device",
    # Removed when the serial device moves into the platform layer.
    ("src/stream/mrtk_stream.c", "B921600"): "serial device",
    # Removed by the entropy service.
    ("apps/rtkrcv/rcvrpc.c", "__linux__"): "entropy service",
    # Removed by the process launcher.
    ("apps/rtkrcv/rcvcmd.c", "_WIN32"): "process launcher",
    # Maps strncasecmp for MSVC; removed by MinGW proof or an MSVC build.
    ("src/stream/ntrip_chunk.h", "_WIN32"): "strncasecmp mapping",
    # Maps strncasecmp for MSVC; removed by MinGW proof or an MSVC build.
    ("src/stream/ntrip_chunk.h", "_WIN64"): "strncasecmp mapping",
}

INCLUDE = re.compile(r'^\s*#\s*include\s*([<"])([^>"\n]+)[>"]')
CONDITIONAL = re.compile(r"^\s*#\s*(?:if|ifdef|ifndef|elif)\b(.*)", re.DOTALL)
DEFINE = re.compile(r"^\s*#\s*define\s+([A-Za-z_]\w*)")
IDENTIFIER = re.compile(r"\b[A-Za-z_]\w*\b")
LITERAL = re.compile(r'"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'', re.DOTALL)
COMMENTS = re.compile(r"/\*.*?\*/|//[^\n]*|" + LITERAL.pattern, re.DOTALL)


def logical_lines(source):
    """Splice continuations and mask comments, keeping physical line locations."""
    splices = []

    def splice(match):
        splices.append(match.start() - 2 * len(splices))
        return ""

    source = re.sub(r"\\\n", splice, source)

    def comment(match):
        if not match[0].startswith("/"):
            return match[0]
        # Comment newlines do not end directives. Spaces retain token offsets.
        splices.extend(
            match.start() + index + 1 for index, char in enumerate(match[0]) if char == "\n"
        )
        return " " * len(match[0])

    source = COMMENTS.sub(comment, source)
    splices.sort()
    offset = 0
    for number, line in enumerate(source.splitlines(keepends=True), 1):
        first = bisect_right(splices, offset)
        last = bisect_right(splices, offset + len(line))
        continuations = [position - offset for position in splices[first:last]]
        yield number + first, line.rstrip("\n"), continuations
        offset += len(line)


def source_files(root):
    """Find shared source and public headers, excluding backends and vendored TOML."""
    files = []
    for directory in ("src", "apps", "include"):
        for path in (root / directory).rglob("*"):
            relative = path.relative_to(root).as_posix()
            if relative.startswith(("src/platform/", "src/core/tomlc99/")):
                continue
            if path.is_file() and (
                path.suffix in {".c", ".h", ".cc", ".cpp", ".cxx", ".hpp", ".hxx"}
                or path.name.endswith(".h.in")
            ):
                files.append(path)
    return sorted(files)


def preprocess(command, source):
    """Run a compiler macro probe without a shell."""
    return subprocess.run(
        [*command, "-x", "c", "-dM", "-E", "-"],
        input=source,
        text=True,
        capture_output=True,
        timeout=60,
        check=False,
    )


def compiler_macros(compiler, headers):
    """Collect macros from all headers that this compiler can preprocess alone."""
    command = shlex.split(compiler)
    if not command:
        raise ValueError("empty compiler command")
    baseline = preprocess(command, "")
    if baseline.returncode:
        raise ValueError(f"{compiler}: baseline preprocessing failed: {baseline.stderr.strip()}")
    available = []
    for header in sorted(headers):
        if preprocess(command, f"#include <{header}>\n").returncode == 0:
            available.append(header)
    combined = preprocess(command, "".join(f"#include <{header}>\n" for header in available))
    if combined.returncode:
        raise ValueError(f"{compiler}: combined preprocessing failed: {combined.stderr.strip()}")
    macros = {
        match[1] for match in re.finditer(r"^#define\s+([A-Za-z_]\w*)", combined.stdout, re.M)
    }
    print(
        f"{compiler}: {len(macros)} collected macros, {len(available)}/{len(headers)} headers",
        file=sys.stderr,
    )
    return macros


def check(root, compilers):
    """Return violations of the macro, public-header and backend-parity rules."""
    sources = {
        path.relative_to(root).as_posix(): list(logical_lines(path.read_text()))
        for path in source_files(root)
    }
    headers = set()
    for lines in sources.values():
        for _, line, _ in lines:
            match = INCLUDE.match(line)
            if match and match[1] == "<" and match[2] not in EXTERNAL_HEADERS:
                headers.add(match[2])
    macros = set()
    for compiler in compilers:
        macros.update(compiler_macros(compiler, headers))
    # The short list applies whichever compilers were probed.
    macros = (macros | PLATFORM_MACROS) - ALLOWED_COMPILER_MACROS

    violations = []
    matches = set()
    collisions = set()
    project_definitions = {
        match[1]
        for lines in sources.values()
        for _, line, _ in lines
        if (match := DEFINE.match(line))
    }
    for file, lines in sources.items():
        for number, line, continuations in lines:
            conditional = CONDITIONAL.match(line)
            if conditional:
                condition = LITERAL.sub(lambda match: " " * len(match[0]), conditional[1])
                for identifier in IDENTIFIER.finditer(condition):
                    macro = identifier[0]
                    if macro in macros and macro in project_definitions:
                        collisions.add(macro)
                    if (file, macro) in EXCEPTIONS:
                        matches.add((file, macro))
                    elif macro in macros and macro not in ALLOWED_PROJECT_MACROS:
                        offset = bisect_right(
                            continuations, conditional.start(1) + identifier.start()
                        )
                        if macro in project_definitions:
                            message = (
                                f"conditional project macro {macro} collides with a system macro; "
                                "add an explicit allowance with a reason"
                            )
                        else:
                            message = f"conditional uses system macro {macro}"
                        violations.append((file, number + offset, message))
            if file.startswith("include/"):
                include = INCLUDE.match(line)
                if include and include[2] not in STANDARD_HEADERS | {"pthread.h"}:
                    local = (root / file).parent / include[2]
                    public = root / "include" / include[2]
                    internal = include[1] == '"' and any(
                        path.resolve().is_relative_to((root / "include").resolve())
                        and (path.is_file() or Path(str(path) + ".in").is_file())
                        for path in (local, public)
                    )
                    if not internal:
                        violations.append(
                            (
                                file,
                                number,
                                f"public header includes nonstandard header {include[2]}",
                            )
                        )
    for file, macro in sorted(EXCEPTIONS.keys() - matches):
        violations.append((file, 1, f"stale conditional exception for {macro}"))
    for macro in sorted(collisions & ALLOWED_PROJECT_MACROS.keys()):
        print(
            f"allowed project/system macro collision: {macro}: {ALLOWED_PROJECT_MACROS[macro]}",
            file=sys.stderr,
        )

    backends = {}
    for backend in ("posix", "win32"):
        directory = root / "src/platform" / backend
        if not directory.is_dir():
            violations.append((f"src/platform/{backend}", 1, "backend directory is missing"))
        backends[backend] = {
            path.relative_to(directory).as_posix()
            for path in directory.rglob("*")
            if path.is_file()
        }
    for backend, other in (("posix", "win32"), ("win32", "posix")):
        for name in sorted(backends[other] - backends[backend]):
            violations.append(
                (f"src/platform/{backend}/{name}", 1, f"backend file missing (present in {other})")
            )
    return sorted(set(violations))


def main():
    """Parse compiler commands and report platform boundary violations."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[2])
    parser.add_argument("--cc", action="append", help="compiler command and arguments (repeatable)")
    args = parser.parse_args()
    root = args.root.resolve()
    for directory in ("src", "apps", "include"):
        if not (root / directory).is_dir():
            parser.error(f"source directory is missing: {root / directory}")
    try:
        violations = check(root, args.cc or ["cc"])
    except (OSError, ValueError, subprocess.TimeoutExpired) as error:
        print(f"scripts/checks/check_platform_rules.py:1: macro collection failed: {error}")
        return 1
    for file, line, message in violations:
        print(f"{file}:{line}: {message}")
    return int(bool(violations))


if __name__ == "__main__":
    sys.exit(main())
