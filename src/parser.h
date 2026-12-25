// Тема курсового проєкту: «Розробка системних програмних модулів
// та компонент систем програмування». Транслятор вхідної мови V07.
// Модуль: інтерфейс синтаксичного аналізатора, структура дерева розбору.
// Автор: Волос Антон Володимирович, група КІ-304.
// Дата створення: 01.12.2026. Остання зміна: 25.12.2026.

#pragma once

#include "lexer.h"

#include <iosfwd>

// Роль вузла дерева. За нею наступні фази обирають правило обробки.
enum class SyntaxRole { Other, Assignment, Input, Output, If, For, Break, Binary, Unary, Group, Empty };

// Вузол дерева розбору. Усі вузли лежать в одному векторі,
// тому зв’язки задано номерами, а не вказівниками.
struct SyntaxNode
{
    std::string rule;                  // Назва нетермінала. Порожня для листка.
    std::size_t token = 0;             // Номер лексеми, якщо вузол є листком.
    std::vector<std::size_t> children; // Номери дочірніх вузлів зліва направо.
    SyntaxRole role = SyntaxRole::Other;
};

// Оголошення змінної: номери лексем імені та типу.
struct Declaration
{
    std::size_t nameToken;
    std::size_t typeToken;
};

// Результат синтаксичного аналізу.
struct ParseResult
{
    std::vector<SyntaxNode> nodes;
    std::vector<Declaration> declarations;
    std::optional<std::size_t> root;   // Порожній, якщо є помилки.
    std::vector<Diagnostic> diagnostics;
};

// Будує дерево розбору. Викликається після успішного лексичного аналізу.
ParseResult parse(const AnalysisResult& lexer);
// Друкує дерево з відступами та список оголошень.
void writeParseTree(std::ostream& out, const AnalysisResult& lexer, const ParseResult& syntax);
// Друкує синтаксичні помилки. Нульовий вказівник означає пропущену фазу.
void writeSyntaxDiagnostics(std::ostream& out, const ParseResult* syntax);
