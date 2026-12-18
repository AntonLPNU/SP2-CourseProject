// Курсовий проєкт з системного програмування. Транслятор V07.
// Волос Антон Володимирович, КІ-304. Версія від 01.12.2026.

#pragma once

#include "lexer.h"

#include <iosfwd>

enum class SyntaxRole { Other, Assignment, Input, Output, If, For, Break, Binary, Unary, Group, Empty };

struct SyntaxNode
{
    std::string rule;
    std::size_t token = 0;
    std::vector<std::size_t> children;
    SyntaxRole role = SyntaxRole::Other;
};

struct Declaration
{
    std::size_t nameToken;
    std::size_t typeToken;
};

struct ParseResult
{
    std::vector<SyntaxNode> nodes;
    std::vector<Declaration> declarations;
    std::optional<std::size_t> root;
    std::vector<Diagnostic> diagnostics;
};

// Викликається після успішного лексичного аналізу.
ParseResult parse(const AnalysisResult& lexer);
void writeParseTree(std::ostream& out, const AnalysisResult& lexer, const ParseResult& syntax);
void writeSyntaxDiagnostics(std::ostream& out, const ParseResult* syntax);
