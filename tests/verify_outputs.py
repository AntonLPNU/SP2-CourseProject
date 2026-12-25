"""Відтворювані тести трансляції та запуску контрольних програм."""
import argparse
import csv
import os
from pathlib import Path
import shutil
import subprocess
from tempfile import TemporaryDirectory


root = Path(__file__).resolve().parents[1]
exe = root / 'bin/x64/Release/V07Translator.exe'
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--evidence', type=Path)
args = parser.parse_args()


def execute(command, folder, data='', env=None):
    return subprocess.run(command, cwd=folder, input=data.encode('utf-8'), capture_output=True, timeout=60, env=env)


def listing(result):
    return result.stdout.decode('utf-8').replace('\r\n', '\n')


cases = {
    'linear': [('12 3\n', 'A + B = 15\nA - B = 9\nA * B = 36\nA / B = 4\nA % B = 0\nX = 91.5\nY = 93\n'),
               ('3 12\n', 'A + B = 15\nA - B = -9\nA * B = 36\nA / B = 0.25\nA % B = 3\nX = -88.5\nY = -97\n'),
               ('10 3\n', 'A + B = 13\nA - B = 7\nA * B = 30\nA / B = 3.3333333\nA % B = 1\nX = 71.3\nY = 72.6\n')],
    'branching': [('9 2 3\n', 'Найбільше: 9\n0\n0\n10\n'), ('4 4 4\n', 'Найбільше: 4\n1\n0\n0\n'),
                  ('5 -2 7\n', 'Найбільше: 7\n0\n-1\n0\n'), ('5 2 3\n', 'Найбільше: 5\n0\n0\n0\n')],
    'cyclic': [('2 5\n', 'Квадрат 2 = 4\nКвадрат 3 = 9\nКвадрат 4 = 16\nКвадрат 5 = 25\nX = 10\n'),
               ('1 3\n', 'Квадрат 1 = 1\nКвадрат 2 = 4\nКвадрат 3 = 9\nX = 3\n')],
}
extra = {
    'fraction_and_boolean': ('INPUTLN $b; OUTPUTLN 7/2, 6/3, $b, !!$b', 'TRUE\n', '3.5 2 TRUE FALSE\n', ''),
    'short_circuit': ('OUTPUTLN FALSE && ((1/0) LE 2), TRUE || ((1/0) LE 2)', '', 'FALSE TRUE\n', ''),
    'strings': ('OUTPUTLN "Привіт ## світе", "а\\tб", "\\\""', '', 'Привіт ## світе а\tб "\n', ''),
    'long_string': ('OUTPUTLN "' + 'ї'*10000 + '"', '', 'ї'*10000+'\n', ''),
    'signed_modulo': ('OUTPUTLN -2147483648, -2147483648 % -1, -7 % 3', '', '-2147483648 0 -1\n', ''),
    'left_associativity': ('OUTPUTLN 10-3-2, (1+2)*3, 1+2*3, !!(1 LE 2)', '', '5 9 7 FALSE\n', ''),
    'bound_and_break': ('FOR $i ::= 1,3 DO FOR $a ::= 0,2 DO BREAK END; OUTPUTLN $i END', '', '1\n2\n', ''),
    'empty_range': ('FOR $i ::= 2,2 DO OUTPUTLN 99 END; OUTPUTLN 1', '', '1\n', ''),
    'zero_divisor': ('OUTPUTLN 1/0', '', '', 'ділення на нуль'),
    'zero_modulo': ('OUTPUTLN 1%0', '', '', 'остача від ділення на нуль'),
    'overflow': ('OUTPUTLN 2147483647+1', '', '', 'переповнення INT32'),
    'real_digits': ('OUTPUTLN 71.3, 0.1+0.2, 1/3, 1e10, 16777216.0', '', '71.3 0.3 0.33333334 1e+10 16777216\n', ''),
    'loop_variable': ('FOR $i ::= 0,3 DO $i ::= 10; OUTPUTLN $i END; FOR $i ::= 5,2 DO OUTPUTLN 99 END', '', '10\n10\n10\n', ''),
    'read_invalid': ('INPUTLN $a; OUTPUTLN $a', '3.4\n', '', 'очікується значення INT32'),
}

records = []
with TemporaryDirectory(prefix='Курсова V07 виконання ') as temporary:
    directory = Path(temporary)
    for case, inputs in cases.items():
        filename = f'{case}.v07'
        shutil.copyfile(root/'samples'/filename, directory/filename)
        build = execute([exe, '--release', filename], directory)
        assert build.returncode == 0, listing(build)
        compiled = directory/f'{case}_V07'
        assert all((compiled/f'program.{ext}').is_file() for ext in ('c','obj','exe'))
        for variant, (data, expected) in enumerate(inputs, 1):
            result = execute([compiled/'program.exe'], directory, data)
            assert result.returncode == 0 and listing(result) == expected, (case, data, listing(result), result.stderr)
            records.append((case, data.rstrip(), listing(result).rstrip(), result.returncode))
        if args.evidence:
            out = args.evidence.resolve()/case
            out.mkdir(parents=True, exist_ok=True)
            for file in (filename, f'{case}.token', f'{case}_errors.txt', f'{case}_tree.txt'):
                shutil.copyfile(directory/file, out/file)
            for target in ('program.c','program.obj','program.exe','build.log'):
                shutil.copyfile(compiled/target, out/target)
            (out/'Вивід_транслятора.txt').write_text(listing(build), encoding='utf-8')
            (out/'Контрольні_запуски.txt').write_text(
                ''.join(f'Вхід: {data.strip()}\nВивід:\n{expected}\n' for data, expected in inputs),
                encoding='utf-8')

    prefix = 'MAINPROGRAM $app\nDEFINE INT32 $a, $i; R32 $x; BOOL $b;\nBEGIN\n'
    for name, (body, data, output, error) in extra.items():
        filename = f'{name}.v07'
        (directory/filename).write_text(prefix+body+'\nEND\n', encoding='utf-8')
        build = execute([exe, filename], directory)
        assert build.returncode == 0, (name, listing(build))
        app = directory/f'{name}_V07'/'program.exe'
        result = execute([app], directory, data)
        assert listing(result) == output and result.returncode == (1 if error else 0), (name, listing(result), result.stderr)
        assert error in result.stderr.decode('utf-8')
        actual = (error or listing(result)).rstrip()
        if len(actual) > 160:
            actual = f'Повний вивід збігся з очікуваним. Символів: {len(actual)}.'
        records.append((name, data.rstrip(), actual, result.returncode))
    shutil.copyfile(root/'samples/linear_literal.v07', directory/'literal.v07')
    check = execute([exe, 'literal.v07'], directory)
    assert check.returncode == 4 and 'Оператор % потребує двох значень INT32' in listing(check)
    assert not (directory/'literal_V07').exists()
    records.append(('linear_literal', '', 'Семантичний аналіз відхилив R32 % INT32', check.returncode))
    shutil.copyfile(root/'samples/linear.v07', directory/'tool_failure.v07')
    control = execute([exe, 'tool_failure.v07'], directory,
                      env={**os.environ, 'V07_MSBUILD': str(directory/'inexistent.exe')})
    assert control.returncode == 6 and 'Генерація C: успішно' in listing(control)
    assert (directory/'tool_failure_V07/program.c').exists() and not (directory/'tool_failure_V07/program.exe').exists()
    records.append(('tool_failure', '', 'Збірка відхилена після збереження C', control.returncode))

if args.evidence:
    with (args.evidence/'Результати.csv').open('w', encoding='utf-8-sig', newline='') as file:
        writer = csv.writer(file, delimiter=';')
        writer.writerow(('Сценарій', 'Вхід', 'Вивід або результат', 'Код'))
        writer.writerows(records)
print(f'{len(records)} контрольних запусків пройшли перевірку.')
