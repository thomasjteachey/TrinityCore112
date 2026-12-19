#!/usr/bin/env python3
"""Build the Centurion addons into the default UI (FrameXML) and stub out the old addons.

The CENTURION_* folders next to this tool stay the source. Each one's .toc says
which files load, in what order, and which globals it saves; this script turns
that into:

  out/Interface/FrameXML/<files>        the code, one flat name per file
  out/Interface/Centurion/<Name>/...    the media (textures, voice lines)
  out/Interface/FrameXML/CenturionSavedVariables.lua
                                        RegisterForSave for every saved global
  out/toc_block.txt                     the FrameXML.toc lines, in load order
  out/bindings_block.xml                <Binding> lines for FrameXML Bindings.xml
  out/stubs/CENTURION_*/                empty addons for addons.zip (see below)

With --toc and --bindings (the live FrameXML.toc / Bindings.xml) it also writes
out/Interface/FrameXML/FrameXML.toc and Bindings.xml with the blocks merged in.

Why stubs: the launcher only ever unzips addons.zip over Interface\\AddOns and
never deletes, so every player keeps the old folders. A stub keeps the folder's
.toc but lists no files, so the old code stops loading. It still names the
addon's SavedVariables: the client then loads the player's old settings file,
and the FrameXML copy (registered with RegisterForSave) picks the values up and
saves them in its own file from then on. Rift's stub also carries an empty
Bindings.xml, which the client loads from any enabled addon folder.

usage: build_framexml.py [--toc FrameXML.toc --bindings Bindings.xml] [--out DIR]
"""
import argparse
import os
import re
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.dirname(HERE)

# Moved into FrameXML, in load order.
MODULES = [
    'CENTURION_AbsorbBar', 'CENTURION_AllStar', 'CENTURION_Arbitration',
    'CENTURION_ArenaMaster', 'CENTURION_AutoAuction', 'CENTURION_BotMap',
    'CENTURION_BountyBoard', 'CENTURION_CharacterPane', 'CENTURION_ClassBoot',
    'CENTURION_DefaultOptions', 'CENTURION_Diminish', 'CENTURION_EnergyTicker',
    'CENTURION_GurubashiTimer', 'CENTURION_KeyBindingsProfiler', 'CENTURION_Mokgora',
    'CENTURION_Replay', 'CENTURION_Rift', 'CENTURION_TemporalTint',
    'CENTURION_Tooltips', 'CENTURION_VioletHold', 'CENTURION_WSGHelper',
    'CENTURION_ZoneBands',
    # Last: the option pages use hooks the modules above define.
    'CENTURION_Options',
]
# Never was an addon, so there is no old install to stub out.
NO_STUB = ['CENTURION_Options']
# Already done by FrameXML (BPlusItemQualityColors.lua, WorldStateFrame.lua):
# only stubbed, so old installs stop loading them.
STUB_ONLY = ['CENTURION_HeirloomColorFix', 'CENTURION_Scoreboard']
# GM tools: never shipped to players, left alone.
NOT_SHIPPED = ['CENTURION_BotStats', 'CENTURION_GMOnline']

CODE_EXT = ('.lua', '.xml', '.toc')
SKIP_DIRS = ('tests',)
SKIP_FILES = ('.txt', '.md', '.py')
TOC_MARKER = '## add new modules above here'
SAVED_FILE = 'CenturionSavedVariables.lua'


def read_toc(name):
    meta, files = {}, []
    path = os.path.join(SRC, name, name + '.toc')
    for line in open(path, encoding='utf-8-sig').read().splitlines():
        line = line.strip()
        if not line:
            continue
        if line.startswith('##'):
            key, _, value = line[2:].partition(':')
            meta[key.strip()] = value.strip()
        elif not line.startswith('#'):
            files.append(line.replace('/', '\\'))
    return meta, files


def saved_list(meta, key):
    return [v.strip() for v in meta.get(key, '').split(',') if v.strip()]


def flat_name(module, rel):
    base = rel.split('\\')[-1]
    if base.lower().startswith(module.lower()):
        return base
    return module + '_' + base


def media_root(module):
    return 'Interface\\Centurion\\' + module[len('CENTURION_'):]


MEDIA_RE = re.compile(r'Interface\\\\AddOns\\\\(CENTURION_\w+)\\\\', re.IGNORECASE)


def rewrite_media(text):
    return MEDIA_RE.sub(lambda m: media_root(m.group(1)).replace('\\', '\\\\') + '\\\\', text)


SCRIPT_RE = re.compile(r'<Script\s+file\s*=\s*"([^"]+)"\s*/>', re.IGNORECASE)


def expand_xml(module, rel):
    """An XML that only includes scripts becomes its script list."""
    text = open(os.path.join(SRC, module, rel), encoding='utf-8-sig').read()
    body = re.sub(r'<\?xml[^>]*>|<Ui[^>]*>|</Ui>|<!--.*?-->', '', text, flags=re.S)
    scripts = SCRIPT_RE.findall(body)
    if SCRIPT_RE.sub('', body).strip():
        sys.exit('%s\\%s has more than <Script> lines; teach build_framexml.py about it' % (module, rel))
    folder = os.path.dirname(rel)
    return [os.path.join(folder, s).replace('/', '\\') if folder else s.replace('/', '\\') for s in scripts]


# A file-scope `...` is the addon name and namespace; FrameXML passes nothing.
# (Unindented only: inside a function `...` is that function's arguments.)
VARARG_RE = re.compile(r'^local\s+[\w, ]+=\s*\.\.\.\s*(--.*)?$', re.M)


def build(out, live_toc, live_bindings):
    if os.path.isdir(out):
        shutil.rmtree(out)
    fx = os.path.join(out, 'Interface', 'FrameXML')
    os.makedirs(fx)
    toc_lines, seen, saved, saved_char, bindings = [SAVED_FILE], {}, [], [], []

    for module in MODULES:
        meta, files = read_toc(module)
        saved += saved_list(meta, 'SavedVariables')
        saved_char += saved_list(meta, 'SavedVariablesPerCharacter')
        expanded = []
        for rel in files:
            expanded += expand_xml(module, rel) if rel.lower().endswith('.xml') else [rel]
        for rel in expanded:
            if not rel.lower().endswith('.lua'):
                sys.exit('%s: %s is not a .lua' % (module, rel))
            src = os.path.join(SRC, module, rel)
            name = flat_name(module, rel)
            if name.lower() in seen:
                sys.exit('two files would be %s (%s, %s)' % (name, seen[name.lower()], module))
            seen[name.lower()] = module
            raw = open(src, 'rb').read()
            text = raw.decode('utf-8')
            if text.startswith('\ufeff'):
                text = text[1:]
            bad = VARARG_RE.search(text)
            if bad:
                sys.exit('%s: file-scope "..." left in %s: %s' % (module, rel, bad.group(0).strip()))
            text = rewrite_media(text)
            open(os.path.join(fx, name), 'wb').write(text.encode('utf-8'))
            toc_lines.append(name)

        # Media: everything that is not code keeps its place under the module's folder.
        base = os.path.join(SRC, module)
        for root, dirs, names in os.walk(base):
            dirs[:] = [d for d in dirs if d not in SKIP_DIRS]
            for n in names:
                if n.lower().endswith(CODE_EXT + SKIP_FILES):
                    continue
                rel = os.path.relpath(os.path.join(root, n), base)
                dest = os.path.join(out, *media_root(module).split('\\'), rel)
                os.makedirs(os.path.dirname(dest), exist_ok=True)
                shutil.copyfile(os.path.join(root, n), dest)

        bxml = os.path.join(base, 'Bindings.xml')
        if os.path.exists(bxml):
            body = open(bxml, encoding='utf-8-sig').read()
            inner = re.search(r'<Bindings>(.*)</Bindings>', body, re.S).group(1).strip('\r\n')
            bindings.append('\t<!-- %s -->\n%s' % (module, inner))

    # Every leftover reference to an addon folder would now point at nothing.
    for name in os.listdir(fx):
        left = re.search(r'Interface[\\/]+AddOns[\\/]+CENTURION', open(os.path.join(fx, name), encoding='utf-8').read(), re.I)
        if left:
            sys.exit('%s still points into Interface\\AddOns' % name)

    lines = ['-- Saved settings of the Centurion modules that used to be addons.',
             '-- Generated by clientedits/addons/_tools/build_framexml.py: edit the',
             '-- addon .toc files, not this list.',
             '--',
             '-- Their old addon folders stay behind as empty stubs that still name the',
             '-- same globals, so a player\'s old settings load once and are saved here',
             '-- (WTF\\Account\\<account>\\SavedVariables.lua, and the per-character file)',
             '-- from then on.', '']
    lines += ['RegisterForSave("%s");' % v for v in saved]
    lines += ['if ( RegisterForSavePerCharacter ) then']
    lines += ['\tRegisterForSavePerCharacter("%s");' % v for v in saved_char]
    lines += ['end', '']
    open(os.path.join(fx, SAVED_FILE), 'w', encoding='utf-8', newline='\r\n').write('\n'.join(lines))

    block = ['# Centurion modules (were CENTURION_* addons); build_framexml.py'] + toc_lines
    open(os.path.join(out, 'toc_block.txt'), 'w', encoding='utf-8', newline='\r\n').write('\n'.join(block) + '\n')
    bind_block = '\n'.join(bindings)
    open(os.path.join(out, 'bindings_block.xml'), 'w', encoding='utf-8', newline='\r\n').write(bind_block + '\n')

    if live_toc:
        text = open(live_toc, 'rb').read().decode('utf-8')
        nl = '\r\n' if '\r\n' in text else '\n'
        if '# Centurion modules' in text:
            sys.exit('the live FrameXML.toc already has the Centurion modules block')
        if text.count(TOC_MARKER) != 1:
            sys.exit('FrameXML.toc marker "%s" not found once' % TOC_MARKER)
        text = text.replace(TOC_MARKER, nl.join(block) + nl + nl + TOC_MARKER)
        open(os.path.join(fx, 'FrameXML.toc'), 'wb').write(text.encode('utf-8'))
    if live_bindings:
        text = open(live_bindings, 'rb').read().decode('utf-8')
        nl = '\r\n' if '\r\n' in text else '\n'
        if 'CENTURIONRIFT_SCORE' in text:
            sys.exit('the live Bindings.xml already has the Rift bindings')
        if text.count('</Bindings>') != 1:
            sys.exit('Bindings.xml: no single </Bindings>')
        text = text.replace('</Bindings>', bind_block.replace('\n', nl) + nl + '</Bindings>')
        open(os.path.join(fx, 'Bindings.xml'), 'wb').write(text.encode('utf-8'))

    # Stubs for addons.zip.
    stubbed = [m for m in MODULES if m not in NO_STUB] + STUB_ONLY
    for module in stubbed:
        meta, _ = read_toc(module)
        stub = os.path.join(out, 'stubs', module)
        os.makedirs(stub)
        title = meta.get('Title', module)
        toc = ['## Interface: 30300',
               '## Title: %s |cff808080(built in)|r' % title,
               '## Notes: Part of the Centurion UI now (Interface > Game > Centurion). '
               'This empty addon only carries your old saved settings over.']
        for key in ('SavedVariables', 'SavedVariablesPerCharacter'):
            if meta.get(key):
                toc.append('## %s: %s' % (key, meta[key]))
        open(os.path.join(stub, module + '.toc'), 'w', encoding='utf-8', newline='\r\n').write('\n'.join(toc) + '\n')
        if os.path.exists(os.path.join(SRC, module, 'Bindings.xml')):
            open(os.path.join(stub, 'Bindings.xml'), 'w', encoding='utf-8', newline='\r\n').write('<Bindings>\n</Bindings>\n')

    print('%d modules, %d FrameXML files, %d saved, %d per-character, %d stubs -> %s' % (
        len(MODULES), len(toc_lines), len(saved), len(saved_char), len(stubbed), out))


if __name__ == '__main__':
    ap = argparse.ArgumentParser()
    ap.add_argument('--toc')
    ap.add_argument('--bindings')
    ap.add_argument('--out', default=os.path.join(HERE, 'framexml_out'))
    a = ap.parse_args()
    listed = set(MODULES + STUB_ONLY + NOT_SHIPPED)
    unknown = [d for d in os.listdir(SRC) if d.startswith('CENTURION_') and d not in listed]
    if unknown:
        sys.exit('not in any list in build_framexml.py: %s' % ', '.join(unknown))
    build(a.out, a.toc, a.bindings)
