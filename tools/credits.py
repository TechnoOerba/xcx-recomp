"""Credits: the README's People section from runtime/credits.inc, and the checks on every credit line.

Who built each setting is a credit line beside its row (runtime/cfg_rows/*.inc, CFG_CREDIT and CFG_CREDIT_PARTS); the
people and projects of the F1 menu's Credits tab are runtime/credits.inc. The README's People section is written from
the same file, so the two never disagree. runtime/cfg_rows/README.md, "Credits", says how to credit a new setting.

    python tools/credits.py            checks (tests/credits_test.py runs the same); exit 1 on a problem
    python tools/credits.py --write    rewrites the README's People section from runtime/credits.inc

Checked: every setting row (a CFG_ROW outside the test rows) has a credit line for its row; a credit line names a
setting that has a row and, for a value, one of the row's values, once; at most 16 names, each under 40 characters,
all of them under 128 bytes (runtime/credits.c); parts name other values of the same row; every name
in a credit line is a person of runtime/credits.inc, and so is each name a changelog entry credits (changelog/<n>.md,
"(#n, by a and b)" at the end of a line), so a first-time contributor adds their own line; the README's People section
is what --write would write.
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / 'tools'))
import cfg_rows  # noqa: E402

INC = ROOT / 'runtime' / 'credits.inc'
README = ROOT / 'README.md'
BEGIN = '<!-- people: written by tools/credits.py from runtime/credits.inc; edit that file, then run it with --write -->'
END = '<!-- people: end -->'
_LINE = re.compile(r'^\s*CREDIT_(COLLABORATOR|CONTRIBUTOR|PROJECT)\s*\(\s*"([^"\\]*)"\s*,\s*((?:"[^"\\]*"\s*)+)\)\s*(?://.*)?$')


def people(path=INC):
    """{'COLLABORATOR': [(name, what)], 'CONTRIBUTOR': [...], 'PROJECT': [...]} in file order. Anything but these lines, comments
    and blank lines raises ValueError: a subset of what the compiler takes (no escaped quotes, no comment inside an entry
    that goes on over lines), so the file stays simple to read and to check."""
    out = {'COLLABORATOR': [], 'CONTRIBUTOR': [], 'PROJECT': []}
    lines = Path(path).read_text(encoding='utf-8').splitlines()
    n = 0
    while n < len(lines):
        start, s = n + 1, lines[n].strip()
        n += 1
        if not s or s.startswith('//'):
            continue
        # a long "what" goes on as adjacent C strings on the lines after, up to the closing parenthesis
        while not re.search(r'\)\s*(?://.*)?$', s) and n < len(lines) and lines[n].strip().startswith('"'):
            s += ' ' + lines[n].strip()
            n += 1
        m = _LINE.match(s)
        if not m:
            raise ValueError(f'{Path(path).name}:{start}: not a CREDIT_COLLABORATOR / CREDIT_CONTRIBUTOR / CREDIT_PROJECT line: {s}')
        out[m.group(1)].append((m.group(2), ''.join(re.findall(r'"([^"\\]*)"', m.group(3)))))
    return out


def section(p=None):
    """The README's People section, between its markers (included)."""
    p = p or people()
    lines = [BEGIN, '']
    for title, kind in (('Collaborators', 'COLLABORATOR'), ('Contributors', 'CONTRIBUTOR')):
        lines += [f'**{title}**', '']
        lines += [f'- [{name}](https://github.com/{name}): {what}' for name, what in p[kind]]
        lines += ['']
    lines.pop()
    lines += ['', 'Each setting in the F1 menu names who added it under its description; the Credits tab lists the '
              'people above, the authors whose mods the mod library lists, the projects below and the community cheat '
              'list\'s authors.', '', END]
    return '\n'.join(lines)


def readme_with(text, sec):
    """text with its People section replaced by sec; ValueError without the markers."""
    i, j = text.find(BEGIN), text.find(END)
    if i < 0 or j < i:
        raise ValueError(f'README.md has no People section between "{BEGIN}" and "{END}"')
    return text[:i] + sec + text[j + len(END):]


CHANGELOG = ROOT / 'changelog'
# The credit at the end of a changelog entry: "(#12, by a, b and c)" or "(by a)".
_BY = re.compile(r'\((?:#\d+, )?by ([^()]+)\)\s*$')


def problems(runtime=ROOT / 'runtime', readme=README, inc=INC, changelog=CHANGELOG):
    """Every problem found, as lines; [] when all is well."""
    out = []
    p = people(inc)
    names = {n for n, _ in p['COLLABORATOR'] + p['CONTRIBUTOR']}
    rows = {key: (f, values) for f, _, kind, key, _, _, values, _ in cfg_rows.rows(runtime) if kind == 'ROW'}
    credited, seen = set(), set()
    for f, n, kind, key, value, by, extra in cfg_rows.credits(runtime):
        where = f'{f}:{n}'
        if (key, value) in seen:
            out.append(f'{where}: {key}{"" if value is None else " " + value} is credited twice; one line each')
        seen.add((key, value))
        if key not in rows:
            out.append(f'{where}: a credit line for {key}, which has no CFG_ROW')
            continue
        values = rows[key][1].split('|') if rows[key][1] and '..' not in rows[key][1] else []
        if value is None:
            credited.add(key)
        elif value not in values:
            out.append(f'{where}: {key} has no value "{value}" (its values: {rows[key][1]})')
        if kind == 'CREDIT_PARTS':
            for part in extra.split('|'):
                if part not in values or part == value:
                    out.append(f'{where}: part "{part}" is not another value of {key}')
            continue
        parts = by.split('|')
        if len(parts) > 16 or len(by.encode('utf-8')) >= 128 or any(not n or len(n) >= 40 for n in parts):
            out.append(f'{where}: at most 16 names, none empty, each under 40 characters, all under 128 bytes')
        for name in parts:
            if name not in names:
                out.append(f'{where}: "{name}" is not a collaborator or contributor in runtime/credits.inc')
    for key, (f, _) in sorted(rows.items()):
        if not f.startswith(cfg_rows.TEST_PREFIX) and key not in credited:
            out.append(f'{f}: {key} has no credit line: add CFG_CREDIT("{key}", NULL, "<GitHub name>", NULL) under its row')
    for entry in sorted(Path(changelog).glob('*.md')) if Path(changelog).is_dir() else []:
        if entry.name == 'README.md':
            continue
        for n, line in enumerate(entry.read_text(encoding='utf-8-sig').splitlines(), 1):
            m = _BY.search(line) if line.startswith('- ') else None
            for name in re.split(r',\s*|\s+and\s+', m.group(1)) if m else []:
                if name not in names:
                    out.append(f'changelog/{entry.name}:{n}: "{name}" built this but is not a collaborator or contributor '
                               f'in runtime/credits.inc: add a CREDIT_CONTRIBUTOR line for them')
    try:
        text = Path(readme).read_text(encoding='utf-8')
        if readme_with(text, section(p)) != text:
            out.append('README.md: the People section differs from runtime/credits.inc: run python tools/credits.py --write')
    except ValueError as e:
        out.append(str(e))
    return out


def main():
    if sys.argv[1:] == ['--write']:
        text = README.read_text(encoding='utf-8')
        README.write_text(readme_with(text, section()), encoding='utf-8', newline='\n')
        print('README.md: People section written')
        return 0
    if sys.argv[1:]:
        sys.exit(__doc__)
    found = problems()
    for line in found:
        print(line)
    print(f'credits: {len(found)} problem(s)' if found else 'credits: ok')
    return 1 if found else 0


if __name__ == '__main__':
    sys.exit(main())
