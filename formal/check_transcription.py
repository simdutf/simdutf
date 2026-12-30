#!/usr/bin/env python3
"""Detect changes of the C++ code that the Lean models transcribe.

Lean does not read the C++. This script makes a change of the C++ visible: it
keeps a fingerprint of every C++ definition that the models describe, in
transcription.txt, and fails when one of them is not the same any more.

The definitions are the functions, tables, constants and macros that contain a
line cited in formal/safety_margins (as check_citations.py finds them), those
of LINEAR_TIME below for formal/linear_time, and everything in src/ and
include/ that they use, directly or not. An expression does not name the
operators and the conversions that it calls: all those of a class that is used
count as used. A definition of another kernel does not. The fingerprint covers
the tokens and the conditions (#if) around the definition, not the comments,
the layout or the position in the file. The #include lines are not checked.

A failure does not mean that a proof is wrong, and a success does not mean that
a model is right: somebody compared them. After a failure, compare the models
with the new code, update them and their proofs if needed, then record the new
fingerprints with --update.

Usage: check_transcription.py            check (exit status 1 on a difference)
       check_transcription.py --update   record the current fingerprints
       check_transcription.py --why NAME how the models reach a definition
"""
import collections
import glob
import hashlib
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
MANIFEST = os.path.join(HERE, 'transcription.txt')
sys.dont_write_bytecode = True
sys.path.insert(0, os.path.join(HERE, 'safety_margins'))
import check_citations  # noqa: E402

KERNELS = ('arm64', 'fallback', 'haswell', 'icelake', 'lasx', 'lsx', 'ppc64',
           'rvv', 'westmere')
# file: the definitions that formal/linear_time models (None: all of them).
LINEAR_TIME = {
    'include/simdutf/base64_implementation.h': None,
    'include/simdutf/scalar/base64.h': (
        r'find_end|base64_tail_decode_impl|base64_to_binary_details_safe_\w+'),
    'src/implementation.cpp': (
        r'atomic_base64_to_binary_safe_impl|convert_\w+_safe\w*'),
    'include/simdutf/scalar/latin1_to_utf8/latin1_to_utf8.h': (
        r'convert_safe\w*'),
    'include/simdutf/scalar/utf16_to_utf8/utf16_to_utf8.h': (
        r'convert_with_errors|convert_with_replacement_safe'),
    'src/generic/utf16_to_utf8/utf16_to_utf8_with_replacement.h': None,
}

TOKEN = re.compile(r'''
    (?P<space>\s+|\\\n)
  | (?P<comment>//(?:[^\n\\]|\\.|\\\n)*|/\*.*?\*/)
  | (?P<raw>R"(?P<delim>[^()\s]*)\(.*?\)(?P=delim)")
  | (?P<string>(?:u8|[uUL])?"(?:[^"\\\n]|\\.)*")
  | (?P<number>\.?\d(?:'?[\w.]|(?<=[eEpP])[+-])*)
  | (?P<char>(?:u8|[uUL])?'(?:[^'\\\n]|\\.)+')
  | (?P<word>[A-Za-z_]\w*)
  | (?P<punct>::|->|<<=|>>=|<<|[-+*/%&|^=!<>]=|&&|\|\||\+\+|--|\.\.\.|\#\#|.)
''', re.X | re.S)
NOT_A_NAME = {'noexcept', 'alignas', 'decltype', '__attribute__', 'requires',
              'static_assert', '__declspec', 'sizeof', 'defined'}


class ParseError(Exception):
    pass


def tokens(text):
    """(kind, text, line, end line); a directive is one `#` token."""
    out = []
    pos, line, start = 0, 1, True
    while pos < len(text):
        if start and text[pos] == '#':
            end = pos
            while True:
                end = text.find('\n', end)
                end = len(text) if end < 0 else end
                if text[end - 1] != '\\' or end == len(text):
                    break
                end += 1
            body = ' '.join(t[1] for t in tokens(' ' + text[pos + 1:end]))
            last = line + text.count('\n', pos, end)
            out.append(('#', body, line, last))
            pos, line = end, last
            continue
        m = TOKEN.match(text, pos)
        last = line + m.group(0).count('\n')
        if m.lastgroup == 'space':
            start = start or '\n' in m.group(0)
        elif m.lastgroup != 'comment':
            kind = 'string' if m.group('raw') else m.lastgroup
            out.append((kind, m.group(0), line, last))
            start = False
        pos, line = m.end(), last
    return out


class Definition:
    """`body` is false for what a name does not lead to: a declaration, or a
    data member, which is a part of its class."""

    def __init__(self, path, name, toks, body, scopes):
        self.path, self.name, self.body = path, name, body
        self.scopes = {s for s in scopes if s}
        self.first, self.last = toks[0][2], toks[-1][3]
        self.is_class = False
        self.is_operator = any(t[1] == 'operator' for t in toks) and (
            name.startswith('operator'))
        self.text = ''
        self.words = set()  # (what is before `::`, name)
        self.add(toks)

    def add(self, toks):
        self.text += ' '.join('#' + t[1] if t[0] == '#' else t[1]
                              for t in toks) + ' '
        for k, t in enumerate(toks):
            if t[0] == 'word':
                scope = (toks[k - 2][1] if k > 1 and toks[k - 1][1] == '::'
                         else None)
                self.words.add((scope, t[1]))
            elif t[0] == '#':
                self.words.update(
                    (m.group(1), m.group(2)) for m in re.finditer(
                        r'(?:(\w+) :: )?\b([A-Za-z_]\w*)', t[1]))


def item_name(toks):
    """The name that an item at namespace or class scope defines."""
    words = [t for t in toks if t[0] != '#']
    depth = angle = 0
    name = previous = None
    for k, (kind, text, _, _) in enumerate(words):
        if depth == 0 and angle == 0:
            if text == 'operator':
                return 'operator' + words[k + 1][1]
            if text == '(' and previous and previous not in NOT_A_NAME:
                name = previous
            if name and text in (':', '{', ';'):
                return name
            if not name and text in ('=', '[', '{', ';'):
                return previous
        if text in ('(', '[', '{'):
            depth += 1
        elif text in (')', ']', '}'):
            depth -= 1
        elif depth == 0 and text == '<' and previous == 'template':
            angle = 1
        elif angle and text == '<':
            angle += 1
        elif angle and text in ('>', '>>'):
            angle -= len(text)
        if kind == 'word':
            previous = text
        elif text not in ('::', '~', ']') and depth == 0:
            previous = previous if text in ('[',) else None
    return name or previous


def class_name(item):
    """The name in `template <...> struct name<...> : ...`."""
    words = [t for t in item if t[0] != '#']
    name, angle, found = None, 0, False
    for k, (kind, text, _, _) in enumerate(words):
        if text == '<' and k and words[k - 1][1] == 'template':
            angle = 1
        elif angle:
            angle += (text == '<') - (len(text) if text in ('>', '>>') else 0)
        elif text in ('struct', 'class', 'union'):
            found = True
        elif found and text in ('<', ':'):
            break
        elif found and kind == 'word' and text != 'final':
            name = text
    return name or '?'


def opens_scope(item):
    """Whether `{` after `item` opens a namespace or a class."""
    words = [t[1] for t in item if t[0] != '#']
    if re.search(r'\bnamespace(?: \w+(?: :: \w+)*)?$', ' '.join(words)):
        return True
    if len(words) >= 2 and words[-2] == 'extern':
        return True
    depth = angle = 0
    for k, w in enumerate(words):
        if w == '<' and k and words[k - 1] == 'template':
            angle = 1
        elif angle:
            angle += (w == '<') - (len(w) if w in ('>', '>>') else 0)
        elif w == 'enum':
            return False
        elif w in ('struct', 'class', 'union') and depth == 0:
            return '(' not in words[k:] and '=' not in words[k:]
        elif w in '([':
            depth += 1
        elif w in ')]':
            depth -= 1
    return False


def definitions(path):
    """The definitions of a file, in order."""
    # A scope is (name, its Definition if it is a class). A condition is
    # (scopes and depth before it, the directives up to the current branch).
    toks = tokens(open(os.path.join(ROOT, path), encoding='utf-8').read())
    out, item = [], []
    scopes, depth = (), 0  # classes and namespaces; brackets of the item
    conditions, guard = [], []  # guard: around the start of the item

    def close(body):
        nonlocal item
        if any(t[0] != '#' and t[1] != ';' for t in item):
            words = [t[1] for t in item if t[0] != '#']
            owner = scopes[-1][1] if scopes else None
            if owner and '(' not in words[:words.index('=')
                                          if '=' in words else None] and not (
                    {'static', 'using', 'enum', 'typedef'} & set(words)):
                owner.add(item + guard)
                body = False
            out.append(Definition(path, item_name(item) or '?', item, body,
                                  [s[0] for s in scopes]))
            out[-1].add(guard)
        item = []

    for k, t in enumerate(toks):
        kind, text = t[0], t[1]
        if not item:
            guard = [d for c in conditions for d in c[2]]
        if kind == '#':
            word = text.split(' ')[0] if text else ''
            if word == 'define':
                if k and toks[k - 1][:2] == ('#', 'ifndef' + text[6:]):
                    conditions[-1][2].clear()  # an include guard
                d = Definition(path, text.split(' ')[1], [t], True, [])
                d.add([d for c in conditions for d in c[2]])
                out.append(d)
            elif word in ('if', 'ifdef', 'ifndef'):
                conditions.append((scopes, depth, [t]))
            elif word in ('else', 'elif'):
                scopes, depth = conditions[-1][:2]
                conditions[-1][2].append(t)
            elif word == 'endif':
                conditions.pop()
            if item and word != 'define':
                item.append(t)
            continue
        if depth == 0 and text == '{' and opens_scope(item):
            words = [x[1] for x in item if x[0] == 'word']
            if {'struct', 'class', 'union'} & set(words):
                name = class_name(item)
                d = Definition(path, name, item + [t], True,
                               [s[0] for s in scopes])
                d.is_class = True
                d.add(guard)
                out.append(d)
                scopes += ((name, d),)
            else:
                spelled = ' '.join(x[1] for x in item).split('namespace')[-1]
                scopes += ((spelled.strip(), None),)
            item = []
            continue
        if depth == 0 and text == '}':
            if not scopes:
                raise ParseError('%s:%d: unexpected }' % (path, t[2]))
            scopes = scopes[:-1]
            item = []
            continue
        item.append(t)
        if text in ('(', '[', '{'):
            depth += 1
        elif text in (')', ']', '}'):
            depth -= 1
            if depth < 0:
                raise ParseError('%s:%d: unexpected %s' % (path, t[2], text))
            if depth == 0 and text == '}':
                following = next((x[1] for x in toks[k + 1:] if x[0] != '#'),
                                 '')
                if following not in (';', ',', '{', '(', ')', '.'):
                    close(True)
        elif text == ';' and depth == 0:
            words = [x[1] for x in item]
            close('{' in words or '=' in words or words[0] == 'using')
    if scopes or depth or conditions:
        raise ParseError('%s: unbalanced at the end' % path)
    return out


def kernel(path):
    m = re.match(r'src/(?:simdutf/)?(\w+)[./]', path)
    return m.group(1) if m and m.group(1) in KERNELS else None


def closure():
    """{(path, name): [definitions]}, {(path, name): why}, unplaced lines."""
    by_file, by_name = {}, collections.defaultdict(set)
    for top in ('src', 'include'):
        for p in sorted(glob.glob(os.path.join(ROOT, top, '**', '*'),
                                  recursive=True)):
            if p.endswith(('.h', '.cpp')):
                path = check_citations.relative(p, ROOT)
                by_file[path] = definitions(path)
    groups = collections.defaultdict(list)
    for path, defs in by_file.items():
        for d in defs:
            groups[path, d.name].append(d)
            if d.body:
                by_name[d.name].add((path, d.name))
            if d.text.startswith('enum '):  # its values are names too
                for _, word in d.words - {(None, 'enum'), (None, 'class')}:
                    by_name[word].add((path, d.name))
    by_name.pop('enum', None)
    classes = {d.name for defs in groups.values() for d in defs
               if d.is_class}
    operators = collections.defaultdict(set)  # class: those that involve it
    for key, defs in groups.items():
        for d in defs:
            if d.is_operator and d.body:
                for name in classes & (d.scopes | {w for _, w in d.words}):
                    operators[name].add(key)
    # `scalar::f` is not another f; `ops::f`, of a template argument, may be.
    namespaces = {s for defs in groups.values() for d in defs
                  for s in d.scopes} - set(by_name)
    why, problems = {}, []
    for c in check_citations.citations():
        path = c['file']
        if path not in by_file:
            problems.append('%s:%d cites %s' % (c['lean'], c['line'], path))
            continue
        hit = [d for d in by_file[path]
               if d.first <= c['hi'] and d.last >= c['lo']]
        if not hit:  # a comment or a condition: what comes after it
            hit = [d for d in by_file[path] if d.first > c['hi']][:1]
        for d in hit:
            why.setdefault((path, d.name), 'safety_margins/' + c['lean'])
    for path, names in LINEAR_TIME.items():
        for d in by_file.get(path, []):
            if names is None or re.fullmatch(names, d.name):
                why.setdefault((path, d.name), 'linear_time')
    todo = collections.deque(why)
    while todo:
        key = todo.popleft()
        mine = kernel(key[0])
        for other in sorted(operators.get(key[1], ())):
            theirs = kernel(other[0])
            if other not in why and not (mine and theirs and mine != theirs):
                why[other] = key
                todo.append(other)
        for scope, word in sorted(
                set().union(*(d.words for d in groups[key])),
                key=lambda w: (w[1], w[0] or '')):
            for other in by_name.get(word, ()):
                theirs = kernel(other[0])
                if other in why or mine and theirs and mine != theirs:
                    continue
                if scope in namespaces and not any(
                        scope in d.scopes for d in groups[other]):
                    continue
                why[other] = key
                todo.append(other)
    return {k: groups[k] for k in why}, why, problems


def fingerprint(defs):
    text = '\n'.join(d.text for d in defs)
    return hashlib.sha256(text.encode()).hexdigest()[:16]


def chain(key, why):
    out = []
    while isinstance(key, tuple):
        out.append('%s (%s)' % (key[1], key[0]))
        key = why[key]
    return ' <- '.join(out + [key])


def main():
    args = sys.argv[1:]
    try:
        groups, why, problems = closure()
    except ParseError as e:
        sys.exit('cannot read %s' % e)
    if args[:1] == ['--why'] and len(args) == 2:
        for key in sorted(k for k in why if k[1] == args[1]):
            print(chain(key, why))
        return
    if args not in ([], ['--update']):
        sys.exit(__doc__)
    if problems:
        sys.exit('not in src/ or include/:\n' + '\n'.join(problems))
    now = {k: fingerprint(v) for k, v in groups.items()}
    if args:
        with open(MANIFEST, 'w', encoding='utf-8', newline='\n') as f:
            f.write('# Written by check_transcription.py --update.\n')
            path = None
            for key in sorted(now):
                if key[0] != path:
                    path = key[0]
                    f.write('\n%s\n' % path)
                f.write('  %s %s\n' % (now[key], key[1]))
        print('%d definitions recorded' % len(now))
        return
    then, path = {}, None
    for line in open(MANIFEST, encoding='utf-8'):
        if line.startswith('  '):
            value, name = line.split()
            then[path, name] = value
        elif line.strip() and not line.startswith('#'):
            path = line.strip()
    bad = 0
    for key in sorted(set(now) | set(then)):
        if now.get(key) == then.get(key):
            continue
        bad += 1
        what = ('CHANGED' if key in now and key in then else
                'NEW' if key in now else 'GONE')
        if key in now:
            print('%s %s:%d %s' % (what, key[0], groups[key][0].first, key[1]))
            print('    modelled by ' + chain(why[key], why)
                  if isinstance(why[key], tuple) else
                  '    modelled by formal/' + why[key])
        else:
            print('%s %s %s' % (what, key[0], key[1]))
    print('%d definitions, %d differences' % (len(now), bad))
    if bad:
        print('Compare the Lean models with this code (AGENTS.md), then run '
              'formal/check_transcription.py --update')
        sys.exit(1)


if __name__ == '__main__':
    main()
