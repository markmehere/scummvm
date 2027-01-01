#!/usr/bin/env python3
"""Inventory the HyperTalk in a script dump and cross-reference hc/.

Usage:
    analyze_hc_scripts.py <all-scripts.txt> [--hc-dir engines/director/hc]

Counts handlers, statement-leading verbs and individual constructs in
the dump, then compares the top verbs against the statement classes
actually implemented in hc/cmds.cpp + hc/keywords.cpp and the symbols
stubbed in hc/exec-stubs.cpp ("osmo hc stub: NAME"). Output is a set
of ranked tables; interpret the gaps from those.
"""
import argparse
import re
import sys
from collections import Counter
from pathlib import Path

CONSTRUCTS = [
    ("repeat with (up)", r"^repeat\s+with\s+\w+\s*=.*\bto\b(?!\s*$)", re.I),
    ("repeat with down to", r"^repeat\s+with.*\bdown\s+to\b", re.I),
    ("repeat for each", r"^repeat\s+for\s+each\b", re.I),
    ("repeat for <n> times", r"^repeat\s+for\b.*\btimes\b", re.I),
    ("repeat while", r"^repeat\s+while\b", re.I),
    ("repeat until", r"^repeat\s+until\b", re.I),
    ("repeat forever (bare)", r"^repeat\s*$", re.I),
    ("end repeat", r"^end\s+repeat\b", re.I),
    ("if block (then EOL)", r"\bif\b.*\bthen\s*$", re.I),
    ("if one-line", r"\bif\b.*\bthen\s+\S", re.I),
    ("else", r"^else\b", re.I),
    ("end if", r"^end\s+if\b", re.I),
    ("exit repeat", r"^exit\s+repeat\b", re.I),
    ("exit <handler/other>", r"^exit\s+(?!repeat\b)\S", re.I),
    ("next repeat", r"^next\s+repeat\b", re.I),
    ("wait while", r"^wait\s+while\b", re.I),
    ("wait until", r"^wait\s+until\b", re.I),
    ("wait for", r"^wait\s+for\b", re.I),
    ("go to card id", r"^go\s+to\s+card\s+id\b", re.I),
    ("go to (other)", r"^go\s+to\b(?!\s+card\s+id\b)", re.I),
    ("visual effect", r"^visual\b", re.I),
    ("playMovie", r"^playmovie\b", re.I),
    ("play (sound)", r"^play\s+(?!movie\b)\S", re.I),
    ("set <prop> of <obj>", r"^set\s+\w+\s+of\s+\S", re.I),
    ("set <prop> (no of)", r"^set\s+\w+\s*(=|to\b|$)", re.I),
    ("put into", r"^put\b.*\binto\b", re.I),
    ("put after/before", r"^put\b.*\b(after|before)\b", re.I),
    ("add/subtract", r"^(add|subtract)\b", re.I),
    ("global", r"^global\b", re.I),
    ("local", r"^local\b", re.I),
    ("click", r"^click\b", re.I),
    ("answer/ask", r"^(answer|ask)\b", re.I),
    ("send", r"^send\b", re.I),
    ("do (string)", r"^do\b", re.I),
    ("switch/case", r"^(switch|case)\b", re.I),
    ("return", r"^return\b", re.I),
    ("pass", r"^pass\b", re.I),
]

HANDLER_RE = re.compile(r"^\s*on\s+(\S+)", re.I)
SECTION_RE = re.compile(r"^---\s+(.*)\s+---$")
CONTEXT_RE = re.compile(r"^//\s*(\S.*)$")
FIRST_WORD_RE = re.compile(r"^([A-Za-z]+)")
SET_PROP_RE = re.compile(r"^set\s+(\w+)\s+of\s+(.+?)(?:\s+(?:to|=)\s+.*)?$", re.I)
THE_PROP_RE = re.compile(r"\bthe\s+(\w+)", re.I)
GO_RE = re.compile(r"^go\s+to\s+(.+)$", re.I)
VISUAL_RE = re.compile(r"^visual\s+(\w+(?:\s+\w+)?)", re.I)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("dump")
    ap.add_argument("--hc-dir", default="engines/director/hc")
    ap.add_argument("--top", type=int, default=30)
    args = ap.parse_args()

    verbs = Counter()
    handlers = Counter()
    objects = Counter()
    constructs = Counter()
    examples = {}
    set_props = Counter()
    the_props = Counter()
    go_targets = Counter()
    visuals = Counter()
    n_lines = n_handler_lines = 0
    section = "?"
    context = "?"

    lines = Path(args.dump).read_text(errors="replace").splitlines()
    for lineno, raw in enumerate(lines, 1):
        line = raw.strip()
        n_lines += 1
        m = SECTION_RE.match(line)
        if m:
            section, context = m.group(1), "?"
            continue
        m = CONTEXT_RE.match(line)
        if m and not HANDLER_RE.match(line):
            context = m.group(1).strip()
            continue
        m = HANDLER_RE.match(line)
        if m:
            handlers[m.group(1).lower()] += 1
            kind = re.sub(r"\[.*\]$", "", context.lower()).strip()
            objects[kind or "?"] += 1
            continue
        if not line:
            continue
        n_handler_lines += 1

        m = FIRST_WORD_RE.match(line)
        if m:
            verbs[m.group(1).lower()] += 1

        for name, pat, flags in CONSTRUCTS:
            if re.search(pat, line, flags):
                constructs[name] += 1
                examples.setdefault(name, (section, lineno, line))

        m = SET_PROP_RE.match(line)
        if m:
            target = " ".join(m.group(2).split()[:3])
            set_props[f"{m.group(1).lower()} of {target}"] += 1
        for m in THE_PROP_RE.finditer(line):
            the_props[m.group(1).lower()] += 1
        m = GO_RE.match(line)
        if m:
            tgt = re.sub(r"\d+", "N", m.group(1).strip().lower())
            go_targets[tgt] += 1
        m = VISUAL_RE.match(line)
        if m:
            visuals[" ".join(m.group(1).lower().split())] += 1

    # --- cross-reference against hc/ ---
    # Authoritative chain: lextable.cpp maps verb -> S_<TOKEN>;
    # newobj.cpp MCN_new_statement maps S_<TOKEN> -> statement class.
    # A verb in the lexicon with no factory case falls through to a
    # plain MCStatement (parses as a no-op). Also list hc/*.cpp files
    # that exist but are not compiled (not in director/module.mk).
    hc = Path(args.hc_dir)
    factory = {}
    lexicon = {}
    stubs = set()
    uncompiled = []
    if hc.is_dir():
        lex = (hc / "lextable.cpp").read_text(errors="replace")
        for verb, tok in re.findall(r'\{"([a-z]+)", TT_STATEMENT, (S_\w+)\}', lex):
            lexicon[verb] = tok
        newobj = (hc / "newobj.cpp").read_text(errors="replace")
        for tok, cls in re.findall(r"case (S_\w+):\s*\n?\s*return new (MC\w+)", newobj):
            factory[tok] = cls
        for cpp in hc.glob("*.cpp"):
            text = cpp.read_text(errors="replace")
            stubs.update(re.findall(r"osmo hc stub:\s*(\w+)", text))
        module_mk = (hc.parent / "module.mk").read_text(errors="replace")
        compiled = {Path(p).stem
                    for p in re.findall(r"hc/([\w/-]+)\.o\b", module_mk)}
        uncompiled = sorted(p.name for p in hc.glob("*.cpp")
                            if p.stem not in compiled)

    def camel_words(symbol):
        return [w.lower() for w in
                re.findall(r"[A-Z]+(?=[A-Z][a-z])|[A-Z]?[a-z]+|[A-Z]+", symbol)]

    def verb_status(verb):
        tok = lexicon.get(verb)
        if tok and tok in factory:
            return f"implemented ({factory[tok]})"
        if tok:
            return f"lexicon only ({tok}, no factory case -> no-op)"
        hits = sorted(s for s in stubs if verb in camel_words(s))[:3]
        if hits:
            return "stubbed: " + ", ".join(hits)
        return "no lexicon entry (comref/handler resolution)"

    out = []
    out.append(f"file: {args.dump}  lines={n_lines} handler-body lines={n_handler_lines}")
    out.append(f"handlers: {sum(handlers.values())} across {len(handlers)} messages")
    out.append("\nhandlers by message:")
    for name, count in handlers.most_common(args.top):
        out.append(f"  {count:6}  {name}")
    out.append("\nhandlers by object kind:")
    for name, count in objects.most_common():
        out.append(f"  {count:6}  {name}")
    out.append("\nconstructs (count, example):")
    for name, count in constructs.most_common():
        sec, ln, ex = examples[name]
        out.append(f"  {count:6}  {name}")
        out.append(f"          e.g. {sec}:{ln}: {ex[:100]}")
    out.append("\ntop verbs vs hc/ implementation:")
    for verb, count in verbs.most_common(args.top):
        out.append(f"  {count:6}  {verb:16} {verb_status(verb)}")
    out.append(f"\nstubbed symbols in hc/: {len(stubs)}")
    out.append(f"hc/*.cpp present but NOT compiled: {', '.join(uncompiled) or '(none)'}")
    out.append("\nset <prop> of <target>:")
    for name, count in set_props.most_common(args.top):
        out.append(f"  {count:6}  {name}")
    out.append("\nthe <property>:")
    for name, count in the_props.most_common(args.top):
        out.append(f"  {count:6}  the {name}")
    out.append("\ngo targets (numbers normalised):")
    for name, count in go_targets.most_common(15):
        out.append(f"  {count:6}  go to {name}")
    out.append("\nvisual effects:")
    for name, count in visuals.most_common(15):
        out.append(f"  {count:6}  visual {name}")

    print("\n".join(out))
    return 0


if __name__ == "__main__":
    sys.exit(main())
