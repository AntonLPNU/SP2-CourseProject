from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess


root = Path(__file__).resolve().parents[1]
prefix = 'MAINPROGRAM $app\nDEFINE INT32 $a, $i; R32 $x; BOOL $b;\nBEGIN\n'
lexical = 'Лексичний аналіз'
syntax = 'Синтаксичний аналіз'
semantic = 'Семантичний аналіз'
checks = [
    ('valid', None, 0, (lexical, syntax, semantic), []),
    ('control', None, 0, (lexical, syntax, semantic), []),
    ('invalid', None, 2, (lexical,), ['Лексичний аналіз: помилок 6.']),
    ('syntax_multiple', None, 3, (lexical, syntax), ['Рядок 4,', 'Рядок 6,']),
    ('semantic_multiple', None, 4, (lexical, syntax, semantic),
     ['Повторне оголошення', 'Змінну не оголошено', 'Умова IF', 'Тип виразу несумісний',
      'Оператор %', 'BREAK дозволено', 'Змінна FOR', 'Кінцева межа FOR', 'діапазоном INT32', 'діапазоном R32']),
    ('вкладене відновлення', 'IF TRUE BEGIN OUTPUTLN (1; OUTPUTLN 2 END ELSE BEGIN\n'
                            'OUTPUTLN ; OUTPUTLN 3 END;\nINPUTLN , $a', 3, (lexical, syntax),
     ["Очікується ')'", 'Очікується операнд', 'У списку очікується']),
    ('відсутні роздільники', 'OUTPUTLN 1 OUTPUTLN 2; OUTPUTLN 3 INPUTLN $a', 3, (lexical, syntax),
     ['між операторами']),
    ('помилка в заголовку IF', 'IF $a LE 1 OUTPUTLN 1 END; $b ::= ; OUTPUTLN; $a ::= 3', 3, (lexical, syntax),
     ['помилок 3.', 'стовпець 12. Очікується BEGIN', 'стовпець 35. Очікується операнд', 'стовпець 45. Очікується операнд']),
    ('помилки в заголовку FOR', 'FOR $i ::= 0 5 DO OUTPUTLN 1 END; FOR $i ::= 0, 5 OUTPUTLN 1 END; $a ::= ;', 3,
     (lexical, syntax), ['помилок 3.', "очікується ','", 'очікується DO', 'Очікується операнд']),
    ('число поза INT32 у дужках', '$a ::= (2147483648)+1', 4, (lexical, syntax, semantic), ['стовпець 9.', '«2147483648»']),
    ('типи й цілі межі', '$a ::= -2147483648; $x ::= $a / 2; $b ::= !!FALSE && ($x GE 1.5); '
                       'FOR $i ::= 0, 2 DO BEGIN IF $b BEGIN BREAK END END END; OUTPUTLN $a, $x, $b',
     0, (lexical, syntax, semantic), []),
    ('позитивна величина поза INT32', 'OUTPUTLN +2147483648', 4, (lexical, syntax, semantic),
     ['Ціла константа поза діапазоном INT32']),
    ('без ліміту вкладеності', 'BEGIN '*2048 + 'OUTPUTLN ' + '('*2048 + '1' + ')'*2048 + ' END'*2048,
     0, (lexical, syntax, semantic), []),
]

for build in ('Debug', 'Release'):
    exe = root/'bin/x64'/build/'V07Translator.exe'
    with TemporaryDirectory(prefix='Перевірка курсової V07 ') as path:
        folder = Path(path)
        for name, body, code, phases, expected in checks:
            source = (root/'samples'/f'{name}.v07').read_bytes() if body is None else (prefix+body+'\nEND\n').encode('utf-8')
            snapshots = []
            for mode in ('--release', '--debug'):
                location = folder / name / mode[2:]
                location.mkdir(parents=True)
                program = location/'вхід V07.v07'
                program.write_bytes(source)
                result = subprocess.run([exe, mode, program.name], cwd=location, timeout=60, capture_output=True)
                output = result.stdout.decode('utf-8')
                assert result.returncode == code, (build, mode, name, result.returncode, output, result.stderr)
                assert tuple(phase for phase in (lexical, syntax, semantic) if phase + ':' in output) == phases
                assert ('ТАБЛИЦЯ ЛЕКСЕМ' in output) == (mode == '--debug')
                assert ('ДЕРЕВО РОЗБОРУ' in output) == (mode == '--debug' and code in (0, 4))
                for phrase in expected:
                    assert phrase in output, (name, phrase, output)
                files = (program.with_suffix('.token'), location/'вхід V07_tree.txt', location/'вхід V07_errors.txt')
                products = location/'вхід V07_V07'
                assert products.exists() == (code == 0)
                if code == 0:
                    assert 'Генерація C: успішно.' in output and 'Компіляція й компонування: успішно.' in output
                    assert all((products/f'program.{ext}').is_file() for ext in ('c','obj','exe'))
                snapshots.append(tuple(f.read_bytes() for f in files))
            assert snapshots[0] == snapshots[1], name
        help_result = subprocess.run([exe, '--help'], timeout=5, capture_output=True)
        assert help_result.returncode == 0 and b'--release' in help_result.stdout
        invalid_option = subprocess.run([exe, '--bogus'], timeout=5, capture_output=True)
        assert invalid_option.returncode == 1
    print(f'{build}: {len(checks)} scenarios x 2 console modes, plus 2 argument checks')
