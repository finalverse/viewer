#!/usr/bin/env python3
"""Relink the macOS Viewer shell against an existing compatible dependency build.

No downloads, dependency installation, original build mutation, signing or publication.
The build receipt explicitly records reuse; this is not a clean-room release build.
"""
import argparse
import hashlib
import json
from pathlib import Path
import shlex
import shutil
import subprocess


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--baseline-log', required=True, type=Path)
    parser.add_argument('--baseline-tree', required=True, type=Path)
    parser.add_argument('--output', required=True, type=Path)
    args = parser.parse_args()
    source = Path(__file__).resolve().parents[2]
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=True)
    commands = []
    for line in args.baseline_log.read_text().splitlines():
        if ('/usr/bin/clang -x c++' in line and 'llfloaterfinalverseshell.cpp' in line) or ('/usr/bin/clang++ -Xlinker' in line and 'LinkFileList' in line):
            commands.append(shlex.split(line))
    if len(commands) != 2:
        raise ValueError('Need exactly one shell compile and one executable link command')
    for command in commands:
        for i, arg in enumerate(command):
            if arg.endswith('llfloaterfinalverseshell.cpp'):
                command[i] = str(source / 'indra/newview/llfloaterfinalverseshell.cpp')
            elif arg.endswith(('llfloaterfinalverseshell.d', 'llfloaterfinalverseshell.dia', 'llfloaterfinalverseshell.o', '_lto.o', '_dependency_info.dat')):
                command[i] = str(out / Path(arg).name)
            elif '/Contents/MacOS/Finalverse Preview' in arg:
                bundle = Path(arg).parents[2]
                target = out / bundle.name
                if not target.exists():
                    subprocess.run(['cp', '-cR', str(bundle), str(target)], check=True)
                command[i] = str(target / 'Contents/MacOS/Finalverse Preview')
        subprocess.run(command, cwd=args.baseline_tree.resolve() / 'indra', check=True)
    app = out / 'Finalverse Preview.app'
    strings = source / 'indra/newview/app_settings/finalverse_strings.json'
    shutil.copy2(strings, app / 'Contents/Resources/app_settings/finalverse_strings.json')
    receipt = {
        'schema': 'finalverse.viewer-incremental-build/1',
        'source_head': subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=source, text=True).strip(),
        'source_dirty': subprocess.check_output(['git', 'status', '--porcelain'], cwd=source, text=True).splitlines(),
        'baseline_tree': str(args.baseline_tree.resolve()),
        'baseline_log_sha256': digest(args.baseline_log),
        'app': str(app),
        'executable_sha256': digest(app / 'Contents/MacOS/Finalverse Preview'),
        'shell_sha256': digest(source / 'indra/newview/llfloaterfinalverseshell.cpp'),
        'layout_sha256': digest(source / 'indra/newview/llfinalverseshelllayout.h'),
        'classification_sha256': digest(source / 'indra/newview/llfinalverserealityclassification.h'),
        'strings_sha256': digest(strings),
        'history_session_sha256': digest(source / 'indra/newview/llfinalversehistorysession.h'),
        'commands': commands,
        'limitation': 'Reuses existing objects and dependency dylibs; not a clean build or signed release.',
    }
    (out / 'viewer-build-receipt.json').write_text(json.dumps(receipt, indent=2) + '\n')
    print(json.dumps({key: receipt[key] for key in ('app', 'executable_sha256', 'limitation')}))


if __name__ == '__main__':
    main()
