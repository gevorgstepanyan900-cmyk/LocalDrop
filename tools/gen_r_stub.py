# usage: gen_r_stub.py <android folder> <out.kt> - a stand-in for the generated R class, only for compile checks without Gradle.
import os, re, glob
import sys
res = os.path.join(sys.argv[1], 'app/src/main/res')
groups = {}
def add(kind, name): groups.setdefault(kind, []).append(name)
for f in glob.glob(res + '/values/*.xml'):
    s = open(f, encoding='utf-8').read()
    for kind, name in re.findall(r'<(string|color|style) name="([^"]+)"', s): add(kind, name)
for d in glob.glob(res + '/*'):
    base = os.path.basename(d).split('-')[0]
    if base in ('drawable', 'mipmap'):
        for f in os.listdir(d):
            n = os.path.splitext(f)[0]
            if n not in groups.get(base, []): add(base, n)
out = ['package com.localdesk.app', 'object R {']
k = 0
for g, names in groups.items():
    out.append('    object %s {' % g)
    for n in names:
        k += 1
        out.append('        const val %s = %d' % (n.replace('.', '_'), 0x7f000000 + k))
    out.append('    }')
out.append('}')
open(sys.argv[2], 'w').write('\n'.join(out))
print(k, 'resources')
