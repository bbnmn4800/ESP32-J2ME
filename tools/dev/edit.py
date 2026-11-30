#!/usr/bin/env python3
"""Exact-match source edits that keep a file's line endings (much of the VM is CRLF).

    python3 tools/dev/edit.py FILE <<'EOF'
    REPS = [("old text", "new text"), ...]      # each old text must occur exactly once (or ALL=True)
    EOF
"""
import sys
p = sys.argv[1]
b = open(p, 'rb').read()
crlf = b'\r\n' in b
t = b.decode('utf-8').replace('\r\n', '\n')
ns = {}
exec(sys.stdin.read(), ns)
for old, new in ns['REPS']:
    n = t.count(old)
    if n == 0 or (n != 1 and not ns.get('ALL')):
        sys.exit(f'{p}: {n} matches for: {old[:90]!r}')
    t = t.replace(old, new)
open(p, 'wb').write((t.replace('\n', '\r\n') if crlf else t).encode('utf-8'))
print('ok', p, len(ns['REPS']))
