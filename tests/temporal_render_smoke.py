#!/usr/bin/env python3
"""Build an optional CMake render target and run it with isolated project data.
Requires an interactive desktop and the Vulkan SDK for Vulkan validation/captures.
Leaves project settings/worlds untouched. This is not a substitute for visual review.
"""
import argparse
import json
import os
import shutil
import subprocess
import tempfile
from dataclasses import dataclass
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


@dataclass(frozen=True)
class Driver:
    marker: str
    description: str = ''
    frames: str = '4,12,17,25,31,39,48,54,62'
    timeout: int = 180


DRIVERS = {
    'vulkan-lifetime': Driver('LIFETIME PASS', 'Inject Vulkan pass creation failures', frames=''),
    'temporal': Driver('TEMPORAL PASS: lifecycle'),
    'benchmark': Driver('TEMPORAL PASS: steady benchmark', 'Measure four steady effect modes', frames='', timeout=300),
    'render-controls': Driver('CONTROLS PASS', 'Exercise shared rendering keyboard shortcuts'),
    'voxel-scroll': Driver('VOXEL SCROLL PASS', 'Compare incremental voxel scrolling with full rebakes',
                           frames='4,12,17,19,20,21,22'),
    'voxel-visual': Driver('VOXEL VISUAL PASS', 'Capture GI off/on and occupancy in the real scene'),
    'terrain-voxels': Driver('TERRAIN PASS', 'Check optional terrain voxel coverage and lifecycle'),
    'world-suite': Driver('WORLD SUITE PASS', 'Load, round-trip and render all checked-in worlds',
                          frames='2,3,4,12,17,25,31,39,48,54,62', timeout=600),
}


def build_driver(build, target, config, output):
    with (output / 'build.log').open('w') as log:
        command = ['cmake', '--build', str(build), '--config', config, '--parallel', '4', '--target', target]
        result = subprocess.run(command, stdout=log, stderr=subprocess.STDOUT)
    if result.returncode:
        raise SystemExit(f'Could not build {target}. See {output / "build.log"}')
    descriptor = build / 'render-tests' / config / f'{target}.txt'
    if not descriptor.is_file():
        raise SystemExit(f'Missing {descriptor}. Configure the build for {config} first.')
    return Path(descriptor.read_text().strip())


def parse_args():
    parser = argparse.ArgumentParser()
    parser.add_argument('--build-dir', type=Path, default=ROOT / 'build/debug')
    parser.add_argument('--config', default='Debug', help='CMake build configuration')
    parser.add_argument('--api', choices=['Vulkan', 'OpenGL'], default='Vulkan')
    parser.add_argument('--app', choices=['PrehistoricEditor', 'Prehistoric'], default='PrehistoricEditor')
    parser.add_argument('--samples', type=int, default=1)
    parser.add_argument('--width', type=int, default=640)
    parser.add_argument('--height', type=int, default=360)
    parser.add_argument('--output', type=Path, help='Parent directory for a fresh run directory')
    parser.add_argument('--world', type=Path, help='Optional diagnostic world to copy into the scratch app')
    parser.add_argument('--no-gi', action='store_true')
    parser.add_argument('--debug', type=int, choices=range(5), default=0)
    parser.add_argument('--water', action='store_true', help='Add water and exercise crossing the waterline')
    modes = parser.add_mutually_exclusive_group()
    parser.set_defaults(mode='temporal')
    for mode, driver in DRIVERS.items():
        if mode != 'temporal':
            modes.add_argument('--' + mode, dest='mode', action='store_const', const=mode, help=driver.description)
    parser.add_argument('--default-scene', action='store_true', help='Keep the sample application startup scene')
    parser.add_argument('--warmup', type=int, default=60, help='Warm-up frames per benchmark mode')
    parser.add_argument('--frames', type=int, default=120, help='Measured frames per benchmark mode')
    parser.add_argument('--moving-camera', action='store_true', help='Repeat a camera path in each benchmark mode')
    args = parser.parse_args()
    if args.mode == 'vulkan-lifetime' and args.api != 'Vulkan':
        parser.error('--vulkan-lifetime requires Vulkan')
    if args.default_scene and (args.app != 'Prehistoric' or args.mode not in ('render-controls', 'voxel-visual')):
        parser.error('--default-scene requires Prehistoric and a controls or voxel-visual test')
    if args.warmup < 2 or args.frames < 2:
        parser.error('--warmup and --frames must be at least 2')
    if args.mode == 'benchmark' and (args.water or args.debug):
        parser.error('Benchmark mode excludes lifecycle water mutations and diagnostic views')
    if args.moving_camera and args.mode != 'benchmark':
        parser.error('--moving-camera requires --benchmark')
    return args


def prepare_project(args, output):
    res = output / 'res'
    res.mkdir()
    for entry in (ROOT / args.app / 'res').iterdir():
        target_path = res / entry.name
        if entry.name in ('config', 'world'):
            shutil.copytree(entry, target_path)
        elif entry.name == 'profiling':
            target_path.mkdir()
        else:
            try:
                target_path.symlink_to(entry, target_is_directory=entry.is_dir())
            except OSError:
                # Windows can restrict symlink creation for non-administrator accounts.
                if entry.is_dir():
                    shutil.copytree(entry, target_path)
                else:
                    shutil.copy2(entry, target_path)
    config = res / 'config/settings.json'
    settings_data = json.loads(config.read_text())
    settings_data['framework']['api']['active'] = args.api
    settings_data['framework']['window'].update(width=args.width, height=args.height, numSamples=args.samples,
                                                maxFPS=60)
    settings_data['environmentMap'].update(environmentMapResolution=16, irradianceMapResolution=4,
                                           prefilterMapResolution=16, prefilterMapLevels=3)
    if args.mode == 'benchmark':
        settings_data['framework']['window']['vSync'] = False
    config.write_text(json.dumps(settings_data))
    world = res / 'world/sponza_midnight_gi.json'
    source_world = args.world or ROOT / args.app / 'res/world/sponza_midnight_gi.json'
    if not args.world and not source_world.exists():
        source_world = ROOT / 'PrehistoricEditor/res/world/sponza_midnight_gi.json'
    data = json.loads(source_world.read_text())
    data['temporal'] = {'motion_blur': True, 'antialiasing': True, 'shutter_angle': 180, 'max_blur_pixels': 32,
                        'samples': 16}
    world.write_text(json.dumps(data))
    return world


def render_environment(args, output, build, driver):
    world = prepare_project(args, output)
    env = dict(os.environ, ALSOFT_DRIVERS='null', PREHISTORIC_WORLD=str(world),
               PREHISTORIC_ENGINE_RESOURCES=str(build / 'bin/engine-resources'),
               PREHISTORIC_SAMPLE_RESOURCES=str(build / 'bin/sample-resources'))
    if args.default_scene: env.pop('PREHISTORIC_WORLD', None)
    if args.mode in ('voxel-scroll', 'terrain-voxels') or (args.mode == 'render-controls' and not args.world):
        flat = output / 'flat.ppm'
        flat.write_bytes(b'P6\n16 16\n255\n' + bytes([128, 128, 128]) * 256)
        terrain = json.loads((ROOT / 'Prehistoric/res/config/terrain_1.json').read_text())
        terrain['heightmap'] = str(flat)
        for material in terrain['materials']:
            for item in material['contents']:
                if item['name'] == 'heightScale': item['value'] = 0
        fixture = output / 'terrain.json'
        fixture.write_text(json.dumps(terrain))
        env['PREHISTORIC_TEST_TERRAIN_CONFIG'] = str(fixture)
        data = {'name': 'Terrain voxels', 'directories': {'models': '', 'textures': ''},
                'models': [], 'textures': [], 'materials': [], 'world_objects': [], 'root': {'children': []},
                'initial_camera': {'position': [0, 12, 20], 'forward': [0, 0.4, 1], 'up': [0, 1, 0]}}
        world.write_text(json.dumps(data))
    if args.mode == 'world-suite':
        manifest = output / 'worlds.txt'
        worlds = sorted(p.resolve() for app in ('Prehistoric', 'PrehistoricEditor', 'FPSGame')
                        for p in (ROOT / app / 'res/world').rglob('*') if p.suffix in ('.json', '.wrld'))
        manifest.write_text(''.join(str(p) + '\n' for p in worlds))
        env['PREHISTORIC_WORLD_MANIFEST'] = str(manifest)
        env['PREHISTORIC_TEST_TERRAIN_CONFIG'] = str(ROOT / 'Prehistoric/res/config/terrain_1.json')
    env['PREHISTORIC_TEMPORAL_DEBUG'] = str(args.debug)
    if args.water: env['PREHISTORIC_TEMPORAL_WATER'] = '1'
    if args.no_gi: env['PREHISTORIC_TEMPORAL_NO_GI'] = '1'
    if args.mode == 'benchmark':
        env['PREHISTORIC_BENCHMARK_WARMUP'] = str(args.warmup)
        env['PREHISTORIC_BENCHMARK_FRAMES'] = str(args.frames)
        if args.moving_camera: env['PREHISTORIC_BENCHMARK_MOVING'] = '1'
    if args.api == 'Vulkan':
        molten = Path('/usr/local/share/vulkan/icd.d/MoltenVK_icd.json')
        if molten.exists(): env.setdefault('VK_DRIVER_FILES', str(molten))
        env['VK_INSTANCE_LAYERS'] = 'VK_LAYER_KHRONOS_validation'
        if driver.frames:
            env.update(VK_INSTANCE_LAYERS='VK_LAYER_KHRONOS_validation:VK_LAYER_LUNARG_screenshot',
                       VK_SCREENSHOT_FRAMES=driver.frames, VK_SCREENSHOT_DIR=str(output))
    if args.mode == 'voxel-scroll' and args.api == 'Vulkan':
        shader = output / 'cascade-traversal.spv'
        subprocess.run(
            ['glslc', '--target-env=vulkan1.1', str(ROOT / 'tests/voxel_cascade_traversal.comp'), '-o', str(shader)],
            check=True)
        env['PREHISTORIC_CASCADE_TEST_SHADER'] = str(shader)
    return env


def main():
    args = parse_args()
    driver = DRIVERS[args.mode]
    if args.output:
        args.output.mkdir(parents=True, exist_ok=True)
    output = Path(tempfile.mkdtemp(prefix='prehistoric-render-', dir=args.output)).resolve()
    print(f'Artifacts: {output}', flush=True)
    build = args.build_dir.resolve()
    target = 'VulkanPassLifetime' if args.mode == 'vulkan-lifetime' else f'{args.app}RenderSmoke'
    executable = build_driver(build, target, args.config, output)
    env = render_environment(args, output, build, driver)
    with (output / 'run.log').open('w') as log:
        process = subprocess.Popen([executable, args.mode], cwd=output, env=env, stdout=log,
                                   stderr=subprocess.STDOUT)
        try:
            code = process.wait(timeout=driver.timeout)
        except subprocess.TimeoutExpired:
            process.terminate()
            try:
                process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait()
            raise SystemExit(f'Timed out. See {output / "run.log"} for native context/window-service errors')
    log = (output / 'run.log').read_text(errors='replace')
    tags = ('LIFETIME', 'TEMPORAL', 'WORLD ', 'PROCEDURAL ', 'TERRAIN ', 'CONTROLS ', 'VOXEL VISUAL', 'VOXEL SCROLL')
    for line in log.splitlines():
        if any(tag in line for tag in tags):
            print(line)
    if code or driver.marker not in log or 'Message severity: ERROR' in log:
        raise SystemExit(f'GPU smoke failed (exit {code}). See {output}/run.log')
    print(f'PASS: {target} {args.mode} completed on {args.api}')


if __name__ == '__main__':
    main()
