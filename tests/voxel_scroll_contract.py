#!/usr/bin/env python3
"""Validate the scroll shader ABI and GL geometry/injection interfaces without a GPU."""
import json
import re
import subprocess
import tempfile
from pathlib import Path

SHADERS = Path(__file__).resolve().parents[1] / 'PrehistoricEngine/res/shaders'


def expand(path):
    return re.sub(r'^#include "([^"]+)"', lambda m: expand(SHADERS / m[1]), path.read_text(), flags=re.MULTILINE)


with tempfile.TemporaryDirectory(prefix='voxel-scroll-shaders-') as directory:
    work = Path(directory)
    stages = []
    for suffix, stage in [('VS', 'vert'), ('GS', 'geom'), ('FS', 'frag')]:
        output = work / ('geometry.' + stage)
        output.write_text(expand(SHADERS / f'opengl/voxel/voxelisation_{suffix}.glsl'))
        stages.append(output)
    subprocess.run(['glslangValidator', '-l', *stages], check=True)
    for source in ['voxel_scroll_CS.glsl', 'voxel_inject_CS.glsl', 'voxel_filter_CS.glsl', 'voxel_view_CS.glsl',
                   'voxel_bounce_CS.glsl', 'terrain_CS.glsl']:
        output = work / 'shader.comp'
        output.write_text(expand(SHADERS / 'opengl/voxel' / source))
        subprocess.run(['glslangValidator', output], check=True)
    for group, suffixes in [('water', [('VS', 'vert'), ('TC', 'tesc'), ('TE', 'tese'), ('GS', 'geom'), ('FS', 'frag')]),
                            ('pbr', [('VS', 'vert'), ('FS', 'frag')])]:
        stages = []
        for suffix, stage in suffixes:
            output = work / (group + '.' + stage)
            output.write_text(expand(SHADERS / f'opengl/{group}/{group}_{suffix}.glsl'))
            stages.append(output)
        subprocess.run(['glslangValidator', '-l', *stages], check=True)
    for source in ['scroll.comp', 'occupancy.comp']:
        output = work / 'shader.spv'
        subprocess.run(['glslc', '--target-env=vulkan1.1', SHADERS / 'vulkan/voxel' / source, '-o', output], check=True)
        subprocess.run(['spirv-val', '--target-env', 'vulkan1.1', output], check=True)
        interface = json.loads(subprocess.check_output(['spirv-cross', output, '--reflect']))
        block = interface['types'][interface['push_constants'][0]['type']]['members']
        assert block[-1]['offset'] == (16 if source == 'scroll.comp' else 112)
        if source == 'scroll.comp':
            assert {buffer['binding'] for buffer in interface['ssbos']} == {0, 1}
    for source in ('pbr/pbr.frag', 'voxel/receiver_radiance.frag'):
        for counters in (False, True):
            output = work / 'visibility.spv'
            defines = ['-DVX_VISIBILITY_COUNTS'] if counters else []
            subprocess.run(['glslc', '--target-env=vulkan1.1', *defines, SHADERS / 'vulkan' / source,
                            '-o', output], check=True)
            subprocess.run(['spirv-val', '--target-env', 'vulkan1.1', output], check=True)
            interface = json.loads(subprocess.check_output(['spirv-cross', output, '--reflect']))
            storage = {item['binding']: item for item in interface['ssbos'] if item['set'] == 0}
            assert set(storage) == ({9, 16} if counters else {9})
            if counters:
                assert storage[16]['block_size'] == 16 * 4
            if source == 'pbr/pbr.frag':
                replay = next(item for item in interface['specialization_constants'] if item['id'] == 0)
                assert replay['type'] == 'bool' and replay['default_value'] is False
            else:
                assert {item['location'] for item in interface['outputs']} == {0, 1, 2}
    for filtered in (False, True):
        output = work / 'trace.spv'
        defines = ['-DVOXEL_TEXTURE_SAMPLING'] if filtered else []
        subprocess.run(['glslc', '--target-env=vulkan1.1', *defines, SHADERS / 'vulkan/voxel/trace.frag',
                        '-o', output], check=True)
        subprocess.run(['spirv-val', '--target-env', 'vulkan1.1', output], check=True)
        interface = json.loads(subprocess.check_output(['spirv-cross', output, '--reflect']))
        volumes = {item['binding']: item['name'] for item in interface['textures'] if item['set'] == 1}
        assert set(volumes) == (set(range(1, 11)) if filtered else {1})
        if filtered:
            assert volumes[9] == 'farRadiance' and volumes[10] == 'farDirectional'
print('Voxel scroll ABI, geometry, injection, visibility and diffuse trace shaders passed.')
