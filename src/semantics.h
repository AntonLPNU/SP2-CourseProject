// Курсовий проєкт з системного програмування. Транслятор V07.
// Волос Антон Володимирович, КІ-304. Версія від 01.12.2026.

#pragma once

#include "parser.h"

enum class ValueType { None, Invalid, Int32, R32, Bool, String, IntMinMagnitude };

struct SemanticResult
{
    std::vector<Diagnostic> diagnostics;
    // Індекс відповідає тому самому вузлу в ParseResult.
    std::vector<ValueType> types;
    // Індекс відповідає таблиці імен лексера.
    std::vector<std::optional<std::size_t>> declarations;
};

// Викликається тільки після успішного синтаксичного аналізу.
SemanticResult checkSemantics(const AnalysisResult& input, const ParseResult& syntax);
void writeSemanticDiagnostics(std::ostream& out, const SemanticResult& semantic);
void writeDeclaredNames(std::ostream& out, const AnalysisResult& input, const SemanticResult& semantic);
