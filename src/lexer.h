// Курсовий проєкт з системного програмування. Транслятор V07.
// Волос Антон Володимирович, КІ-304. Версія від 01.12.2026.

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

// Коди лексичних класів використовуються у таблиці лексем.
// Числові значення Kind виводяться у стовпці «Код».
// Порядок елементів визначає коди, наведені у звіті.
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

// Дані про одну лексему: її місце у файлі, клас, запис і атрибут.
struct Token
{
    std::size_t line;
    std::size_t column;
    Kind kind;
    // Імена й рядкові літерали подаються як @IDn та @LITn.
    std::string lexeme;
    std::string attribute;
    NumericValue numericValue;
    // Номер запису від 0 у таблиці імен або дескрипторів літералів.
    std::optional<std::size_t> tableIndex;
};

// Рядки таблиці імен та таблиці літералів.
struct NamedValue
{
    std::string code;
    std::string value;
    std::size_t firstLine;
    std::size_t occurrences;
    // Ці поля заповнює наступна фаза, коли розпізнає оголошення.
    std::optional<Kind> declaredType;
    std::optional<std::size_t> declarationLine;
};
struct LiteralDescriptor
{
    std::size_t offset;
    std::size_t byteLength;
};

// Пояснення однієї лексичної помилки.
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

    // Повертає представлення байтів за дескриптором без копіювання.
    std::string_view literalText(std::size_t index) const
    {
        const auto& literal = literals.at(index);
        return std::string_view(literalPool).substr(literal.offset, literal.byteLength);
    }
};

std::string kindName(Kind kind);
// Аналізує весь текст. Помилкові фрагменти зберігає
// як Unknown і додає пояснення до diagnostics.
AnalysisResult analyze(const std::string& source);
