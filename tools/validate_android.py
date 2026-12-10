#!/usr/bin/env python3
"""Static checks of the Android project without Gradle: XML is well-formed, every resource that the code / manifest uses
exists, both languages have the same strings with the same placeholders, class names in the manifest exist.
usage: tools/validate_android.py [android folder] [optional file with the list of valid android:* attributes]"""
import glob, os, re, sys
import xml.etree.ElementTree as ET

root = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), '..', 'android')
attrs_file = sys.argv[2] if len(sys.argv) > 2 else None
res = os.path.join(root, 'app/src/main/res')
src = os.path.join(root, 'app/src/main/java')
manifest = os.path.join(root, 'app/src/main/AndroidManifest.xml')
errors, notes = [], []

# 1. well-formed XML
for f in glob.glob(res + '/**/*.xml', recursive=True) + [manifest]:
    try:
        ET.parse(f)
    except ET.ParseError as e:
        errors.append(f'{os.path.relpath(f, root)}: not well-formed XML ({e})')

# 2. what exists
have = {'string': {}, 'color': set(), 'style': set(), 'drawable': set(), 'mipmap': set()}
for f in glob.glob(res + '/values*/strings.xml'):
    lang = os.path.basename(os.path.dirname(f))
    for el in ET.parse(f).getroot().findall('string'):
        have['string'].setdefault(lang, {})[el.get('name')] = el.text or ''
for f in glob.glob(res + '/values/*.xml'):
    r = ET.parse(f).getroot()
    have['color'] |= {e.get('name') for e in r.findall('color')}
    have['style'] |= {e.get('name') for e in r.findall('style')}
for kind in ('drawable', 'mipmap'):
    for f in glob.glob(f'{res}/{kind}*/*'):
        have[kind].add(os.path.basename(f).rsplit('.', 1)[0])

# 3. both languages: same keys, same placeholders
langs = have['string']
base = langs.get('values', {})
ph = lambda s: sorted(re.findall(r'%(?:\d+\$)?[sd%]', s))
for lang, table in langs.items():
    if lang == 'values': continue
    for k in base:
        if k not in table: errors.append(f'{lang}/strings.xml: missing "{k}"')
        elif ph(base[k]) != ph(table[k]): errors.append(f'{lang}/strings.xml: placeholders of "{k}" differ: {ph(base[k])} vs {ph(table[k])}')
        elif not table[k].strip(): errors.append(f'{lang}/strings.xml: "{k}" is empty')
    for k in table:
        if k not in base: errors.append(f'{lang}/strings.xml: "{k}" does not exist in the default language')
for k, v in base.items():
    for m in re.findall(r'%\d*[a-z]', v):
        if '$' not in m and v.count('%') > 1 and m != '%%': errors.append(f'values/strings.xml: "{k}" mixes numbered and plain placeholders')

# 4. code uses only existing resources
used = {}
for f in glob.glob(src + '/**/*.kt', recursive=True):
    t = open(f, encoding='utf-8').read()
    for kind, name in re.findall(r'(?<!android\.)\bR\.(string|color|drawable|mipmap|style)\.(\w+)', t):  # android.R.* are the system's own
        used.setdefault(kind, set()).add(name)
for kind, names in used.items():
    for n in sorted(names):
        ok = n in base if kind == 'string' else n in have[kind]
        if not ok: errors.append(f'code uses R.{kind}.{n} but it does not exist')

# 5. manifest
mt = open(manifest, encoding='utf-8').read()
for kind, name in re.findall(r'@(string|color|drawable|mipmap|style)/(\w+)', mt):
    ok = name in base if kind == 'string' else name in have[kind]
    if not ok: errors.append(f'AndroidManifest.xml: @{kind}/{name} does not exist')
pkg = None
for f in glob.glob(os.path.join(root, 'app/build.gradle.kts')):
    m = re.search(r'namespace\s*=\s*"([\w.]+)"', open(f, encoding='utf-8').read())
    pkg = m.group(1) if m else None
for cls in re.findall(r'android:name="\.(\w+)"', mt):
    found = False
    for f in glob.glob(src + '/**/*.kt', recursive=True):
        if re.search(rf'\bclass {cls}\b', open(f, encoding='utf-8').read()): found = True
    if not found: errors.append(f'AndroidManifest.xml: class {cls} was not found in the sources')
for a in re.findall(r'android:name="(android\.permission\.\w+)"', mt):
    pass
if attrs_file and os.path.exists(attrs_file):
    valid = set(open(attrs_file).read().split())
    for f in glob.glob(res + '/**/*.xml', recursive=True) + [manifest]:
        for a in set(re.findall(r'android:([A-Za-z0-9_]+)=', open(f, encoding='utf-8').read())):
            if a not in valid: errors.append(f'{os.path.relpath(f, root)}: unknown attribute android:{a}')

# 6. launcher icons for every density
for d in ('mdpi', 'hdpi', 'xhdpi', 'xxhdpi', 'xxxhdpi'):
    if not os.path.exists(f'{res}/mipmap-{d}/ic_launcher.png'): errors.append(f'missing mipmap-{d}/ic_launcher.png')
if not os.path.exists(f'{res}/mipmap-anydpi-v26/ic_launcher.xml'): errors.append('missing the adaptive icon')

unused = sorted(n for n in base if n not in used.get('string', set()))
print('strings:', {l: len(t) for l, t in langs.items()}, '| unused strings (harmless):', unused)
print('RESOURCE VALIDATION:', 'OK - no problems' if not errors else f'{len(errors)} PROBLEM(S)')
for e in errors: print('  -', e)
sys.exit(1 if errors else 0)
