// Курсовий проєкт з системного програмування. Транслятор V07.
// Волос Антон Володимирович, КІ-304. Версія від 01.12.2026.

#include "semantics.h"

#include <algorithm>
#include <ostream>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace
{
using Index = std::size_t;
using T = ValueType;
using K = Kind;

// Перетворює ключове слово типу на внутрішнє значення.
T declarationType(K kind)
{
    if (kind == K::Int32) return T::Int32;
    if (kind == K::R32) return T::R32;
    return T::Bool;
}

// Допускає лише цілі та дійсні операнди для арифметики.
bool isNumber(T type) { return type == T::Int32 || type == T::R32; }

class Checker
{
public:
    // Створює таблиці за кількістю вузлів та імен.
    Checker(const AnalysisResult& input, const ParseResult& syntax)
        : input_(input), syntax_(syntax)
    {
        result_.types.resize(syntax.nodes.size(), T::None);
        result_.declarations.resize(input.identifiers.size());
    }

    // Прив’язує декларації й обходить дерево від дітей до батьків.
    SemanticResult run()
    {
        for (Index i = 0; i < input_.identifiers.size(); ++i)
            names_.emplace(input_.identifiers[i].code, i);
        for (const auto& declaration : syntax_.declarations)
        {
            const Index id = nameIndex(declaration.nameToken);
            auto& saved = result_.declarations[id];
            if (saved)
                error(declaration.nameToken, "Повторне оголошення змінної");
            else
                saved = declaration.typeToken;
        }

        // Дерево обходиться знизу догори без рекурсії на стеку C++.
        struct Step { Index node; bool insideLoop; bool finished; };
        std::vector<Step> stack{{syntax_.nodes[*syntax_.root].children.back(), false, false}};
        while (!stack.empty())
        {
            const Step step = stack.back();
            stack.pop_back();
            const auto& node = syntax_.nodes[step.node];
            if (step.finished || node.rule.empty())
                result_.types[step.node] = checkNode(step.node, step.insideLoop);
            else
            {
                stack.push_back({step.node, step.insideLoop, true});
                for (Index i = node.children.size(); i > 0; --i)
                {
                    // Список операторів FOR починається після токена DO.
                    const bool insideLoop = step.insideLoop ||
                        (node.role == SyntaxRole::For && i - 1 == node.children.size() - 2);
                    stack.push_back({node.children[i - 1], insideLoop, false});
                }
            }
        }
        std::stable_sort(result_.diagnostics.begin(), result_.diagnostics.end(),
            [](const Diagnostic& a, const Diagnostic& b) {
                return std::pair{a.line, a.column} < std::pair{b.line, b.column};
            });
        return std::move(result_);
    }

private:
    const AnalysisResult& input_;
    const ParseResult& syntax_;
    SemanticResult result_;
    std::unordered_map<std::string, Index> names_;

    // Отримує індекс імені за атрибутом токена.
    Index nameIndex(Index token) const { return names_.at(input_.tokens[token].attribute); }
    // Знаходить опорний токен для діагностики.
    Index tokenIndex(Index node) const
    {
        while (!syntax_.nodes[node].rule.empty())
            node = syntax_.nodes[node].children.front();
        return syntax_.nodes[node].token;
    }

    // Реєструє порушення і повертає Invalid для блокування похідних помилок.
    T error(Index index, const char* message)
    {
        const auto& token = input_.tokens[index];
        const auto name = token.kind == K::Identifier ? input_.identifiers[nameIndex(index)].value : token.lexeme;
        result_.diagnostics.push_back({token.line, token.column, name, message});
        return T::Invalid;
    }

    // Визначає тип листка і перевіряє допустимість константи.
    T atom(Index index)
    {
        const auto& token = input_.tokens[index];
        switch (token.kind)
        {
        case K::Identifier:
            if (const auto declaration = result_.declarations[nameIndex(index)])
                return declarationType(input_.tokens[*declaration].kind);
            return error(index, "Змінну не оголошено");
        case K::IntegerLiteral:
        {
            if (std::holds_alternative<std::int32_t>(token.numericValue))
                return T::Int32;
            const auto start = token.lexeme.find_first_not_of('0');
            if (start != std::string::npos && std::string_view(token.lexeme).substr(start) == "2147483648")
                return T::IntMinMagnitude;
            return error(index, "Ціла константа поза діапазоном INT32");
        }
        case K::RealLiteral:
            if (std::holds_alternative<float>(token.numericValue))
                return T::R32;
            return error(index, "Дійсна константа поза діапазоном R32");
        case K::True: case K::False: return T::Bool;
        case K::StringLiteral: return T::String;
        default: return T::None;
        }
    }

    // Отримує тип токена або раніше перевіреного піддерева.
    T resolved(Index node)
    {
        const T type = result_.types[node];
        if (type == T::IntMinMagnitude)
            return error(tokenIndex(node), "Ціла константа поза діапазоном INT32");
        return type;
    }

    // Перевіряє ланцюжок префіксів, включно з мінімальним INT32.
    T unary(const std::vector<Index>& parts)
    {
        T current = result_.types[parts.back()];
        for (Index i = parts.size() - 1; i != 0;)
        {
            const Index op = tokenIndex(parts[--i]);
            const auto kind = input_.tokens[op].kind;
            if (current == T::Invalid)
                return current;
            if (current == T::IntMinMagnitude && kind == K::Subtract)
                current = T::Int32;
            else if (current == T::IntMinMagnitude)
                return error(tokenIndex(parts.back()), "Ціла константа поза діапазоном INT32");
            else if (kind == K::LogicalNot ? current != T::Bool : !isNumber(current))
                return error(op, kind == K::LogicalNot ? "Оператор !! потребує BOOL" : "Унарний знак потребує числа");
        }
        return current;
    }

    // Визначає сумісність двох операндів і тип результату.
    T binaryOperation(Index op, T left, T right)
    {
        if (left == T::Invalid || right == T::Invalid)
            return T::Invalid;
        switch (input_.tokens[op].kind)
        {
        case K::LogicalAnd: case K::LogicalOr:
            if (left == T::Bool && right == T::Bool) return T::Bool;
            return error(op, "Логічна операція потребує двох значень BOOL");
        case K::Modulo:
            if (left == T::Int32 && right == T::Int32) return T::Int32;
            return error(op, "Оператор % потребує двох значень INT32");
        default:
            if (!isNumber(left) || !isNumber(right))
                return error(op, "Оператор потребує двох числових операндів");
            switch (input_.tokens[op].kind)
            {
            case K::LessEqual: case K::GreaterEqual: case K::Equal: case K::NotEqual: return T::Bool;
            case K::Divide: return T::R32;
            default: return (left == T::R32 || right == T::R32) ? T::R32 : T::Int32;
            }
        }
    }

    // Проходить послідовність операцій одного рівня зліва направо.
    T binary(const std::vector<Index>& parts)
    {
        T left = resolved(parts.front());
        for (Index i = 1; i < parts.size(); i += 2)
            left = binaryOperation(tokenIndex(parts[i]), left, resolved(parts[i + 1]));
        return left;
    }

    // Зіставляє тип вузла з вимогами контексту.
    void require(Index node, T expected, const char* message)
    {
        const T got = resolved(node);
        if (got != T::Invalid && got != expected)
            error(tokenIndex(node), message);
    }

    // Перевіряє роль вузла та допустимість BREAK у поточному тілі.
    T checkNode(Index index, bool insideLoop)
    {
        const auto& node = syntax_.nodes[index];
        if (node.rule.empty())
            return atom(node.token);
        const auto& c = node.children;
        switch (node.role)
        {
        case SyntaxRole::Binary: return binary(c);
        case SyntaxRole::Unary: return unary(c);
        case SyntaxRole::Group: return result_.types[c[1]];
        case SyntaxRole::Assignment:
        {
            const T left = resolved(c[0]);
            const T right = resolved(c[2]);
            if (left != T::Invalid && right != T::Invalid &&
                left != right && !(left == T::R32 && right == T::Int32))
                error(tokenIndex(c[1]), "Тип виразу несумісний з типом змінної");
            break;
        }
        case SyntaxRole::Output:
            for (Index i = 1; i < c.size(); i += 2)
                resolved(c[i]);
            break;
        case SyntaxRole::If:
            require(c[1], T::Bool, "Умова IF повинна мати тип BOOL");
            break;
        case SyntaxRole::For:
            require(c[1], T::Int32, "Змінна FOR повинна мати тип INT32");
            require(c[3], T::Int32, "Початкова межа FOR повинна мати тип INT32");
            require(c[5], T::Int32, "Кінцева межа FOR повинна мати тип INT32");
            break;
        case SyntaxRole::Break:
            if (!insideLoop)
                error(tokenIndex(c.front()), "BREAK дозволено лише в тілі FOR");
            break;
        default: break;
        }
        return T::None;
    }
};
}

// Запускає перевірку для синтаксично коректної програми.
SemanticResult checkSemantics(const AnalysisResult& input, const ParseResult& syntax)
{
    return Checker(input, syntax).run();
}

// Друкує повідомлення з координатами й лексемою.
void writeSemanticDiagnostics(std::ostream& out, const SemanticResult& semantic)
{
    for (const auto& item : semantic.diagnostics)
        out << "Семантична помилка. Рядок " << item.line << ", стовпець " << item.column
            << ". " << item.message << ". Лексема «" << item.lexeme << "».\n";
}

// Показує типи та місця оголошення змінних.
void writeDeclaredNames(std::ostream& out, const AnalysisResult& input, const SemanticResult& semantic)
{
    out << "\n=== ТИПИ ОГОЛОШЕНИХ ЗМІННИХ ===\n";
    for (std::size_t i = 0; i < input.identifiers.size(); ++i)
        if (const auto declaration = semantic.declarations[i])
            out << input.identifiers[i].code << "  " << input.identifiers[i].value << "  "
                << input.tokens[*declaration].lexeme << "  рядок " << input.tokens[*declaration].line << '\n';
}
