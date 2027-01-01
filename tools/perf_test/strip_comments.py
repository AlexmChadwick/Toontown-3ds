#!/usr/bin/env python3
"""Print a C++ source file with every comment replaced by spaces.

Line and block comments are blanked but newlines are kept, so line-based
checks see the same line numbers as the source. String, character and raw
string literals pass through untouched, so a comment marker inside one is
not treated as a comment. Used by tools/perf_test/run.sh so a commented-out
call cannot satisfy a source guard.
"""
import os
import sys


def strip(text):
    out = []
    i = 0
    n = len(text)
    state = None  # None, 'line', 'block', 'string', 'char', 'raw'
    raw_end = ''
    while i < n:
        c = text[i]
        if state is None:
            if c == '/' and i + 1 < n and text[i + 1] == '/':
                state = 'line'
                out.append('  ')
                i += 2
                continue
            if c == '/' and i + 1 < n and text[i + 1] == '*':
                state = 'block'
                out.append('  ')
                i += 2
                continue
            if c == 'R' and i + 1 < n and text[i + 1] == '"':
                j = i + 2
                while j < n and text[j] != '(' and text[j] != '\n' and text[j] != ' ':
                    j += 1
                if j < n and text[j] == '(':
                    raw_end = ')' + text[i + 2:j] + '"'
                    state = 'raw'
                    out.append(text[i:j + 1])
                    i = j + 1
                    continue
            if c == '"':
                state = 'string'
            elif c == "'":
                state = 'char'
            out.append(c)
            i += 1
            continue
        if state == 'line':
            if c == '\n':
                state = None
                out.append(c)
            else:
                out.append(' ')
            i += 1
            continue
        if state == 'block':
            if c == '*' and i + 1 < n and text[i + 1] == '/':
                state = None
                out.append('  ')
                i += 2
                continue
            out.append('\n' if c == '\n' else ' ')
            i += 1
            continue
        if state in ('string', 'char'):
            out.append(c)
            if c == '\\' and i + 1 < n:
                out.append(text[i + 1])
                i += 2
                continue
            if (state == 'string' and c == '"') or (state == 'char' and c == "'"):
                state = None
            i += 1
            continue
        # raw string literal
        if text.startswith(raw_end, i):
            out.append(raw_end)
            i += len(raw_end)
            state = None
            continue
        out.append(c)
        i += 1
    return ''.join(out)


def main():
    if len(sys.argv) != 2:
        sys.stderr.write('usage: strip_comments.py <file>\n')
        sys.exit(2)
    with open(sys.argv[1], 'r', encoding='utf-8') as handle:
        text = strip(handle.read())
    try:
        sys.stdout.write(text)
        sys.stdout.flush()
    except BrokenPipeError:
        # The consumer exited early with its verdict. Stay quiet and let that
        # exit status stand instead of failing the pipeline under pipefail.
        devnull = os.open(os.devnull, os.O_WRONLY)
        os.dup2(devnull, sys.stdout.fileno())


main()
