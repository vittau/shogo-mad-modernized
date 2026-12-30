#!/usr/bin/env python3
"""Copy Monolith's Shogo v2.2 game source into the build tree, normalized for a
modern Clang build on macOS or Linux. The pristine source in third_party/ is never modified.

Steps, in order:
  1. Copy AppHeaders, Shared, ClientShellDLL, ObjectDLL, ClientRes, ServerRes, Misc.
  2. CRLF -> LF, and backslashes -> slashes inside #include lines.
  3. Apply each patches/*.hpatch (hashed patches, tools/hpatch.py), then any
     patches/*.patch (unified diff, -p1 relative to the copied tree; local only).
  4. On a file system that tells upper from lower case (Linux), #include names
     take the spelling of the file they mean ("dvector.h" is DVector.h). So
     make patches (update_patch.sh) on macOS, or they'd hold those changes too.

Usage: prepare_source.py SRC_DIR PATCH_DIR OUT_DIR
       prepare_source.py SRC_DIR --no-patches OUT_DIR   (baseline for making patches)
"""
import os, re, shutil, subprocess, sys

DIRS = ['AppHeaders', 'Shared', 'ClientShellDLL', 'ObjectDLL', 'ClientRes', 'ServerRes', 'Misc']
TEXT_EXT = {'.h', '.c', '.cpp', '.inl', '.rc', '.def'}
C_HEADERS = {'assert.h', 'ctype.h', 'math.h', 'memory.h', 'stdarg.h', 'stdio.h', 'stdlib.h', 'string.h', 'time.h'}
INCLUDE_RE = re.compile(r'^(\s*#\s*include\s*[<"])([^>"]+)([>"])', re.M)


def normalize(text):
    text = text.replace('\r\n', '\n').replace('\r', '\n')
    return INCLUDE_RE.sub(lambda m: m.group(1) + m.group(2).replace('\\', '/') + m.group(3), text)


def spelled(base, name, listing):
    """`name` as the files under `base` spell it, or None if there's no such file."""
    at, parts = base, []
    for part in name.split('/'):
        if part in ('.', '..'):
            parts.append(part)
            at = os.path.normpath(os.path.join(at, part))
            continue
        if at not in listing:
            listing[at] = os.listdir(at) if os.path.isdir(at) else []
        found = part if part in listing[at] else next((f for f in listing[at] if f.lower() == part.lower()), None)
        if not found:
            return None
        parts.append(found)
        at = os.path.join(at, found)
    return '/'.join(parts)


def match_include_case(out, extra_dirs):
    listing = {}
    for root, _, files in os.walk(out):
        for f in files:
            if os.path.splitext(f)[1].lower() not in TEXT_EXT:
                continue
            path = os.path.join(root, f)
            with open(path, 'r', encoding='latin-1', newline='') as fh:
                data = fh.read()
            dirs = [root] + extra_dirs + [os.path.join(out, d) for d in DIRS]

            def fix(m):
                names = [n for n in (spelled(d, m.group(2), listing) for d in dirs) if n]
                if not names and m.group(2).lower() in C_HEADERS:
                    names = [m.group(2).lower()]
                name = m.group(2) if m.group(2) in names or not names else names[0]
                return m.group(1) + name + m.group(3)

            fixed = INCLUDE_RE.sub(fix, data)
            if fixed != data:
                with open(path, 'w', encoding='latin-1', newline='') as fh:
                    fh.write(fixed)


def main():
    src, patch_dir, out = sys.argv[1:4]
    stamp = os.path.join(out, '.prepared')
    if os.path.isdir(out):
        shutil.rmtree(out)
    for d in DIRS:
        for root, _, files in os.walk(os.path.join(src, d)):
            rel = os.path.relpath(root, src)
            os.makedirs(os.path.join(out, rel), exist_ok=True)
            for f in files:
                s, t = os.path.join(root, f), os.path.join(out, rel, f)
                if os.path.splitext(f)[1].lower() in TEXT_EXT:
                    with open(s, 'r', encoding='latin-1', newline='') as fh:
                        data = normalize(fh.read())
                    with open(t, 'w', encoding='latin-1', newline='\n') as fh:
                        fh.write(data)
                else:
                    shutil.copyfile(s, t)
    names = sorted(os.listdir(patch_dir)) if os.path.isdir(patch_dir) else []
    if patch_dir == '--no-patches':
        names = []
    hashed = [p for p in names if p.endswith('.hpatch')]
    patches = [p for p in names if p.endswith('.patch')]
    hpatch = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'hpatch.py')
    for p in hashed:
        r = subprocess.run([sys.executable, '-I', hpatch, 'apply', os.path.join(patch_dir, p), out],
                           capture_output=True, text=True)
        if r.returncode != 0:
            sys.exit(f'patch {p} failed:\n{r.stdout}{r.stderr}')
    for p in patches:
        r = subprocess.run(['patch', '-p1', '--forward', '--batch', '--no-backup-if-mismatch', '-d', out,
                            '-i', os.path.abspath(os.path.join(patch_dir, p))], capture_output=True, text=True)
        if r.returncode != 0:
            sys.exit(f'patch {p} failed:\n{r.stdout}{r.stderr}')
    open(stamp, 'w').write('\n'.join(hashed + patches) + '\n')
    if not os.path.exists(stamp.upper()) or os.environ.get('SHOGO_MATCH_CASE'):
        compat = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'compat', 'include')
        match_include_case(out, [compat])
    print(f'prepared {out} ({len(hashed) + len(patches)} patches)')


if __name__ == '__main__':
    main()
