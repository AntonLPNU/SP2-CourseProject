// Курсовий проєкт з системного програмування. Транслятор V07.
// Волос Антон Володимирович, КІ-304. Версія від 01.12.2026.

#include "parser.h"

#include <algorithm>
#include <initializer_list>
#include <ostream>
#include <utility>

namespace
{
using Node = std::size_t;
using K = Kind;

class Parser
{
public:
    // Використовує спільний потік токенів без дублювання.
    explicit Parser(const AnalysisResult& input) : input_(input) {}

    // Запускає розбір і збирає діагностику неповної програми.
    ParseResult run()
    {
        try
        {
            const Node program = parseProgram();
            if (!atEnd())
            {
                report("Після завершального END очікується кінець файлу");
                pos_ = input_.tokens.size();
            }
            if (result_.diagnostics.empty())
                result_.root = program;
        }
        catch (const Diagnostic& error)
        {
            result_.diagnostics.push_back(error);
            // Пошкоджений заголовок не заважає перевірити тіло, якщо знайдено BEGIN.
            while (!atEnd() && !is(K::Begin))
                ++pos_;
            if (!atEnd())
                parseBlock();
            if (!atEnd())
            {
                report("Після завершального END очікується кінець файлу");
                pos_ = input_.tokens.size();
            }
        }
        if (!result_.diagnostics.empty())
        {
            result_.nodes.clear();
            result_.declarations.clear();
        }
        return std::move(result_);
    }

private:
    const AnalysisResult& input_;
    ParseResult result_;
    std::size_t pos_ = 0;

    enum class BodyKind { Block, For, Then, Else };
    struct BodyFrame
    {
        BodyKind kind;
        std::vector<Node> header;
        std::vector<Node> statements;
        bool needsStatement = true;
    };

    struct BinaryOperator
    {
        int priority;
        const char* rule;
        bool comparison = false;
    };
    struct PendingOperator { BinaryOperator info; Node token; };
    struct ExpressionFrame
    {
        std::optional<Node> open;
        std::vector<Node> values;
        std::vector<PendingOperator> operators;
        std::vector<Node> prefixes;
        bool needsAtom = true;
        bool compared = false;
    };

    // Перевіряє кінець потоку без доступу за межею.
    bool atEnd() const { return pos_ == input_.tokens.size(); }
    // Зіставляє поточний клас без споживання токена.
    bool is(K kind) const { return !atEnd() && input_.tokens[pos_].kind == kind; }
    // Перевіряє належність поточного токена до набору.
    bool oneOf(std::initializer_list<K> kinds) const
    {
        return !atEnd() &&
            std::find(kinds.begin(), kinds.end(), input_.tokens[pos_].kind) != kinds.end();
    }

    // Вказує координати поточного токена або кінця файла.
    Diagnostic diagnostic(const char* message) const
    {
        if (atEnd())
            return {input_.eofLine, input_.eofColumn, "кінець файлу", message};
        const Token& token = input_.tokens[pos_];
        return {token.line, token.column, token.lexeme, message};
    }

    [[noreturn]] void fail(const char* message) const
    {
        throw diagnostic(message);
    }

    // Зберігає повідомлення для подальшого відновлення.
    void report(const char* message)
    {
        result_.diagnostics.push_back(diagnostic(message));
    }

    // Визначає початок групи оголошень.
    bool startsType() const { return oneOf({K::Int32, K::R32, K::Bool}); }

    // Перевіряє можливу точку відновлення перед оператором.
    bool startsStatement() const
    {
        return oneOf({K::Identifier, K::InputLn, K::OutputLn, K::Begin, K::If, K::For, K::Break});
    }

    // Споживає токен і створює листок дерева.
    Node take()
    {
        result_.nodes.push_back({"", pos_++, {}});
        return result_.nodes.size() - 1;
    }

    // Вимагає заданий клас або передає діагностику обробнику.
    Node expect(K kind, const char* message)
    {
        if (!is(kind))
            fail(message);
        return take();
    }

    // Створює внутрішній вузол з упорядкованими дочірніми індексами.
    Node branch(const char* rule, std::vector<Node> children, SyntaxRole role = SyntaxRole::Other)
    {
        result_.nodes.push_back({rule, 0, std::move(children), role});
        return result_.nodes.size() - 1;
    }

    // Розбирає заголовок, оголошення й основний блок.
    Node parseProgram()
    {
        const Node start = expect(K::MainProgram, "Очікується MAINPROGRAM");
        const Node name = expect(K::Identifier, "Очікується ім’я програми");
        const Node define = expect(K::Define, "Очікується DEFINE");
        const Node declarations = parseDeclarations();
        const Node body = parseBlock();
        return branch("програма", {start, name, define, declarations, body});
    }

    // Реєструє типи та імена для семантичного аналізу.
    Node parseDeclarations()
    {
        std::vector<Node> declarations;
        if (!startsType())
            report("В оголошенні очікується INT32, R32 або BOOL");
        while (!atEnd() && !is(K::Begin))
        {
            if (!startsType())
            {
                // Зупиняємося перед наступним типом або тілом програми.
                if (is(K::Semicolon))
                    ++pos_;
                else
                {
                    while (!atEnd() && !startsType() && !oneOf({K::Begin, K::Semicolon}))
                        ++pos_;
                }
                continue;
            }
            try
            {
                const auto typeToken = pos_;
                const Node type = take();
                const Node names = parseIdentifiers(typeToken);
                const Node delimiter = expect(K::Semicolon, "Після оголошення очікується ';'");
                declarations.push_back(branch("оголошення", {type, names, delimiter}));
                if (!atEnd() && !is(K::Begin) && !startsType())
                    report("Очікується оголошення або BEGIN");
            }
            catch (const Diagnostic& error)
            {
                result_.diagnostics.push_back(error);
            }
        }
        return branch("список оголошень", std::move(declarations));
    }

    // Збирає список ідентифікаторів через кому.
    Node parseIdentifiers(std::optional<std::size_t> typeToken = std::nullopt)
    {
        std::vector<Node> children;
        for (;;)
        {
            const auto nameToken = pos_;
            children.push_back(expect(K::Identifier, "У списку очікується ідентифікатор"));
            if (typeToken)
                result_.declarations.push_back({nameToken, *typeToken});
            if (!is(K::Comma))
                break;
            children.push_back(take());
        }
        return branch("список ідентифікаторів", std::move(children));
    }

    // Вибирає продукцію оператора за поточним токеном.
    void parseStatement(std::vector<BodyFrame>& frames)
    {
        if (atEnd())
            fail("Очікується оператор");
        auto& statements = frames.back().statements;
        switch (input_.tokens[pos_].kind)
        {
        case K::Identifier: statements.push_back(parseAssignment()); break;
        case K::InputLn: statements.push_back(parseInput()); break;
        case K::OutputLn: statements.push_back(parseOutput()); break;
        case K::Begin: frames.push_back(openBlock()); break;
        case K::If: frames.push_back(openIf()); break;
        case K::For: frames.push_back(openFor()); break;
        case K::Break: statements.push_back(branch("вихід із циклу", {take()}, SyntaxRole::Break)); break;
        default: fail("Очікується оператор V07");
        }
    }

    // Перевіряє початок складеного оператора.
    Node expectBegin()
    {
        return expect(K::Begin, "Очікується BEGIN");
    }

    // Створює рамку для тіла між BEGIN і END.
    BodyFrame openBlock()
    {
        return {BodyKind::Block, {expectBegin()}, {}};
    }

    // Замикає вкладені рамки та відновлює позицію після помилок.
    Node parseBlock()
    {
        // Кожна рамка зберігає місце повернення для вкладеного блока або циклу.
        if (!is(K::Begin))
        {
            report("Очікується BEGIN");
            return branch("блок", {});
        }
        std::vector<BodyFrame> frames{openBlock()};
        for (;;)
        {
            auto& frame = frames.back();
            if (frame.needsStatement && is(K::Semicolon))
            {
                // Окрема ';' у позиції оператора створює вузол без дії.
                frame.statements.push_back(branch("порожній оператор", {take()}, SyntaxRole::Empty));
                continue;
            }
            if (frame.needsStatement && !atEnd() && !is(K::End) &&
                !(is(K::Else) && frame.kind == BodyKind::Then))
            {
                frame.needsStatement = false;
                const auto start = pos_;
                try
                {
                    parseStatement(frames);
                }
                catch (const Diagnostic& error)
                {
                    result_.diagnostics.push_back(error);
                    // Не поглинаємо END або ELSE, якими керує зовнішня конструкція.
                    auto boundary = [&] {
                        return oneOf({K::Semicolon, K::End}) ||
                            (is(K::Else) && frame.kind == BodyKind::Then) ||
                            (pos_ > start && startsStatement());
                    };
                    while (!atEnd() && !boundary())
                        ++pos_;
                    if (pos_ > start && startsStatement())
                        frame.needsStatement = true;
                }
                continue;
            }

            // Після непорожнього оператора перша ';' розділяє оператори.
            // Наступна ';' буде порожнім оператором у новій позиції.
            if (is(K::Semicolon))
            {
                frame.statements.push_back(take());
                if (!is(K::End) && !atEnd())
                {
                    frame.needsStatement = true;
                    continue;
                }
            }

            if (atEnd())
            {
                report("Очікується END");
                return branch("блок", {});
            }
            const bool missingEnd = is(K::Else) && frame.kind == BodyKind::Then;
            if (missingEnd)
                report("Перед ELSE очікується END");
            else if (!is(K::End))
            {
                report("Очікується END або ';' між операторами");
                while (!atEnd() && !oneOf({K::Semicolon, K::End, K::Else}) && !startsStatement())
                    ++pos_;
                if (is(K::Else) && frame.kind != BodyKind::Then)
                    ++pos_;
                frame.needsStatement = startsStatement();
                continue;
            }
            const Node end = missingEnd ? branch("відсутній END", {}) : take();
            const Node body = branch("список операторів", std::move(frame.statements));
            Node complete;
            if (frame.kind == BodyKind::For)
            {
                frame.header.push_back(body);
                frame.header.push_back(end);
                complete = branch("цикл", std::move(frame.header), SyntaxRole::For);
            }
            else
            {
                const Node block = branch("блок", {frame.header.back(), body, end});
                if (frame.kind == BodyKind::Block)
                    complete = block;
                else
                {
                    frame.header.back() = block;
                    if (frame.kind == BodyKind::Then && is(K::Else))
                    {
                        frame.header.push_back(take());
                        if (is(K::Begin))
                            frame.header.push_back(take());
                        else
                        {
                            report("Після ELSE очікується BEGIN");
                            frame.header.push_back(branch("відсутній BEGIN", {}));
                        }
                        frame.kind = BodyKind::Else;
                        frame.statements.clear();
                        frame.needsStatement = true;
                        continue;
                    }
                    complete = branch("розгалуження", std::move(frame.header), SyntaxRole::If);
                }
            }
            frames.pop_back();
            if (frames.empty())
                return complete;
            frames.back().statements.push_back(complete);
        }
    }

    // Розбирає ціль, знак присвоєння і праву частину.
    Node parseAssignment()
    {
        const Node name = take();
        const Node assign = expect(K::Assign, "Після ідентифікатора очікується '::='");
        const Node expression = parseExpression();
        return branch("присвоєння", {name, assign, expression}, SyntaxRole::Assignment);
    }

    // Вимагає список змінних для INPUTLN.
    Node parseInput()
    {
        const Node key = take();
        const Node names = parseIdentifiers();
        return branch("ввід", {key, names}, SyntaxRole::Input);
    }

    // Дозволяє чергувати вирази й літерали в OUTPUTLN.
    Node parseOutput()
    {
        std::vector<Node> children{take()};
        for (;;)
        {
            // Рядковий літерал допускається тут як окремий об’єкт виводу.
            children.push_back(is(K::StringLiteral) ? take() : parseExpression());
            if (!is(K::Comma))
                break;
            children.push_back(take());
        }
        return branch("вивід", std::move(children), SyntaxRole::Output);
    }

    // Готує рамку першої гілки IF після розбору умови.
    BodyFrame openIf()
    {
        const Node key = take();
        const Node condition = parseExpression();
        return {BodyKind::Then, {key, condition, expectBegin()}, {}};
    }

    // Зберігає лічильник і дві межі до початку тіла FOR.
    BodyFrame openFor()
    {
        const Node key = take();
        const Node name = expect(K::Identifier, "Після FOR очікується ідентифікатор");
        const Node assign = expect(K::Assign, "У заголовку FOR очікується '::='");
        const Node first = parseExpression();
        const Node comma = expect(K::Comma, "Між межами FOR очікується ','");
        const Node last = parseExpression();
        const Node marker = expect(K::Do, "Після межі FOR очікується DO");
        return {BodyKind::For, {key, name, assign, first, comma, last, marker}, {}};
    }

    // Повертає пріоритет і правило для поточної операції.
    std::optional<BinaryOperator> currentBinaryOperator() const
    {
        if (atEnd())
            return std::nullopt;
        switch (input_.tokens[pos_].kind)
        {
        case K::LogicalOr: return BinaryOperator{1, "логічне АБО"};
        case K::LogicalAnd: return BinaryOperator{2, "логічне І"};
        case K::Equal: case K::NotEqual: return BinaryOperator{3, "порівняння", true};
        case K::LessEqual: case K::GreaterEqual: return BinaryOperator{4, "порівняння", true};
        case K::Add: case K::Subtract: return BinaryOperator{5, "сума"};
        case K::Multiply: case K::Divide: case K::Modulo: return BinaryOperator{6, "добуток"};
        default: return std::nullopt;
        }
    }

    // Приєднує префікси та додає операнд до рамки.
    void pushAtom(ExpressionFrame& frame, Node atom)
    {
        if (!frame.prefixes.empty())
        {
            frame.prefixes.push_back(atom);
            atom = branch("унарний вираз (справа наліво)", std::move(frame.prefixes), SyntaxRole::Unary);
            frame.prefixes.clear();
        }
        frame.values.push_back(atom);
        frame.needsAtom = false;
    }

    // Згортає операції з пріоритетом не нижчим за поріг.
    void reduce(ExpressionFrame& frame, int untilPriority)
    {
        while (!frame.operators.empty() && frame.operators.back().info.priority >= untilPriority)
        {
            const auto op = frame.operators.back();
            frame.operators.pop_back();
            const Node right = frame.values.back();
            frame.values.pop_back();
            const Node left = frame.values.back();
            // Повторення одного рівня зберігаємо у порядку обчислення зліва направо.
            if (!op.info.comparison && result_.nodes[left].rule == op.info.rule)
            {
                auto& children = result_.nodes[left].children;
                children.push_back(op.token);
                children.push_back(right);
            }
            else
                frame.values.back() = branch(op.info.rule, {left, op.token, right}, SyntaxRole::Binary);
        }
    }

    // Обробляє рамки дужок і забороняє ланцюжки порівнянь.
    Node parseExpression()
    {
        // Окрема рамка для кожної '(' зберігає пріоритети й унарні префікси.
        std::vector<ExpressionFrame> frames(1);
        for (;;)
        {
            auto& frame = frames.back();
            if (frame.needsAtom)
            {
                while (oneOf({K::LogicalNot, K::Add, K::Subtract}))
                    frame.prefixes.push_back(take());
                if (is(K::LeftParen))
                {
                    const Node open = take();
                    frames.emplace_back();
                    frames.back().open = open;
                }
                else if (oneOf({K::Identifier, K::IntegerLiteral, K::RealLiteral, K::True, K::False}))
                    pushAtom(frame, take());
                else
                    fail("Очікується операнд або '('");
                continue;
            }

            if (const auto op = currentBinaryOperator())
            {
                if (op->comparison && frame.compared)
                    fail("У підвиразі дозволене одне порівняння без дужок");
                if (op->comparison)
                    frame.compared = true;
                else if (op->priority <= 2)
                    frame.compared = false;
                reduce(frame, op->priority);
                frame.operators.push_back({*op, take()});
                frame.needsAtom = true;
                continue;
            }

            reduce(frame, 0);
            const Node value = frame.values.back();
            if (!frame.open)
                return value;
            const Node close = expect(K::RightParen, "Очікується ')'");
            const Node group = branch("вираз у дужках", {*frame.open, value, close}, SyntaxRole::Group);
            frames.pop_back();
            pushAtom(frames.back(), group);
        }
    }
};
}

// Повертає дерево, декларації та виявлені помилки.
ParseResult parse(const AnalysisResult& lexer)
{
    return Parser(lexer).run();
}

// Розрізняє пропущений розбір і невдалий розбір.
void writeSyntaxDiagnostics(std::ostream& out, const ParseResult* syntax)
{
    if (!syntax)
        out << "Синтаксичний аналіз пропущено через лексичні помилки.\n";
    else if (!syntax->diagnostics.empty())
    {
        for (const auto& error : syntax->diagnostics)
            out << "Синтаксична помилка. Рядок " << error.line << ", стовпець " << error.column
                << ". " << error.message << ". Отримано «" << error.lexeme << "».\n";
    }
    else
        out << "Синтаксичних помилок не виявлено.\n";
}

// Друкує дерево з відступами та координатами листків.
void writeParseTree(std::ostream& out, const AnalysisResult& lexer, const ParseResult& syntax)
{
    if (!syntax.root)
    {
        writeSyntaxDiagnostics(out, &syntax);
        return;
    }

    // Обхід через власний стек зберігає порядок листків вхідного файлу.
    std::vector<std::pair<Node, std::size_t>> pending{{*syntax.root, 0}};
    while (!pending.empty())
    {
        const auto [id, depth] = pending.back();
        pending.pop_back();
        const SyntaxNode& node = syntax.nodes[id];
        if (depth != 0)
        {
            constexpr std::size_t visibleDepth = 24;
            out << std::string(std::min(depth - 1, visibleDepth) * 2, ' ') << "|- ";
            // Для дуже глибоких дерев номер рівня замінює надмірні відступи.
            if (depth > visibleDepth + 1)
                out << "[глибина " << depth << "] ";
        }
        if (!node.rule.empty())
        {
            out << '<' << node.rule << ">\n";
            for (auto child = node.children.rbegin(); child != node.children.rend(); ++child)
                pending.emplace_back(*child, depth + 1);
        }
        else
        {
            const Token& token = lexer.tokens[node.token];
            out << token.lexeme << " [" << token.line << ':' << token.column << "]\n";
        }
    }

    out << "\nОголошення (ім’я, тип, позиція)\n";
    for (const auto& declaration : syntax.declarations)
    {
        const Token& name = lexer.tokens[declaration.nameToken];
        out << name.lexeme << "  " << lexer.tokens[declaration.typeToken].lexeme
            << "  " << name.line << ':' << name.column << '\n';
    }
}
