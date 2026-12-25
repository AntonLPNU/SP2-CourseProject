// Тема курсового проєкту: «Розробка системних програмних модулів
// та компонент систем програмування». Транслятор вхідної мови V07.
// Модуль: інтерфейс виведення таблиць і діагностик.
// Автор: Волос Антон Володимирович, група КІ-304.
// Дата створення: 01.12.2026. Остання зміна: 25.12.2026.

#pragma once

#include "semantics.h"

#include <iosfwd>

// Повертає текст лексеми для повідомлень і дерева: ім’я, початок рядка або запис.
std::string tokenText(const AnalysisResult& result, const Token& token);

// Записує таблиці лексем, імен і літералів.
// Семантичний результат додає в таблицю імен вид і тип.
void writeTables(std::ostream& output, const AnalysisResult& result,
                 const SemanticResult* semantic = nullptr);

// Записує лише таблицю імен.
void writeNameTable(std::ostream& output, const AnalysisResult& result,
                    const SemanticResult* semantic = nullptr);

// Записує координати й причини помилок або повідомлення про їх відсутність.
void writeDiagnostics(std::ostream& output, const AnalysisResult& result);
