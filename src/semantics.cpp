// Тема курсового проєкту: «Розробка системних програмних модулів
// та компонент систем програмування». Транслятор вхідної мови V07.
// Модуль: семантичний аналізатор, перевірка оголошень, типів і контексту.
// Автор: Волос Антон Володимирович, група КІ-304.
// Дата створення: 01.12.2026. Остання зміна: 25.12.2026.

#include "semantics.h"
#include "results_display.h"

#include <algorithm>
#include <ostream>
#include <string_view>
#include <utility>

namespace
{
using Index = std::size_t;
using T = ValueType;
using K = Kind;

// Перетворює ключове слово типу на тип значення.
T declarationType(K kind)
{
    if (kind == K::Int32) return T::Int32;
    if (kind == K::R32) return T::R32;
    return T::Bool;
}

// Чи є тип числовим.
bool isNumber(T type) { return type == T::Int32 || type == T::R32; }

// Обходить дерево та записує тип кожного вузла.
class Checker
{
public:
    // Готує масиви типів і оголошень потрібного розміру.
    Checker(const AnalysisResult& input, const ParseResult& syntax)
        : input_(input), syntax_(syntax)
    {
        result_.types.resize(syntax.nodes.size(), T::None);
        result_.declarations.resize(input.identifiers.size());
    }

    // Збирає оголошення, а потім перевіряє тіло програми.
    SemanticResult run()
    {
        // Другим дочірнім вузлом програми є її ім’я.
        result_.programName = nameIndex(tokenIndex(syntax_.nodes[*syntax_.root].children[1]));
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
        // insideLoop означає, що вузол лежить у тілі FOR, finished що дочірні вузли перевірено.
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

    // Номер імені в таблиці імен за номером лексеми.
    Index nameIndex(Index token) const { return input_.tokens[token].tableIndex.value(); }
    // Перша лексема вузла. Її координати використовує повідомлення.
    Index tokenIndex(Index node) const
    {
        while (!syntax_.nodes[node].rule.empty())
            node = syntax_.nodes[node].children.front();
        return syntax_.nodes[node].token;
    }

    // Додає повідомлення та повертає Invalid для вузла з помилкою.
    T error(Index index, const char* message)
    {
        const auto& token = input_.tokens[index];
        result_.diagnostics.push_back({token.line, token.column, tokenText(input_, token), message});
        return T::Invalid;
    }

    // Визначає тип листка: імені, константи або рядка.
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

    // Повідомляє про 2147483648 без мінуса. Дужки пропускає, щоб назвати саме число.
    T intOutOfRange(Index node)
    {
        while (syntax_.nodes[node].role == SyntaxRole::Group)
            node = syntax_.nodes[node].children[1];
        return error(tokenIndex(node), "Ціла константа поза діапазоном INT32");
    }

    // Остаточний тип вузла, який використовується як операнд.
    T resolved(Index node)
    {
        const T type = result_.types[node];
        return type == T::IntMinMagnitude ? intOutOfRange(node) : type;
    }

    // Застосовує унарні знаки справа наліво.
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
                return intOutOfRange(parts.back());
            else if (kind == K::LogicalNot ? current != T::Bool : !isNumber(current))
                return error(op, kind == K::LogicalNot ? "Оператор !! потребує BOOL" : "Унарний знак потребує числа");
        }
        return current;
    }

    // Перевіряє типи двох операндів і визначає тип результату.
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

    // Перевіряє ланцюжок операцій одного пріоритету зліва направо.
    T binary(const std::vector<Index>& parts)
    {
        T left = resolved(parts.front());
        for (Index i = 1; i < parts.size(); i += 2)
            left = binaryOperation(tokenIndex(parts[i]), left, resolved(parts[i + 1]));
        return left;
    }

    // Вимагає точного типу вузла. Уже показану помилку не повторює.
    void require(Index node, T expected, const char* message)
    {
        const T got = resolved(node);
        if (got != T::Invalid && got != expected)
            error(tokenIndex(node), message);
    }

    // Застосовує правило, яке відповідає ролі вузла.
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

// Запускає семантичний аналіз дерева.
SemanticResult checkSemantics(const AnalysisResult& input, const ParseResult& syntax)
{
    return Checker(input, syntax).run();
}

// Записує семантичні помилки.
void writeSemanticDiagnostics(std::ostream& out, const SemanticResult& semantic)
{
    for (const auto& item : semantic.diagnostics)
        out << "Семантична помилка. Рядок " << item.line << ", стовпець " << item.column
            << ". " << item.message << ". Лексема «" << item.lexeme << "».\n";
}
