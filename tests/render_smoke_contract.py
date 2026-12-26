#!/usr/bin/env python3
"""Exercise the desktop runner twice under a shared, nonempty output directory."""
import argparse
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
APPS = ('Prehistoric', 'PrehistoricEditor', 'FPSGame')


def run(args, output, mode, marker, *extra):
    previous = set(output.iterdir())
    command = [sys.executable, str(ROOT / 'tests/temporal_render_smoke.py'),
               '--build-dir', str(args.build_dir), '--config', args.config, '--output', str(output), '--app',
               'Prehistoric',
               '--api', 'Vulkan', mode, *extra]
    subprocess.run(command, check=True)
    created = set(output.iterdir()) - previous
    if len(created) != 1 or not next(iter(created)).is_dir():
        raise AssertionError('The driver must isolate each run in a new directory')
    directory = created.pop()
    if marker not in (directory / 'run.log').read_text(errors='replace'):
        raise AssertionError(f'Driver did not finish {mode}')
    return directory


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--build-dir', type=Path, required=True)
    parser.add_argument('--config', default='Debug')
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix='render smoke contract ') as temporary:
        output = Path(temporary)
        sentinels = [output / '4.ppm', output / 'run.log', output / 'worlds.txt']
        for path in sentinels:
            path.write_bytes(b'preserve this file')
        try:
            worlds = run(args, output, '--world-suite', 'WORLD SUITE PASS')
            manifest = (worlds / 'worlds.txt').read_text().splitlines()
            expected = sorted(str(path.resolve()) for app in APPS
                              for path in (ROOT / app / 'res/world').rglob('*')
                              if path.suffix in ('.json', '.wrld'))
            if manifest != expected:
                raise AssertionError('Incomplete world manifest')
            log = (worlds / 'run.log').read_text(errors='replace')
            if any(f'WORLD RENDER PASS: {world}' not in log for world in expected):
                raise AssertionError('Missing rendered world')
            run(args, output, '--benchmark', 'TEMPORAL PASS: steady benchmark',
                '--warmup', '2', '--frames', '2', '--no-gi')
            if (worlds / 'run.log').read_text(errors='replace') != log:
                raise AssertionError('Second run modified first run')
        finally:
            for path in sentinels:
                if not path.exists() or path.read_bytes() != b'preserve this file':
                    raise AssertionError(f'Overwrote unrelated {path.name}')
    print('Render driver output isolation and selection passed')


if __name__ == '__main__':
    main()
