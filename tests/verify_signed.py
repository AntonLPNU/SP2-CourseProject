"""Перевірка квадратів і добутку для всіх пар -5 <= A < B <= 6."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
import shutil

root = Path(__file__).resolve().parents[1]
with TemporaryDirectory() as tmp:
    folder = Path(tmp)
    source = folder / 'cyclic_signed.v07'
    shutil.copyfile(root / 'samples' / source.name, source)
    subprocess.run([root / 'bin/x64/Release/V07Translator.exe', '--short', '--input', source],
                   cwd=folder, timeout=60, check=True)
    for a in range(-5, 6):
        for b in range(a+1, 7):
            result = subprocess.run([folder / 'cyclic_signed_V07/program.exe'],
                                    input=f'{a} {b}\n'.encode(), capture_output=True, check=True, timeout=5)
            expected = [i*i for i in range(a, b+1)] + [a*b]
            actual = list(map(int, result.stdout.split()))
            if actual != expected:
                raise ValueError((a, b, expected, actual))
            print(a, b, '->', *actual)
