#!/usr/bin/env python3
"""Check the C++ line citations in the Lean comments of SafetyMargins/.

Citations are `src/...cpp:N`, `include/...h:N`, ranges `:N-M`, lists
`:N and :M`, `:N/M`, `lines N, M`, bare `:N` (the most recent file named before it in the
same Lean file, a bare file name such as `implementation.cpp` resolved by the
directory of the architecture the Lean file covers) and `line N`. A bare name
that matches several files, or none, is a failure when a line number follows.

A file can be cited at a commit, `src/...cpp@0c96a1cb:N` (8 hexadecimal digits):
the model transcribes that version of the file, not the current one, and the
line is looked up there (the commit must be in the clone).

Every citation is printed with the text of the cited line (the first and last
line of a range). A citation of a loop test, that is one followed or preceded
closely by the word `loop`, or followed by a quoted condition (`while (...)`,
`for (...)`, or a backquoted comparison such as `end - buf >= 32`), must cite a
line that contains `while` or `for` (for a range, its first line). The script
exits with status 1 if one does not, or if a cited file is missing or a line
is past the end of its file.

Usage: python3 check_citations.py [--quiet] [--skip File.lean ...]\n(run from anywhere; --skip leaves out a Lean file by base name)
"""
import glob
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..'))
LEAN = os.path.join(HERE, 'SafetyMargins')


def relative(path, top):
    """`path` from `top`, with `/` on every system."""
    return os.path.relpath(path, top).replace(os.sep, '/')


BY_NAME = {}
for d in ('src', 'include'):
    for p in glob.glob(os.path.join(ROOT, d, '**', '*'), recursive=True):
        if os.path.isfile(p):
            BY_NAME.setdefault(os.path.basename(p), []).append(
                relative(p, ROOT))

ARCH = {'Arm64': 'arm64', 'Haswell': 'haswell', 'Icelake': 'icelake',
        'Lasx': 'lasx', 'Lsx': 'lsx', 'Ppc64': 'ppc64', 'Rvv': 'rvv',
        'Westmere': 'westmere'}
UNRESOLVED = '?'


def comments(txt):
    """(start, end) of the comment regions of a Lean file."""
    i, n = 0, len(txt)
    while i < n:
        if txt.startswith('/-', i):
            depth, j = 1, i + 2
            while j < n and depth:
                if txt.startswith('/-', j):
                    depth, j = depth + 1, j + 2
                elif txt.startswith('-/', j):
                    depth, j = depth - 1, j + 2
                else:
                    j += 1
            yield i, j
            i = j
        elif txt.startswith('--', i):
            j = txt.find('\n', i)
            j = n if j < 0 else j
            yield i, j
            i = j
        elif txt[i] == '"':
            j = i + 1
            while j < n and txt[j] != '"':
                j += 2 if txt[j] == '\\' else 1
            i = j + 1
        else:
            i += 1


PATH = re.compile(r'((?:src|include)/[\w/.\-]+\.(?:cpp|h)(?:@[0-9a-f]{8,40})?)'
                  r'|\b([\w\-]+\.(?:inl\.cpp|inl\.h|cpp|h)\b(?:@[0-9a-f]{8,40})?)')
NUM = re.compile(r'(?:(?:(?<=\.cpp)|(?<=\.h)|(?<=@[0-9a-f]{8})|(?<![\w.]))(?<!0x):'
                 r'|(?<=\d)(?:/|,\s+and\s+|,\s+|\s+and\s+)|\blines?\s+)'
                 r'(\d+)(?!\d|-[a-zA-Z])(?:[-–](\d+))?')
# A list continuation counts only after a citation: `:N/M`, `:N and M`,
# `lines N, M` (`:N, 8, 6` is a line and two counts, so `, M` needs `lines`).
CHAIN = re.compile(r'(?::\d+(?:-\d+)?(?:(?:/|\s+and\s+)\d+(?:-\d+)?)*'
                   r'|\blines?\s+\d+(?:-\d+)?'
                   r'(?:(?:/|,\s+and\s+|,\s+|\s+and\s+)\d+(?:-\d+)?)*)$')
LINES = re.compile(r'\blines?\s+\d+(?:-\d+)?'
                   r'(?:(?:/|,\s+and\s+|,\s+|\s+and\s+)\d+(?:-\d+)?)*$')
# `:N (`_with_errors`), loop`: the name of a function may come first.
LABEL = r'(?:[\s,(]*`\w+`\)?(?:\s+and\s+:\d+)?)*'
COND = re.compile(r'^' + LABEL + r'[\s,)]*loop\b|^[\s,)]*(?:`(?:while|for)\b'
                  r'|`[^`\n]*(?:<=|>=|<|>|!=)[^`\n]*`)')
# `loop (:N)`, `loop at :N`, but not `before the loop (:N)` / `after the loop`.
LOOP_BEFORE = re.compile(r'(?<!before the )(?<!after the )(?<!Before the )'
                         r'(?<!After the )loop[^.;:`]{0,12}$')
# `the loop `while (...)` (:N)`: the loop test is quoted before the citation.
TEST_BEFORE = re.compile(r'\bloop\s+`(?:while|for)\b[^`]*`[\s(]*$')


def resolve(name, lean):
    name, at, rev = name.partition('@')
    found = resolve_name(name, lean)
    return found and found + at + rev


def resolve_name(name, lean):
    cands = BY_NAME.get(name, [])
    if len(cands) == 1:
        return cands[0]
    arch = next((v for k, v in ARCH.items()
                 if os.path.basename(lean).startswith(k)), None)
    for c in cands:
        if arch and c.startswith('src/%s/' % arch):
            return c
    return None


def citations(skip=()):
    files = sorted(glob.glob(os.path.join(LEAN, '**', '*.lean'),
                             recursive=True))
    for f in files:
        if os.path.basename(f) in skip:
            continue
        txt = open(f, encoding='utf-8').read()
        cur = None
        for a, b in comments(txt):
            seg = txt[a:b]
            toks = sorted([(m.start(), 'p', m) for m in PATH.finditer(seg)] +
                          [(m.start(), 'n', m) for m in NUM.finditer(seg)],
                          key=lambda t: t[0])
            path = None
            for pos, kind, m in toks:
                if kind == 'p':
                    path = m
                    cur = (m.group(1) or resolve(m.group(2), f)
                           or UNRESOLVED + m.group(2))
                    continue
                if cur is None:
                    continue  # a number with no file named before it
                sep = m.group(0)[0]
                if (sep == '/' or sep == ',' or sep.isspace()) and not CHAIN.search(seg[:pos]):
                    continue  # `0/1`: not a list of lines
                if sep == ',' and not LINES.search(seg[:pos]):
                    continue  # `(:72, 8, 6)`: a line, then two counts
                lo = int(m.group(1))
                hi = int(m.group(2)) if m.group(2) else lo
                after = seg[m.end():m.end() + 120]
                # `loop (src/...cpp:N)`: look before the path, not inside it.
                at = path.start() if path and path.end() == pos else pos
                before = seg[max(0, at - 40):at].rstrip('`')
                quoted = seg[max(0, at - 160):at]
                loop = bool(COND.match(after) or LOOP_BEFORE.search(before)
                            or TEST_BEFORE.search(quoted)
                            or re.match(r'^[\s(]*`(?:while|for)\b', after))
                yield dict(lean=relative(f, HERE),
                           line=txt.count('\n', 0, a + pos) + 1,
                           file=cur, lo=lo, hi=hi, loop=loop)


def read_lines(path, rev):
    """Lines of `path` in the working tree, or at commit `rev`."""
    if rev:
        r = subprocess.run(['git', '-C', ROOT, 'show', rev + ':' + path],
                           capture_output=True, encoding='utf-8')
        return r.stdout.splitlines() if r.returncode == 0 else None
    full = os.path.join(ROOT, path)
    if not os.path.exists(full):
        return None
    return open(full, encoding='utf-8').read().splitlines()


def main():
    quiet = '--quiet' in sys.argv
    skip = [a for i, a in enumerate(sys.argv)
            if i > 0 and sys.argv[i - 1] == '--skip']
    bad = n = nloop = 0
    cache = {}
    for c in citations(skip):
        n += 1
        if c['file'].startswith(UNRESOLVED):
            print('UNRESOLVED %s:%d %s:%d' % (c['lean'], c['line'],
                                              c['file'][1:], c['lo']))
            bad += 1
            continue
        path, _, rev = c['file'].partition('@')
        if c['file'] not in cache:
            cache[c['file']] = read_lines(path, rev)
        lines = cache[c['file']]
        if lines is None:
            print('MISSING FILE %s:%d %s' % (c['lean'], c['line'], c['file']))
            bad += 1
            continue
        rng = '%d' % c['lo'] + ('-%d' % c['hi'] if c['hi'] != c['lo'] else '')
        texts = []
        for k in sorted({c['lo'], c['hi']}):
            if k > len(lines) or k < 1:
                print('PAST END %s:%d %s:%d' % (c['lean'], c['line'],
                                                c['file'], k))
                bad += 1
                texts.append('<past end>')
            else:
                texts.append(lines[k - 1].strip())
        status = ''
        if c['loop']:
            nloop += 1
            if re.search(r'\b(?:while|for)\b', texts[0]):
                status = '[loop ok] '
            else:
                status = '[LOOP FAIL] '
                bad += 1
        if not quiet or status.startswith('[LOOP FAIL'):
            print('%s%s:%d  %s:%s' % (status, c['lean'], c['line'],
                                      c['file'], rng))
            for t in texts:
                print('    | ' + t[:110])
    print('%d citations, %d of loop tests, %d failures' % (n, nloop, bad))
    sys.exit(1 if bad else 0)


if __name__ == '__main__':
    main()
