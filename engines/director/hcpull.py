#!/usr/bin/env python3
import argparse
import re
from pathlib import Path

from hcpullpost import runpost

TYPE_REPLACEMENTS: list[tuple[re.Pattern[str], str]] = [
    (re.compile(r"\buint1\b"), "uint8"),
    (re.compile(r"\buint2\b"), "uint16"),
    (re.compile(r"\buint4\b"), "uint32"),
    (re.compile(r"\bint1\b"), "int8"),
    (re.compile(r"\bint2\b"), "int16"),
    (re.compile(r"\bint4\b"), "int32"),
    (re.compile(r"\bBoolean\b"), "bool"),
]

FOUNDATION_INCLUDE_RE = re.compile(
    r'^(\s*#\s*include\s*)[<"]((?:foundation|libfoundation)[^>"]*)[>"](.*)$'
)

GRAPHICS_INCLUDE_RE = re.compile(
    r'^(\s*#\s*include\s*)[<"]graphics\.h[>"](.*)$'
)

TEXT_EXTENSIONS = {
    ".c",
    ".cc",
    ".cpp",
    ".cxx",
    ".h",
    ".hh",
    ".hpp",
    ".hxx",
    ".mm",
    ".m",
    ".lcb",
    ".inc",
    ".ipp",
}

SKIP_SUFFIXES = {".o", ".obj", ".lo", ".a", ".so", ".dylib", ".dll", ".exe"}


def rewrite_text(
    content: str,
    rewrite_types: bool,
    foundation_prefix: str | None,
    rewrite_graphics: bool,
) -> str:
    if rewrite_types:
        for pattern, replacement in TYPE_REPLACEMENTS:
            content = pattern.sub(replacement, content)

    if foundation_prefix is not None or rewrite_graphics:
        prefix = foundation_prefix.strip("/") if foundation_prefix is not None else None
        lines: list[str] = []
        for line in content.splitlines(keepends=True):
            line_body = line.rstrip("\r\n")
            newline = line[len(line_body) :]

            if prefix is not None:
                match = FOUNDATION_INCLUDE_RE.match(line_body)
                if match:
                    lead, header, trail = match.groups()
                    target = f'"{prefix}/{header}"' if prefix else f'"{header}"'
                    lines.append(f"{lead}{target}{trail}{newline}")
                    continue

            if rewrite_graphics:
                g_match = GRAPHICS_INCLUDE_RE.match(line_body)
                if g_match:
                    lead, trail = g_match.groups()
                    lines.append(f'{lead}"libgraphics/graphics.h"{trail}{newline}')
                    continue

            lines.append(line)
        content = "".join(lines)

    return content


def copy_flat_files(
    src_dir: Path,
    dst_dir: Path,
    recursive: bool,
    rewrite_types: bool,
    foundation_prefix: str | None,
    rewrite_graphics: bool,
    dry_run: bool,
) -> tuple[int, int]:
    copied_files = 0
    rewritten_files = 0

    if not src_dir.exists() or not src_dir.is_dir():
        return 0, 0

    candidates = src_dir.rglob("*") if recursive else src_dir.iterdir()

    for src_path in sorted(candidates):
        if not src_path.is_file():
            continue
        if src_path.suffix.lower() in SKIP_SUFFIXES:
            continue

        # Flatten into dst_dir/<filename>
        dst_path = dst_dir / src_path.name
        if dst_path.exists() and not dry_run:
            print(f"Warning: overwriting duplicate filename in flat target: {dst_path}")

        if src_path.suffix.lower() in TEXT_EXTENSIONS and (
            rewrite_types or foundation_prefix is not None or rewrite_graphics
        ):
            raw_bytes = src_path.read_bytes()
            try:
                original_text = raw_bytes.decode("utf-8")
                encoding = "utf-8"
            except UnicodeDecodeError:
                original_text = raw_bytes.decode("latin-1")
                encoding = "latin-1"

            updated_text = rewrite_text(
                original_text,
                rewrite_types=rewrite_types,
                foundation_prefix=foundation_prefix,
                rewrite_graphics=rewrite_graphics,
            )
            if updated_text != original_text:
                rewritten_files += 1

            if not dry_run:
                dst_dir.mkdir(parents=True, exist_ok=True)
                dst_path.write_bytes(updated_text.encode(encoding))
        else:
            if not dry_run:
                dst_dir.mkdir(parents=True, exist_ok=True)
                dst_path.write_bytes(src_path.read_bytes())

        copied_files += 1

    return copied_files, rewritten_files


def main() -> Path:
    parser = argparse.ArgumentParser(
        description="Stage flat hc directory plus flat extra-src directories (src + include merged)."
    )
    parser.add_argument("src", type=Path, help="Main source directory (top-level files only)")
    parser.add_argument("dst", type=Path, help="Destination directory path")
    parser.add_argument(
        "--extra-src",
        type=Path,
        action="append",
        default=[],
        help="Extra library directory (e.g. libfoundation or libscript) whose src/ and include/ flatten into <dst>/<name>/",
    )
    parser.add_argument(
        "--no-type-rewrite",
        action="store_true",
        help="Skip int1/int2/int4/uint1/uint2/uint4/Boolean replacements",
    )
    parser.add_argument(
        "--foundation-prefix",
        type=str,
        default="libfoundation",
        help='Rewrite <foundation*.h> to "<prefix>/foundation*.h" in non-libfoundation trees (use "" for local quotes)',
    )
    parser.add_argument(
        "--no-foundation-rewrite",
        action="store_true",
        help="Leave #include <foundation*.h> untouched everywhere",
    )
    parser.add_argument(
        "--dry-run",
        action="store_true",
        help="Scan and report file counts without writing files",
    )
    args = parser.parse_args()

    src_root = args.src.resolve()
    dst_root = args.dst.resolve()
    rewrite_types = not args.no_type_rewrite
    global_foundation_prefix = None if args.no_foundation_rewrite else args.foundation_prefix

    if not args.dry_run:
        dst_root.mkdir(parents=True, exist_ok=True)

    total_copied = 0
    total_rewritten = 0

    # 1. Main src: top-level files only, no subdirectories; remap graphics.h -> libgraphics/graphics.h
    c, r = copy_flat_files(
        src_dir=src_root,
        dst_dir=dst_root,
        recursive=False,
        rewrite_types=rewrite_types,
        foundation_prefix=global_foundation_prefix,
        rewrite_graphics=True,
        dry_run=args.dry_run,
    )
    total_copied += c
    total_rewritten += r

    # 2. Extra sources: flatten src/ and include/ (and any direct files) into dst_root/<name>/
    for extra in args.extra_src:
        extra_resolved = extra.resolve()
        flat_target_dir = dst_root / extra_resolved.name

        # Do not rewrite foundation includes inside libfoundation itself
        is_libfoundation = extra_resolved.name == "libfoundation"
        source_foundation_prefix = None if is_libfoundation else global_foundation_prefix

        for sub_name in ("src", "include"):
            sub_dir = extra_resolved / sub_name
            if sub_dir.is_dir():
                c, r = copy_flat_files(
                    src_dir=sub_dir,
                    dst_dir=flat_target_dir,
                    recursive=True,
                    rewrite_types=rewrite_types,
                    foundation_prefix=source_foundation_prefix,
                    rewrite_graphics=False,
                    dry_run=args.dry_run,
                )
                total_copied += c
                total_rewritten += r

        # Also pull direct files in extra_resolved if src/ and include/ don't cover them
        c, r = copy_flat_files(
            src_dir=extra_resolved,
            dst_dir=flat_target_dir,
            recursive=False,
            rewrite_types=rewrite_types,
            foundation_prefix=source_foundation_prefix,
            rewrite_graphics=False,
            dry_run=args.dry_run,
        )
        total_copied += c
        total_rewritten += r

    mode = "Dry run" if args.dry_run else "Completed"
    print(f"{mode}: {total_copied} files processed, {total_rewritten} files modified.")

    return dst_root


if __name__ == "__main__":
    runpost(main())
