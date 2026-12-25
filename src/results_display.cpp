// Тема курсового проєкту: «Розробка системних програмних модулів
// та компонент систем програмування». Транслятор вхідної мови V07.
// Модуль: форматування таблиць лексем, імен і літералів.
// Автор: Волос Антон Володимирович, група КІ-304.
// Дата створення: 01.12.2026. Остання зміна: 25.12.2026.

#include "results_display.h"
#include "utf8.h"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <ostream>
#include <utility>
#include <string>
#include <vector>

// Рядки таблиці, кожен рядок є набором комірок.
using TableRows = std::vector<std::vector<std::string>>;

// Рахує українські символи, щоб правильно вирівняти стовпці таблиці.
static std::size_t utf8Length(const std::string& text)
{
    std::size_t length = 0;
    for (unsigned char symbol : text)
    {
        // Байт 10xxxxxx є продовженням вже врахованого символу UTF-8.
        if ((symbol & 0xC0) != 0x80)
            ++length;
    }
    return length;
}

// Виводить горизонтальну лінію таблиці.
static void printBorder(std::ostream& output, const std::vector<std::size_t>& widths)
{
    output << '+';
    for (std::size_t width : widths)
        output << std::string(width + 2, '-') << '+';
    output << '\n';
}

// Виводить один рядок таблиці з вирівнюванням стовпців.
static void printRow(std::ostream& output, const std::vector<std::string>& cells,
                     const std::vector<std::size_t>& widths)
{
    output << '|';
    for (std::size_t column = 0; column < widths.size(); ++column)
    {
        const std::string& cell = cells[column];
        output << ' ' << cell
                  << std::string(widths[column] - utf8Length(cell) + 1, ' ') << '|';
    }
    output << '\n';
}

// Формує таблицю однаково для консолі й файла результатів.
static void printTable(std::ostream& output, const std::string& title,
                       const std::vector<std::string>& headers,
                       const TableRows& rows)
{
    std::vector<std::size_t> widths;
    for (const std::string& header : headers)
        widths.push_back(utf8Length(header));

    // Перед друком ширину кожного стовпця звіряємо з даними.
    for (const std::vector<std::string>& row : rows)
    {
        for (std::size_t column = 0; column < row.size(); ++column)
            widths[column] = std::max(widths[column], utf8Length(row[column]));
    }

    output << "\n=== " << title << " ===\n";
    printBorder(output, widths);
    printRow(output, headers, widths);
    printBorder(output, widths);
    for (const std::vector<std::string>& row : rows)
        printRow(output, row, widths);
    printBorder(output, widths);
}

// Показує числовий код символу. Для байта пише \xNN, для символу Unicode пише \u{N}.
static std::string hexEscape(std::uint32_t value, bool byte)
{
    char digits[8];
    const auto converted = std::to_chars(digits, digits + sizeof digits, value, 16);
    std::string hex(digits, converted.ptr);
    for (char& digit : hex)
        if (digit >= 'a' && digit <= 'f')
            digit -= 'a' - 'A';
    if (!byte)
        return "\\u{" + hex + "}";
    return (hex.size() < 2 ? "\\x0" : "\\x") + hex;
}

// Чи займає символ рівно одну позицію в моноширинному шрифті.
// Дозволено латиницю, грецьку, кирилицю, розділові знаки, валюти та знак номера.
static bool isPrintable(std::uint32_t value)
{
    return (value >= 0x20 && value < 0x7F) ||
        (value > 0xA0 && value < 0x0250 && value != 0xAD) ||
        (value >= 0x0386 && value < 0x0530 && !(value >= 0x0483 && value <= 0x0489)) ||
        (value >= 0x2010 && value <= 0x2027) ||
        (value >= 0x20A0 && value <= 0x20BF) || value == 0x2116;
}

// Повертає видимий запис одного символу та пересуває offset.
// Символи без постійної ширини показує кодом, щоб не зсунути стовпці.
static std::string visibleUnit(std::string_view value, std::size_t& offset, bool literal)
{
    const auto character = decodeUtf8(value, offset);
    const std::size_t start = offset;
    offset += std::max<std::size_t>(1, character.bytes);
    if (!character.bytes)
        return hexEscape(static_cast<unsigned char>(value[start]), true);
    switch (character.value)
    {
    case '\n': return "\\n";
    case '\r': return "\\r";
    case '\t': return "\\t";
    case '\0': return "\\0";
    case '"': if (literal) return "\\\""; break;
    case '\\': if (literal) return "\\\\"; break;
    }
    if (character.value < 0x20 || character.value == 0x7F)
        return hexEscape(character.value, true);
    if (!isPrintable(character.value))
        return hexEscape(character.value, false);
    return std::string(value.substr(start, character.bytes));
}

// Ділить текст на рядки заданої ширини. Нульова ширина означає один рядок.
static std::vector<std::string> wrapText(const std::string& value, bool literal, std::size_t width)
{
    std::vector<std::string> lines(1);
    std::size_t used = 0;
    for (std::size_t offset = 0; offset < value.size();)
    {
        const auto unit = visibleUnit(value, offset, literal);
        const auto span = utf8Length(unit);
        if (width && used + span > width)
        {
            lines.emplace_back();
            used = 0;
        }
        lines.back() += unit;
        used += span;
    }
    return lines;
}

// Показує початок літерала в лапках. Три крапки після лапок означають,
// що показано не весь текст. Самих лапок у пулі немає.
static std::string literalPreview(std::string_view value, std::size_t width)
{
    std::string preview = "\"";
    std::size_t used = 0;
    for (std::size_t offset = 0; offset < value.size();)
    {
        const auto unit = visibleUnit(value, offset, true);
        const auto span = utf8Length(unit);
        if (used + span > width)
            return preview + "\"...";
        preview += unit;
        used += span;
    }
    return preview + '"';
}

// Ширина перегляду літерала в таблиці лексем і в таблиці літералів.
// За цих значень обидві таблиці вміщуються на сторінку А4.
constexpr std::size_t tokenPreviewWidth = 16;
constexpr std::size_t literalPreviewWidth = 40;

// Повертає текст лексеми, який видно користувачу.
std::string tokenText(const AnalysisResult& result, const Token& token)
{
    if (token.kind == Kind::StringLiteral)
        return literalPreview(result.literalText(token.tableIndex.value()), tokenPreviewWidth);
    return wrapText(token.lexeme, false, 0).front();
}

// Формує рядки таблиці розпізнаних лексем.
static TableRows makeTokenRows(const AnalysisResult& result)
{
    TableRows rows;
    std::size_t number = 1;
    for (const Token& token : result.tokens)
    {
        // Довгий запис, наприклад число з багатьох цифр, ділимо на кілька рядків.
        constexpr std::size_t width = 24;
        const auto text = tokenText(result, token);
        auto lexeme = token.kind == Kind::StringLiteral
            ? std::vector<std::string>{text} : wrapText(token.lexeme, false, width);
        auto attribute = wrapText(token.attribute, false, width);
        const auto count = std::max(lexeme.size(), attribute.size());
        lexeme.resize(count);
        attribute.resize(count);
        rows.push_back({std::to_string(number++), std::to_string(token.line),
            std::to_string(token.column), std::move(lexeme[0]), kindName(token.kind),
            std::to_string(static_cast<int>(token.kind)), std::move(attribute[0])});
        // Продовження має порожній номер. Повний запис зберігається по частинах.
        for (std::size_t i = 1; i < count; ++i)
            rows.push_back({"", "", "", std::move(lexeme[i]), "", "", std::move(attribute[i])});
    }
    return rows;
}

// Формує рядки таблиці імен. Вид і тип відомі лише після семантичного аналізу.
static TableRows makeIdentifierRows(const AnalysisResult& result, const SemanticResult* semantic)
{
    TableRows rows;
    for (std::size_t i = 0; i < result.identifiers.size(); ++i)
    {
        const NamedValue& name = result.identifiers[i];
        std::vector<std::string> row{"@" + name.code, name.value};
        if (semantic)
        {
            const auto type = semantic->declarations[i];
            const bool program = i == semantic->programName;
            row.push_back(program && type ? "програма, змінна" : program ? "програма"
                          : type ? "змінна" : "не оголошено");
            row.push_back(type ? result.tokens[*type].lexeme : "-");
        }
        row.push_back(std::to_string(name.firstLine));
        row.push_back(std::to_string(name.occurrences));
        rows.push_back(std::move(row));
    }
    return rows;
}

// Формує рядки таблиці рядкових літералів.
static TableRows makeLiteralRows(const AnalysisResult& result)
{
    TableRows rows;
    for (std::size_t i = 0; i < result.literals.size(); ++i)
    {
        const auto& literal = result.literals[i];
        rows.push_back({"@LIT" + std::to_string(i + 1), std::to_string(literal.offset),
                        std::to_string(literal.byteLength),
                        literalPreview(result.literalText(i), literalPreviewWidth)});
    }
    return rows;
}

// Записує таблицю імен. Без семантичного результату показує лише дані лексера.
void writeNameTable(std::ostream& output, const AnalysisResult& result, const SemanticResult* semantic)
{
    std::vector<std::string> headers{"Код", "Ім'я"};
    if (semantic)
        headers.insert(headers.end(), {"Вид", "Тип"});
    headers.insert(headers.end(), {"Перший рядок", "Входжень"});
    printTable(output, "ТАБЛИЦЯ ІМЕН", headers, makeIdentifierRows(result, semantic));
}

// Записує три таблиці в порядку «лексеми, імена, літерали».
void writeTables(std::ostream& output, const AnalysisResult& result, const SemanticResult* semantic)
{
    printTable(output, "ТАБЛИЦЯ ЛЕКСЕМ",
               {"№", "Рядок", "Стовпець", "Лексема", "Лексичний клас", "Код", "Атрибут"},
               makeTokenRows(result));
    writeNameTable(output, result, semantic);
    printTable(output, "ТАБЛИЦЯ ЛІТЕРАЛІВ",
               {"Код", "Зміщення, байт", "Довжина, байт", "Початок значення"},
               makeLiteralRows(result));
    output << "Пул рядків UTF-8: " << result.literalPool.size()
           << " байт. Унікальних літералів: " << result.literals.size() << ".\n";
}

// Записує лексичні помилки з координатами або повідомлення про їх відсутність.
void writeDiagnostics(std::ostream& output, const AnalysisResult& result)
{
    if (result.diagnostics.empty())
    {
        output << "\nЛексичних помилок не виявлено.\n";
    }
    else
    {
        output << "\n=== ЛЕКСИЧНІ ПОМИЛКИ ===\n";
        for (const Diagnostic& item : result.diagnostics)
        {
            output << "Рядок " << item.line << ", стовпець " << item.column
                      << ", лексема «" << wrapText(item.lexeme, false, 0).front()
                      << "»: " << item.message << '\n';
        }
    }
}
