// Курсовий проєкт з системного програмування. Транслятор V07.
// Волос Антон Володимирович, КІ-304. Версія від 01.12.2026.

#include "results_display.h"
#include "utf8.h"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <iostream>
#include <utility>
#include <string>
#include <vector>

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

// Подає байт у шістнадцятковому вигляді.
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

// Ширина таблиці передбачувана у моноширинному терміналі: кирилицю
// та ASCII друкуємо напряму, інші кодові точки показуємо оборотним escape.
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
    if (character.value > 0x7F && (character.value < 0x0400 || character.value > 0x045F))
        return hexEscape(character.value, false);
    return std::string(value.substr(start, character.bytes));
}

// Розбиває текст на рядки заданої ширини.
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

// Показує початок рядка цілими кодовими точками й escape-послідовностями.
static std::string literalPreview(std::string_view value)
{
    constexpr std::size_t previewWidth = 28;
    std::string preview = "\"";
    std::size_t used = 0;
    for (std::size_t offset = 0; offset < value.size();)
    {
        const auto unit = visibleUnit(value, offset, true);
        const auto span = utf8Length(unit);
        if (used + span > previewWidth)
        {
            preview += "...";
            break;
        }
        preview += unit;
        used += span;
    }
    return preview + '"';
}

// Формує рядки таблиці розпізнаних лексем.
static TableRows makeTokenRows(const AnalysisResult& result)
{
    TableRows rows;
    std::size_t number = 1;
    for (const Token& token : result.tokens)
    {
        // Код класу беремо з Kind, а пояснення для Unknown
        // показуємо нижче у списку діагностик.
        constexpr std::size_t width = 40;
        auto text = token.lexeme;
        auto value = token.kind == Kind::Unknown ? std::string{} : token.attribute;
        if (token.tableIndex)
        {
            // У стовпці «Лексема» показуємо ім'я або перегляд рядка, а @ позначає посилання.
            const auto index = *token.tableIndex;
            text = token.kind == Kind::Identifier ? result.identifiers.at(index).value
                                                  : literalPreview(result.literalText(index));
            value = token.lexeme;
        }
        auto lexeme = wrapText(text, false, width);
        auto attribute = wrapText(value, false, width);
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

// Формує рядки таблиці ідентифікаторів.
static TableRows makeIdentifierRows(const AnalysisResult& result)
{
    TableRows rows;
    for (const NamedValue& value : result.identifiers)
        rows.push_back({"@" + value.code, value.value, std::to_string(value.firstLine),
                        std::to_string(value.occurrences)});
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
                        std::to_string(literal.byteLength), literalPreview(result.literalText(i))});
    }
    return rows;
}

// Виводить токени й пов’язані таблиці в переданий потік.
void writeTables(std::ostream& output, const AnalysisResult& result)
{
    const TableRows tokens = makeTokenRows(result);
    const TableRows identifiers = makeIdentifierRows(result);
    const TableRows literals = makeLiteralRows(result);

    const std::vector<std::string> tokenHeaders =
        {"№", "Рядок", "Стовпець", "Лексема", "Лексичний клас", "Код", "Атрибут"};
    const std::vector<std::string> identifierHeaders =
        {"Код", "Ім'я ідентифікатора", "Перший рядок", "Входжень"};
    const std::vector<std::string> literalHeaders =
        {"Код", "Зміщення, байт", "Довжина, байт", "Перегляд значення"};

    printTable(output, "ТАБЛИЦЯ ЛЕКСЕМ", tokenHeaders, tokens);
    printTable(output, "ТАБЛИЦЯ ІМЕН", identifierHeaders, identifiers);
    printTable(output, "ТАБЛИЦЯ ЛІТЕРАЛІВ", literalHeaders, literals);
    output << "Пул рядків UTF-8: " << result.literalPool.size() << " байт, "
           << result.literals.size() << " унікальних значень.\n";
}

// Записує координати та пояснення лексичних помилок.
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

// Виводить таблиці й діагностику в консоль.
void displayResults(const AnalysisResult& result)
{
    writeTables(std::cout, result);
    writeDiagnostics(std::cout, result);
}
