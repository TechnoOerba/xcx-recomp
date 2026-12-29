"""Build the release notes from the changelog/<PR number>.md files.

Each pull request adds changelog/<PR number>.md (changelog/README.md has the format). This script reads them, groups the
lines by area in the release notes' order and prints the body for the release page. No dependencies beyond Python
(and git for --since).

    python tools/gather_changelog.py                       # print the notes for everything not released yet
    python tools/gather_changelog.py --since test-0.1.22-fixes3
                                                           # print only what was added since a tag (a test build's
                                                           # "New since test 3")
    python tools/gather_changelog.py --check               # check every file's format, print nothing on success
    python tools/gather_changelog.py --release 0.1.23      # at release time: print the notes, add them as a new
                                                           # section at the top of CHANGELOG.md and delete the
                                                           # gathered files, and write release-notes.json, the
                                                           # data of the game's What's new window (commit the result)

What the release puts at the top of that window is in changelog/highlights.md, written by hand (changelog/README.md,
"Highlights").

Lines are printed as they are written: the files hold the final wording, the person writing the release edits the
result.
"""
import argparse
import datetime
import json
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CHANGELOG_DIR = ROOT / 'changelog'
CHANGELOG_FILE = ROOT / 'CHANGELOG.md'
NOTES_FILE = ROOT / 'release-notes.json'   # the release's "What's new" data; the packages carry it (Setup writes whats-new.json)

# The release notes' sections, in their order. The hidden areas (changelog/README.md says what goes in each) are gathered
# and deleted like the rest; the release page gets them in a collapsed list at the end, CHANGELOG.md under their own
# headings, the game's windows not at all.
VISIBLE_AREAS = ['Crashes', 'Graphics', 'Frame rate and pacing', 'Game and menus', 'Mods', 'Setup and install']
HIDDEN_AREAS = ['Documentation', 'Internal']
AREAS = VISIBLE_AREAS + HIDDEN_AREAS
# The game's update window shows a release's notes down to this line (runtime/update_check.c, window_notes).
WINDOW_END = '<!-- xcx: window end -->'
CONTRIBUTORS_HINT = ('<!-- Write "## For contributors" here: three to six points from the list below (changelog/README.md, '
                     '"For contributors"). Leave it out when there is nothing to say. -->')
MAX_LINES = 2
HIGHLIGHTS_NAME = 'highlights.md'   # in the changelog folder: what the release shows at the top of What's new
# The blocks of that file: the key that starts each, how many the window takes (runtime/update_check.h UPD_WN_CARDS and
# UPD_WN_ALSO) and the most characters its text may have.
BLOCKS = {'notice': (1, 400), 'card': (3, 200), 'also': (12, 80)}
MAX_TITLE = 60
TITLE_BYTES, TEXT_BYTES = 95, 639   # what the game holds of each, in UTF-8 (UpdHighlight): reached first in some languages

NAME = re.compile(r'^([1-9][0-9]*)\.md$')
AREA_LINE = re.compile(r'^area:\s*(.+?)\s*$', re.IGNORECASE)
META_LINE = re.compile(r'^(highlight|setting):\s*(.*?)\s*$', re.IGNORECASE)
BLOCK_LINE = re.compile(r'^([a-z]+):\s*(.*?)\s*$', re.IGNORECASE)
SETTING_KEY = re.compile(r'^XCX_[A-Z0-9_]+$')
OPENS = re.compile(r'^(catalog|mod:[a-z](?:[a-z0-9._-]{0,62}[a-z0-9_-])?)$')   # a window of the game: the Mod Catalog, or a mod's page in it
TAIL = re.compile(r'\s*\(((?:#[0-9]+(?:, #[0-9]+)*)?(?:, )?(?:by [^()]+)?)\)$')
# The closing brackets meant as number and credit, however they are written: each has a #number or starts with "by".
LOOSE_TAIL = re.compile(r'(?:\s*\((?=[^()]*#[0-9]|[0-9, ]*by\b)[^()]*\))+\.?$', re.IGNORECASE)
VERSION = re.compile(r'^[0-9]+(\.[0-9]+)*([-+][0-9A-Za-z.-]+)?$')
CHANGELOG_HEADER = ('# Changelog\n\n'
                    'The release notes of each version, newest first. Built by `tools/gather_changelog.py`.\n')


class EntryError(ValueError):
    pass


def tail_problem(number, line):
    """What is wrong with the end of a change line, or None. It ends "(#<number>, by <name>)", with the numbers of
    what the pull request answers between the two if there are any. Without "by" it passes too: the maintainer's own
    lines need no credit, and nothing here can tell whose line it is, nor (without the network) what another number
    stands for."""
    m = LOOSE_TAIL.search(line)
    brackets = re.findall(r'\(([^()]*)\)', m.group()) if m else []
    if len(brackets) == 1 and re.search(rf'\(#{number}(?:, #(?!{number}\b)[0-9]+)*(?:, by [^()#\s][^()#]*)?\)$', line):
        return None
    others, names = [], []
    for inner in brackets:
        before, _, by = re.sub(r'\bby\b', '\n', inner, count=1, flags=re.IGNORECASE).partition('\n')
        others += re.findall(r'(?:#|^|, ?)([1-9][0-9]*)', before) + re.findall(r'#([1-9][0-9]*)', by)
        names.append(re.sub(r'(?:,|\band\b)?\s*#[0-9]+', '', by).strip(' ,;'))
    others = [n for n in dict.fromkeys(others) if n != str(number)]
    ending = (f'({", ".join(f"#{n}" for n in [number, *others])}, '
              f'by {", ".join(n for n in names if n) or "<GitHub name>"})')
    if line.endswith(').'):
        why = 'the brackets end the line, with no period after them'
    else:
        why = f'the line ends with the number in the file name, #{number}, then who built it'
    keep = (f'; keep {", ".join(f"#{n}" for n in others)} only for a report, request or discussion this pull request '
            'answers, never for a design issue') if others else ''
    return f'{why}: "{ending}"{keep} (got "...{line[-40:]}")'


def parse_entry(path):
    """One changelog file: (pr number, area, [lines]). Raises EntryError with the file name and the reason."""
    return parse_full(path)[:3]


def parse_full(path):
    """One changelog file: (pr number, area, [lines], highlight). highlight is None, or {'title', 'setting'}
    from the optional `highlight:` and `setting:` lines between the area line and the first change line
    (changelog/README.md, "Highlights"). Raises EntryError with the file name and the reason."""
    m = NAME.match(path.name)
    if not m:
        raise EntryError(f'{path.name}: the file name is the pull request number without leading zeros, like 261.md')
    area, lines, meta = None, [], {}
    # utf-8-sig: a file saved "UTF-8 with BOM" reads the same as one without.
    for raw in path.read_text(encoding='utf-8-sig').splitlines():
        line = raw.strip()
        if not line:
            continue
        am = AREA_LINE.match(line)
        if am and area is None:
            name = am.group(1)
            match = [a for a in AREAS if a.lower() == name.lower()]
            if not match:
                raise EntryError(f'{path.name}: unknown area "{name}"; use one of: {", ".join(AREAS)}')
            area = match[0]
        elif area is None:
            raise EntryError(f'{path.name}: the first line is "area: <name>"')
        elif META_LINE.match(line) and not lines:
            key, value = META_LINE.match(line).groups()
            key = key.lower()
            if key in meta:
                raise EntryError(f'{path.name}: "{key}:" twice')
            meta[key] = value
        elif line.startswith('- '):
            lines.append(line)
        else:
            raise EntryError(f'{path.name}: each change is one line starting with "- " (got "{line[:40]}")')
    if area is None:
        raise EntryError(f'{path.name}: the first line is "area: <name>"')
    if not lines:
        raise EntryError(f'{path.name}: no change lines; add one or two lines starting with "- "')
    if len(lines) > MAX_LINES:
        raise EntryError(f'{path.name}: {len(lines)} change lines; keep it to one or two')
    highlight = None
    if meta:
        if 'highlight' in meta and not meta['highlight']:
            raise EntryError(f'{path.name}: "highlight:" needs a title')
        if not meta.get('highlight'):
            raise EntryError(f'{path.name}: "setting:" goes with a "highlight: <title>" line')
        if area in HIDDEN_AREAS:
            raise EntryError(f'{path.name}: {area} changes cannot be highlights')
        if meta.get('setting') and not SETTING_KEY.match(meta['setting']):
            raise EntryError(f'{path.name}: setting: takes a settings key like XCX_BLOOM (got "{meta["setting"]}")')
        highlight = {'title': meta['highlight'], 'setting': meta.get('setting', '')}
    problems = [p for p in (tail_problem(int(m.group(1)), line) for line in lines) if p]
    if problems:
        raise EntryError('\n'.join(f'{path.name}: {p}' for p in problems))
    return int(m.group(1)), area, lines, highlight


def utf8(text):
    return len(text.encode('utf-8', 'surrogatepass'))


def menu_settings():
    """The keys of the settings with a row in the F1 menu, which Try it can go to (runtime/cfg_rows)."""
    rows = '\n'.join(p.read_text(encoding='utf-8') for p in (ROOT / 'runtime' / 'cfg_rows').glob('*.inc'))
    return {'XCX_' + k for k in re.findall(r'^CFG_ROW\("([A-Z0-9_]+)"', rows, re.MULTILINE)}


def parse_highlights(path):
    """changelog/highlights.md: {'notice': None or {title, text}, 'card': [...], 'also': [...]}, the last two holding
    {title, text, setting, opens} in the file's order. All empty when there is no file. Raises EntryError with every problem.

    A block starts with `notice: <title>`, `card: <title>` or `also: <title>`; `setting: <key>` may follow for the last
    two (or `opens: <window>` in its place), then its text on one or more lines. Lines starting with # are notes for whoever edits the file."""
    blocks, problems = [], []
    if not path.is_file():
        return {'notice': None, 'card': [], 'also': []}
    for n, raw in enumerate(path.read_text(encoding='utf-8-sig').splitlines(), 1):
        line = raw.strip()
        if not line or line.startswith('#'):
            continue
        m = BLOCK_LINE.match(line)
        key = m.group(1).lower() if m else ''
        if key in BLOCKS:
            blocks.append({'kind': key, 'line': n, 'title': m.group(2), 'text': '', 'setting': '', 'opens': ''})
        elif not blocks:
            problems.append(f'line {n}: a block starts with one of: {", ".join(f"{k}: <title>" for k in BLOCKS)}')
        elif key in ('setting', 'opens') and not blocks[-1]['text']:
            if blocks[-1]['kind'] == 'notice':
                problems.append(f'line {n}: a notice has no button, so no {key}:')
            elif blocks[-1]['setting'] or blocks[-1]['opens']:
                problems.append(f'line {n}: one "setting:" or "opens:" for each block')
            elif key == 'opens' and not OPENS.match(m.group(2)):
                problems.append(f'line {n}: opens: takes catalog or mod:<id> (got "{m.group(2)}")')
            elif key == 'setting' and not SETTING_KEY.match(m.group(2)):
                problems.append(f'line {n}: setting: takes a settings key like XCX_BLOOM (got "{m.group(2)}")')
            elif key == 'setting' and m.group(2) not in menu_settings():
                problems.append(f'line {n}: {m.group(2)} is no setting of the F1 menu (runtime/cfg_rows)')
            blocks[-1][key] = m.group(2)
        elif m and (m.group(1).islower() or key in ('setting', 'opens')):
            problems.append(f'line {n}: unknown "{key}:" (setting: and opens: go before the text)')
        else:
            blocks[-1]['text'] = f'{blocks[-1]["text"]} {line}'.strip()
    for b in blocks:
        most = BLOCKS[b['kind']][1]
        if not b['title']:
            problems.append(f'line {b["line"]}: "{b["kind"]}:" needs a title')
        if len(b['title']) > MAX_TITLE:
            problems.append(f'line {b["line"]}: a title of {len(b["title"])} characters; {MAX_TITLE} at most')
        elif utf8(b['title']) > TITLE_BYTES:
            problems.append(f'line {b["line"]}: a title of {utf8(b["title"])} bytes; {TITLE_BYTES} at most')
        if not b['text']:
            problems.append(f'line {b["line"]}: "{b["title"]}" has no text')
        if len(b['text']) > most:
            problems.append(f'line {b["line"]}: {len(b["text"])} characters of text; {most} at most for "{b["kind"]}:"')
        elif utf8(b['text']) > TEXT_BYTES:
            problems.append(f'line {b["line"]}: {utf8(b["text"])} bytes of text; {TEXT_BYTES} at most')
    for kind, (most, _) in BLOCKS.items():
        count = sum(b['kind'] == kind for b in blocks)
        if count > most:
            problems.append(f'{count} "{kind}:" blocks; the window shows {most} at most')
    if problems:
        raise EntryError('\n'.join(f'{path.name}: {p}' for p in problems))
    of = {kind: [{k: b[k] for k in ('title', 'text', 'setting', 'opens')} for b in blocks if b['kind'] == kind] for kind in BLOCKS}
    notice = {k: of['notice'][0][k] for k in ('title', 'text')} if of['notice'] else None
    return {'notice': notice, 'card': of['card'], 'also': of['also']}


def is_entry(path):
    """False for the folder's two files that are no pull request's: README.md and highlights.md."""
    return path.name.lower() not in ('readme.md', HIGHLIGHTS_NAME)


def entry_files(directory):
    """Every file in the folder except README.md and highlights.md, in PR order. Files with other names are kept, so that gather()
    reports them instead of leaving an entry out without a word."""
    files = [p for p in directory.iterdir() if p.is_file() and is_entry(p)]
    return sorted(files, key=lambda p: (0, int(p.stem), '') if NAME.match(p.name) else (1, 0, p.name))


def git(directory, *args):
    try:
        out = subprocess.run(['git', '-C', str(directory), *args], capture_output=True, text=True)
    except FileNotFoundError:
        raise SystemExit('--since needs git on PATH')
    if out.returncode != 0:
        raise SystemExit(f'git {args[0]} failed: {out.stderr.strip()}')
    return out.stdout


def files_added_since(ref, directory):
    """Changelog files that the tree at a git ref (a tag or commit) lacks, for a test build's "new since". Uncommitted
    and untracked files count. --no-renames: a new entry worded like one deleted since the ref is still new."""
    names = git(directory, 'diff', '--name-only', '--no-renames', '--diff-filter=A', '--relative', ref, '--', '.')
    names += git(directory, 'ls-files', '--others', '--exclude-standard', '--', '.')
    added = {Path(line).name for line in names.splitlines()}
    return [p for p in entry_files(directory) if p.name in added]


def gather(files):
    """[(pr, area, lines)] for the files, or EntryError listing every bad file."""
    entries, errors = [], []
    for path in files:
        try:
            entries.append(parse_entry(path))
        except EntryError as e:
            errors.append(str(e))
    if errors:
        raise EntryError('\n'.join(errors))
    return entries


def split_line(line):
    """('- Text (#12, by A, B)') -> ('Text', ['A', 'B']): the line as a player reads it, and who it credits.
    Names are split at commas and at "and" ("by A and B")."""
    text = line[2:].strip() if line.startswith('- ') else line.strip()
    m = TAIL.search(text)
    if not m:
        return text, []
    inner = m.group(1)
    names = []
    if 'by ' in inner:
        names = [n.strip() for n in re.split(r',|\s+and\s+', inner.split('by ', 1)[1]) if n.strip()]
    return text[:m.start()].rstrip(), names


def proposals(parsed):
    """The proposed highlights, one line each, for the person cutting the release."""
    return [f'  #{pr} {hl["title"]}' for pr, _, _, hl in sorted(parsed, key=lambda e: e[0]) if hl]


def build_notes(version, parsed, shown):
    """The release's What's new data from [(pr, area, lines, highlight)] and parse_highlights' result, in the shape of
    whats-new.json: {version, notice (only when there is one), highlights (the large cards), also, sections (visible
    areas, release-notes order), contributors (first spelling, once each, by name)}."""
    by_area, people = {a: [] for a in VISIBLE_AREAS}, {}
    for _, area, lines, _ in sorted(parsed, key=lambda e: e[0]):
        for line in lines:
            text, names = split_line(line)
            if area in VISIBLE_AREAS:
                by_area[area].append(text)
            for n in names:
                people.setdefault(n.casefold(), n)
    return {'version': version, **({'notice': shown['notice']} if shown['notice'] else {}),
            'highlights': shown['card'], 'also': shown['also'],
            'sections': [{'name': a, 'lines': by_area[a]} for a in VISIBLE_AREAS if by_area[a]],
            'contributors': [people[k] for k in sorted(people)]}


def render(entries, hidden='details', hint=True):
    """The release-note body: a bold heading per area in AREAS order, then that area's lines in PR order.
    The hidden areas go last. For the release page (hidden='details') they are one collapsed list below WINDOW_END, and a
    reminder to write the contributors' section (hint) is above it, so the game's update window shows that section. An
    empty line ends the list: GitHub shows a heading straight under </details> as plain text. For CHANGELOG.md
    (hidden='heading') each has its own heading and the markers are left out."""
    by_area = {a: [] for a in AREAS}
    for _, area, lines in sorted(entries, key=lambda e: e[0]):
        by_area[area].extend(lines)
    blocks = [f'**{a}**\n' + '\n'.join(by_area[a]) for a in VISIBLE_AREAS if by_area[a]]
    rest = [f'**{a}**\n' + '\n'.join(by_area[a]) for a in HIDDEN_AREAS if by_area[a]]
    if hidden == 'heading':
        blocks += rest
    elif blocks or rest:
        if rest and hint:
            blocks.append(CONTRIBUTORS_HINT)
        blocks.append(WINDOW_END)
        if rest:
            blocks += ['<details>\n<summary>All documentation and internal changes</summary>', *rest,
                       '</details>\n']
    return '\n\n'.join(blocks) + '\n' if blocks else ''


def prepend_release(old, version, body, date):
    """CHANGELOG.md's text with a "## <version> (<date>)" section added above the previous newest one."""
    section = f'## {version} ({date})\n\n{body.rstrip()}\n'
    m = re.search(r'^## ', old, re.MULTILINE)
    if m:
        return old[:m.start()] + section + '\n' + old[m.start():]
    return old.rstrip('\n') + '\n\n' + section


def main(argv=None):
    # Release lines may hold any language; a redirected stdout on Windows would otherwise be cp1252.
    for stream in (sys.stdout, sys.stderr):
        if hasattr(stream, 'reconfigure'):
            stream.reconfigure(encoding='utf-8')
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    mode = ap.add_mutually_exclusive_group()
    mode.add_argument('--since', metavar='REF', help='only the files added since this git tag or commit (test builds)')
    mode.add_argument('--check', action='store_true', help='check the files and print nothing on success')
    mode.add_argument('--release', metavar='VERSION',
                      help='also add the notes to CHANGELOG.md and delete the gathered files')
    ap.add_argument('--date', help='date for the CHANGELOG.md section (with --release; default: today, YYYY-MM-DD)')
    ap.add_argument('--notes', type=Path, default=NOTES_FILE, help=argparse.SUPPRESS)
    ap.add_argument('--dir', type=Path, default=CHANGELOG_DIR, help=argparse.SUPPRESS)
    ap.add_argument('--changelog', type=Path, default=CHANGELOG_FILE, help=argparse.SUPPRESS)
    args = ap.parse_args(argv)
    if args.date and not args.release:
        ap.error('--date goes with --release')
    if args.date:
        try:
            datetime.date.fromisoformat(args.date)
        except ValueError:
            ap.error(f'--date takes YYYY-MM-DD, like 2026-11-29 (got "{args.date}")')
    if not args.dir.is_dir():
        print(f'No changelog folder at {args.dir}.', file=sys.stderr)
        return 1
    old = None
    if args.release:
        if not VERSION.match(args.release):
            ap.error(f'--release takes the version as in VERSION, like 0.1.23 (got "{args.release}")')
        old = args.changelog.read_text(encoding='utf-8-sig') if args.changelog.exists() else CHANGELOG_HEADER
        if re.search(rf'^## {re.escape(args.release)} ', old, re.MULTILINE):
            print(f'{args.changelog.name} already has a section for {args.release}.', file=sys.stderr)
            return 1

    files = files_added_since(args.since, args.dir) if args.since else entry_files(args.dir)
    try:
        entries = gather(files)
    except EntryError as e:
        entries, problems = [], [str(e)]
    else:
        problems = []
    try:
        shown = parse_highlights(args.dir / HIGHLIGHTS_NAME)
    except EntryError as e:
        problems.append(str(e))
    if problems:
        print('\n'.join(problems), file=sys.stderr)
        return 1
    if args.check:
        return 0
    parsed = [parse_full(f) for f in files]   # gather() has checked every file
    body = render(entries, hint=not args.since)   # the contributors' section is for releases, not for test builds
    if not body:
        print('No changelog files to gather.', file=sys.stderr)
        return 1 if args.release else 0
    sys.stdout.write(body)
    offered = proposals(parsed)
    if not args.since:
        picked = [f'{len(shown[k])} {name}' for k, name in (('card', 'large cards'), ('also', 'under Also new')) if shown[k]]
        if shown['notice']:
            picked.insert(0, 'a notice')
        print(f'\nAt the top of What\'s new ({HIGHLIGHTS_NAME}): {", ".join(picked) or "nothing"}.', file=sys.stderr)
        if offered:
            print('Proposed by pull requests:\n' + '\n'.join(offered), file=sys.stderr)
    if not args.release:
        return 0

    args.notes.write_text(json.dumps(build_notes(args.release, parsed, shown), ensure_ascii=False, indent=1) + '\n',
                          encoding='utf-8')
    date = args.date or datetime.date.today().isoformat()
    args.changelog.write_text(prepend_release(old, args.release, render(entries, 'heading'), date), encoding='utf-8')
    if '-' in args.release:   # a candidate: its release gathers the same files again
        print(f'\nAdded {args.release} to {args.changelog.name}. A candidate deletes nothing: its release needs the files.',
              file=sys.stderr)
        return 0
    left = []
    gone = [*files, args.dir / HIGHLIGHTS_NAME]   # the next release picks its own
    for path in gone:
        try:
            path.unlink(missing_ok=True)
        except OSError as e:
            left.append(f'{path.name} ({e.strerror})')
    if left:
        print(f'\nAdded {args.release} to {args.changelog.name}, but could not delete: {", ".join(left)}. '
              'Delete them by hand; do not run --release again.', file=sys.stderr)
        return 1
    print(f'\nAdded {args.release} to {args.changelog.name} and deleted {len(files)} changelog files.',
          file=sys.stderr)
    return 0


if __name__ == '__main__':
    sys.exit(main())
