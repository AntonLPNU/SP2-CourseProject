// Тема курсового проєкту: «Розробка системних програмних модулів
// та компонент систем програмування». Транслятор вхідної мови V07.
// Модуль: інтерфейс семантичного аналізатора.
// Автор: Волос Антон Володимирович, група КІ-304.
// Дата створення: 01.12.2026. Остання зміна: 25.12.2026.

#pragma once

#include "parser.h"

// Тип значення вузла. Invalid позначає вузол, помилку якого вже показано.
// IntMinMagnitude є числом 2147483648, допустимим лише після унарного мінуса.
enum class ValueType { None, Invalid, Int32, R32, Bool, String, IntMinMagnitude };

// Результат семантичного аналізу.
struct SemanticResult
{
    std::vector<Diagnostic> diagnostics;
    // Індекс відповідає тому самому вузлу в ParseResult.
    std::vector<ValueType> types;
    // Індекс відповідає таблиці імен. Значенням є номер лексеми типу.
    std::vector<std::optional<std::size_t>> declarations;
    // Номер імені програми в таблиці імен.
    std::size_t programName = 0;
};

// Перевіряє оголошення, типи й контекст. Викликається тільки після успішного синтаксичного аналізу.
SemanticResult checkSemantics(const AnalysisResult& input, const ParseResult& syntax);
// Друкує семантичні помилки в порядку координат.
void writeSemanticDiagnostics(std::ostream& out, const SemanticResult& semantic);
