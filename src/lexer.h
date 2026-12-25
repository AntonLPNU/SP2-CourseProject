// Тема курсового проєкту: «Розробка системних програмних модулів
// та компонент систем програмування». Транслятор вхідної мови V07.
// Модуль: інтерфейс лексичного аналізатора, структури лексем і таблиць.
// Автор: Волос Антон Володимирович, група КІ-304.
// Дата створення: 01.12.2026. Остання зміна: 25.12.2026.

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

// Коди лексичних класів від 1 до 38. Їх видно у стовпці «Код» таблиці лексем.
// Новий клас додають у кінець, щоб не змінити наявні коди.
enum class Kind : int
{
    MainProgram = 1, Define, Begin, End, InputLn, OutputLn, If, Else, For, Do, Break,
    Int32, R32, True, False, Identifier, IntegerLiteral, RealLiteral, StringLiteral,
    Assign, Add, Subtract, Multiply, Divide, Modulo, Equal, NotEqual,
    LessEqual, GreaterEqual, LogicalNot, LogicalAnd, LogicalOr,
    Semicolon, Comma, Unknown, Bool, LeftParen, RightParen
};

// Числовий атрибут у пам’яті для наступної фази.
using NumericValue = std::variant<std::monostate, std::int32_t, float>;

// Рядок таблиці лексем.
struct Token
{
    // Координати першого символу, відлік від 1.
    std::size_t line;
    std::size_t column;
    Kind kind;
    // Запис із вхідного файла. Для рядкового літерала порожній: його текст є в пулі.
    std::string lexeme;
    // @IDn для імені, @LITn для рядка, десятковий запис для числа, інакше порожньо.
    std::string attribute;
    // Машинне значення числа. Порожнє, якщо число не вміщується у свій тип.
    NumericValue numericValue;
    // Номер запису від 0 у таблиці імен або в таблиці літералів.
    std::optional<std::size_t> tableIndex;
};

// Рядок таблиці імен. Вид і тип імені визначає семантичний аналізатор.
struct NamedValue
{
    std::string code;        // IDn, де n є номером запису від 1.
    std::string value;       // Повне ім’я разом із символом '$'.
    std::size_t firstLine;   // Рядок першої появи.
    std::size_t occurrences; // Кількість появ у програмі.
};

// Рядок таблиці літералів. Сам текст міститься у спільному пулі.
struct LiteralDescriptor
{
    std::size_t offset;      // Зміщення першого байта від початку пулу.
    std::size_t byteLength;  // Довжина в байтах UTF-8.
};

// Повідомлення про помилку. Його використовують усі три фази аналізу.
struct Diagnostic { std::size_t line; std::size_t column; std::string lexeme; std::string message; };

// Результат роботи саме лексичного аналізатора.
struct AnalysisResult
{
    std::vector<Token> tokens;
    std::vector<NamedValue> identifiers;
    std::vector<LiteralDescriptor> literals;
    // Один буфер декодованих UTF-8 байтів. Межі рядка задає дескриптор.
    std::string literalPool;
    std::vector<Diagnostic> diagnostics;
    std::size_t eofLine, eofColumn;

    // Повертає текст літерала за номером його запису без копіювання.
    std::string_view literalText(std::size_t index) const
    {
        const auto& literal = literals.at(index);
        return std::string_view(literalPool).substr(literal.offset, literal.byteLength);
    }
};

// Повертає українську назву лексичного класу.
std::string kindName(Kind kind);
// Аналізує весь текст. Помилкові фрагменти зберігає
// як Unknown і додає пояснення до diagnostics.
AnalysisResult analyze(const std::string& source);
