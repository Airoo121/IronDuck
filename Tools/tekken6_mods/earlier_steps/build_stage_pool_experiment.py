"""Build a minimal V5 stage-pool experiment; never modify the input ISO."""
from pathlib import Path
import hashlib
import json
import shutil
import struct

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'outputs/Tekken 6 USA - Airo Icon + Combo V5 + Stages + Rooms - TEST.iso'
DEST = ROOT / 'outputs/Tekken 6 V5 - Stage Pool EXPERIMENT 01.iso'
EXPECTED = '3f59b6039fbe8691ea32fcda2d57266b7f20362d61f1824e389e94a8a1d761ff'
VA = 0x08B9265C
ELF_OFFSET = VA - 0x08803000
ISO_OFFSET = 417792 * 2048 + ELF_OFFSET

def digest(path):
    h = hashlib.sha256()
    with path.open('rb') as f:
        for chunk in iter(lambda: f.read(4 * 1024 * 1024), b''):
            h.update(chunk)
    return h.hexdigest()

assert digest(SOURCE) == EXPECTED, 'V5 source differs; do not patch an unknown build'
old = struct.pack('<I', 0x000D0000)
new = struct.pack('<I', 0x00120000)
with SOURCE.open('rb') as f:
    f.seek(417792 * 2048)
    assert f.read(4) == b'\x7fELF'
    f.seek(ISO_OFFSET)
    assert f.read(4) == old
assert not DEST.exists(), 'Refusing to overwrite an existing experiment'
shutil.copyfile(SOURCE, DEST)
with DEST.open('r+b') as f:
    f.seek(ISO_OFFSET)
    f.write(new)

# Prove every other byte, including all prior V5 features, remains identical.
differences = []
with SOURCE.open('rb') as a, DEST.open('rb') as b:
    pos = 0
    while True:
        left, right = a.read(4 * 1024 * 1024), b.read(4 * 1024 * 1024)
        assert len(left) == len(right)
        if not left:
            break
        if left != right:
            differences.extend(pos + i for i, (x, y) in enumerate(zip(left, right)) if x != y)
        pos += len(left)
assert differences == [ISO_OFFSET + i for i in range(4) if old[i] != new[i]]
assert digest(SOURCE) == EXPECTED
report = {
    'source': str(SOURCE), 'output': str(DEST), 'source_sha256': EXPECTED,
    'output_sha256': digest(DEST), 'changed_byte_offsets': differences,
    'patch_virtual_address': hex(VA), 'patch_iso_offset': ISO_OFFSET,
    'old_pool_bytes': 0xD0000, 'new_pool_bytes': 0x120000,
    'anger_requested_bytes': 0x114DB0,
    'purpose': 'Test the oversized stage allocation found in the Anger stuck capture',
    'runtime_verified': False, 'rematches_verified': False,
    'stage_selection_unchanged': True,
    'limitations': 'Does not add Practice selection, rank, Punish, or Counter Hit. Does not establish all-stage compatibility.',
}
(ROOT / 'outputs/stage-pool-experiment-01.json').write_text(json.dumps(report, indent=2))
print(json.dumps(report, indent=2))
