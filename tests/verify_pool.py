from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
import re
import sys

root = Path(__file__).resolve().parents[1]
data = (root/"samples"/"literal_pool.v07").read_bytes()
first = "кіт"
last = "Довгий рядок для перевірки ширини таблиці літералів."
expected_out = f"{first} {first}  A\nB 42\n{last}\n".encode()
long = "ї" * 10000 + "\u2603"
extras = ["", "A\0B", long, "A\0B", long, "\t", ""]
many = ('MAINPROGRAM $app\nDEFINE INT32 $a;\nBEGIN\nOUTPUTLN ' +
        ', '.join('"' + s.replace('\t', '\\t') + '"' for s in extras) + '\nEND\n').encode()

def lines_between(output):
    parts = output.split("=== ТАБЛИЦЯ ЛІТЕРАЛІВ ===", 1)[1].split("Пул рядків", 1)[0]
    return [tuple(cell.strip() for cell in line.split("|")[1:-1]) for line in parts.splitlines() if line.startswith("|")]

def run(command, location):
    return subprocess.run(command, cwd=location, capture_output=True, timeout=70)

with TemporaryDirectory(prefix="V07 pool verification ") as folder:
    parent = Path(folder)
    checks = 0
    for mode in ("Release", "Debug"):
        exe = root/"bin"/"x64"/mode/"V07Translator.exe"
        for option in ("--release", "--debug"):
            for name, source in (("basic",data),("bytes",many)):
                path = parent/(mode+option+name)
                path.mkdir()
                (path/"test.v07").write_bytes(source)
                result = run([exe,option,"test.v07"],path)
                assert result.returncode == 0, result.stdout.decode()
                token = (path/"test.token").read_text(encoding="utf-8")
                table = lines_between(token)
                assert table[0] == ("Код","Зміщення, байт","Довжина, байт","Початок значення")
                samples = (first,"","A\nB",last) if name=="basic" else ("","A\0B",long,"\t")
                offset = 0
                for i,(item, txt) in enumerate(zip(table[1:],samples),1):
                    length = len(txt.encode())
                    assert item[:3] == (f"@LIT{i}",str(offset),str(length)), item
                    offset += length
                assert len(table) == len(samples) + 1
                assert f"Пул рядків UTF-8: {offset} байт. Унікальних літералів: 4." in token
                assert table[-1 if name=="basic" else -2][-1].endswith('"...')
                before = token.split("=== ТАБЛИЦЯ ІМЕН ===")[0]
                pair = ('"кіт"', '@LIT1') if name=="basic" else ('"A\\0B"', '@LIT2')
                assert len(re.findall(r"\|\s*" + re.escape(pair[0]) + r"\s*\|[^\n]*\|\s*" + pair[1] + r"\s*\|",before)) == 2
                assert ("=== ТАБЛИЦЯ ЛІТЕРАЛІВ ===" in result.stdout.decode()) == (option=="--debug")
                output = run([path/"test_V07"/"program.exe"],path)
                assert output.returncode == 0
                actual = output.stdout.replace(b"\r\n", b"\n")
                expected = expected_out if name=="basic" else (" ".join(extras)+"\n").encode()
                assert actual == expected, (len(actual),len(expected))
                checks += 1
    print(f"{checks} pool scenarios passed")

