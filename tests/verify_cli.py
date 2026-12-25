from pathlib import Path
from shutil import copyfile
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
core = '''MAINPROGRAM $app
DEFINE INT32 $a;
BEGIN
    ;
    OUTPUTLN 7;;
    BEGIN END;
    IF TRUE BEGIN ; END ELSE BEGIN ; END;
    OUTPUTLN 9
END
'''
note = "Вхідний .v07"
with TemporaryDirectory(prefix="Перевірка інтерфейсу V07 ") as folder:
    wd = Path(folder)
    for build in ("Debug","Release"):
        directory = wd/build
        directory.mkdir()
        exe = root/"bin"/"x64"/build/"V07Translator.exe"
        source = directory/"програма.v07"
        source.write_text(core, encoding="utf-8")
        def run(*args, data=b""):
            return subprocess.run([exe, *args], cwd=directory, input=data, capture_output=True, timeout=60)

        help = run("--help")
        assert help.returncode == 0 and all(option in help.stdout for option in
            (b"--short",b"--full",b"--help",b"--input",b"--output"))
        for bad in (("--short","--full"), ("--output",), ("--input","--output"), ("--bogus",)):
            assert run(*bad).returncode == 1

        collected = []
        for flag in ("--full","--short"):
            completed = run(flag,"--input",source.name,"--output","результат.exe")
            assert completed.returncode == 0, (flag,completed.stdout.decode(),completed.stderr.decode())
            assert ("ТАБЛИЦЯ ЛІТЕРАЛІВ" in completed.stdout.decode()) == (flag=="--full")
            assert ("ДЕРЕВО РОЗБОРУ" in completed.stdout.decode()) == (flag=="--full")
            artifacts = [directory / ("результат" + ext) for ext in (".token","_tree.txt","_errors.txt")]
            collected.append([p.read_bytes() for p in artifacts])
            assert artifacts[1].read_text(encoding="utf-8").count("<порожній оператор>") == 4
            program = directory/"результат_V07"/"результат.exe"
            assert program.is_file()
            runtime = subprocess.run([program], cwd=directory,capture_output=True,timeout=5)
            assert runtime.stdout.replace(b"\r\n",b"\n") == b"7\n9\n"
        assert collected[0] == collected[1]
        assert not (directory/"результат_V07_2").exists()
        (program.parent/"мої дані.txt").write_bytes(b"keep")

        source.write_text(core.replace("OUTPUTLN 9", "OUTPUTLN &"), encoding="utf-8")
        failure = run("--short", "--input", source.name, "--output", "результат")
        assert failure.returncode == 2 and "Синтаксичний аналіз:" not in failure.stdout.decode()
        assert not program.exists() and not (program.parent/"program.c").exists() and not (program.parent/"obj").exists()
        assert (program.parent/"мої дані.txt").read_bytes() == b"keep"
        assert "Лексичний аналіз: помилок" in failure.stdout.decode()
        assert all(p.is_file() for p in artifacts)
        assert collected[0] != [p.read_bytes() for p in artifacts]

        source.write_text(core, encoding="utf-8")
        interactive = run("--short", data=f"missing.v07\n{source.name}\nвихід\n".encode())
        assert interactive.returncode == 0, interactive.stdout.decode()
        assert interactive.stdout.decode().count(note) == 2
        assert (directory/"вихід_V07"/"вихід.exe").is_file()

        unowned = directory/"чужа_V07"
        unowned.mkdir()
        (unowned/"program.c").write_bytes(b"private")
        safe = run("--input",source.name,"--output","чужа")
        assert safe.returncode == 1 and (unowned/"program.c").read_bytes() == b"private"
        assert run("--short", data=b"\n").returncode == 0
        absent = run("--input",source.name,"--output","немає/результат")
        assert absent.returncode == 1 and "Виберіть наявну папку" in absent.stderr.decode()
        print(f"{build}: empty statement, named results, repeated launch, failed rerun, prompts, help and path guards verified")

