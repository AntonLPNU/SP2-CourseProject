// Тема курсового проєкту: «Розробка системних програмних модулів
// та компонент систем програмування». Транслятор вхідної мови V07.
// Модуль: синтаксичний аналізатор, низхідний розбір із явними стеками.
// Автор: Волос Антон Володимирович, група КІ-304.
// Дата створення: 01.12.2026. Остання зміна: 25.12.2026.

#include "parser.h"
#include "results_display.h"

#include <algorithm>
#include <initializer_list>
#include <ostream>
#include <utility>

namespace
{
using Node = std::size_t;
using K = Kind;

// Низхідний аналізатор. Вкладені блоки й дужки зберігає у власних стеках.
class Parser
{
public:
    // Приймає таблицю лексем без лексичних помилок.
    explicit Parser(const AnalysisResult& input) : input_(input) {}

    // Розбирає всю програму та повертає дерево або список помилок.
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
            addDiagnostic(error);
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

    // Вид тіла: звичайний блок, цикл, гілка IF або гілка ELSE.
    enum class BodyKind { Block, For, Then, Else };
    // Стан розбору одного відкритого тіла.
    struct BodyFrame
    {
        BodyKind kind;
        std::vector<Node> header;      // Вузли заголовка конструкції.
        std::vector<Node> statements;  // Прочитані оператори й роздільники.
        bool needsStatement = true;    // Чи може тут починатися оператор.
    };

    // Пріоритет бінарної операції та назва її правила. Більше число зв’язує сильніше.
    struct BinaryOperator
    {
        int priority;
        const char* rule;
        bool comparison = false;
    };
    // Операція, яка чекає на правий операнд.
    struct PendingOperator { BinaryOperator info; Node token; };
    // Стан розбору виразу на одному рівні дужок.
    struct ExpressionFrame
    {
        std::optional<Node> open;                // Відкривальна дужка, якщо вона є.
        std::vector<Node> values;
        std::vector<PendingOperator> operators;
        std::vector<Node> prefixes;
        bool needsAtom = true;                   // Чи очікується операнд.
        bool compared = false;                   // Чи було порівняння в цьому підвиразі.
    };

    // Чи прочитано всі лексеми.
    bool atEnd() const { return pos_ == input_.tokens.size(); }
    // Чи має поточна лексема вказаний клас.
    bool is(K kind) const { return !atEnd() && input_.tokens[pos_].kind == kind; }
    // Чи належить поточна лексема до одного з указаних класів.
    bool oneOf(std::initializer_list<K> kinds) const
    {
        return !atEnd() &&
            std::find(kinds.begin(), kinds.end(), input_.tokens[pos_].kind) != kinds.end();
    }

    // Складає повідомлення з координатами поточної лексеми або кінця файла.
    Diagnostic diagnostic(const char* message) const
    {
        if (atEnd())
            return {input_.eofLine, input_.eofColumn, "кінець файлу", message};
        const Token& token = input_.tokens[pos_];
        return {token.line, token.column, tokenText(input_, token), message};
    }

    // Перериває розбір поточної конструкції. Виняток перехоплює код відновлення.
    [[noreturn]] void fail(const char* message) const
    {
        throw diagnostic(message);
    }

    // Зберігає повідомлення. Друге повідомлення про ту саму позицію
    // є наслідком першого, тому його відкидаємо.
    void addDiagnostic(const Diagnostic& error)
    {
        auto& saved = result_.diagnostics;
        if (saved.empty() || saved.back().line != error.line || saved.back().column != error.column)
            saved.push_back(error);
    }

    // Додає повідомлення й дозволяє продовжити розбір.
    void report(const char* message) { addDiagnostic(diagnostic(message)); }

    // Чи починає поточна лексема оголошення.
    bool startsType() const { return oneOf({K::Int32, K::R32, K::Bool}); }

    // Чи починає поточна лексема оператор.
    bool startsStatement() const
    {
        return oneOf({K::Identifier, K::InputLn, K::OutputLn, K::Begin, K::If, K::For, K::Break});
    }

    // Чи можна після помилки продовжити розбір із поточної лексеми.
    // Ім’я приймаємо лише разом зі знаком ::=, бо інакше воно може бути
    // залишком пошкодженого оператора.
    bool resumesStatement() const
    {
        return startsStatement() && (!is(K::Identifier) ||
            (pos_ + 1 < input_.tokens.size() && input_.tokens[pos_ + 1].kind == K::Assign));
    }

    // Споживає поточну лексему та створює для неї листок дерева.
    Node take()
    {
        result_.nodes.push_back({"", pos_++, {}});
        return result_.nodes.size() - 1;
    }

    // Споживає обов’язкову лексему. Якщо її немає, перериває розбір конструкції.
    Node expect(K kind, const char* message)
    {
        if (!is(kind))
            fail(message);
        return take();
    }

    // Споживає обов’язкову лексему. Якщо її немає, повідомляє про помилку
    // та ставить порожній вузол, ніби лексему було записано.
    Node require(K kind, const char* message)
    {
        if (is(kind))
            return take();
        report(message);
        return branch("відсутня лексема", {});
    }

    // Створює внутрішній вузол дерева.
    Node branch(const char* rule, std::vector<Node> children, SyntaxRole role = SyntaxRole::Other)
    {
        result_.nodes.push_back({rule, 0, std::move(children), role});
        return result_.nodes.size() - 1;
    }

    // <програма>: заголовок, оголошення та основний блок.
    Node parseProgram()
    {
        const Node start = expect(K::MainProgram, "Очікується MAINPROGRAM");
        const Node name = expect(K::Identifier, "Очікується ім’я програми");
        const Node define = expect(K::Define, "Очікується DEFINE");
        const Node declarations = parseDeclarations();
        const Node body = parseBlock();
        return branch("програма", {start, name, define, declarations, body});
    }

    // Один або кілька рядків <оголошення> до BEGIN.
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
                addDiagnostic(error);
            }
        }
        return branch("список оголошень", std::move(declarations));
    }

    // <список_імен>. Для оголошення також запам’ятовує пари «ім’я, тип».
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

    // <оператор>. За першою лексемою обирає правило.
    // Для вкладеної конструкції лише відкриває нову рамку.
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

    // Читає обов’язковий BEGIN.
    Node expectBegin()
    {
        return expect(K::Begin, "Очікується BEGIN");
    }

    // Відкриває рамку вкладеного блока.
    BodyFrame openBlock()
    {
        return {BodyKind::Block, {expectBegin()}, {}};
    }

    // <блок> разом з усіма вкладеними блоками, розгалуженнями та циклами.
    // Повертає вузол після END, який закриває першу рамку.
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
                    addDiagnostic(error);
                    // Не поглинаємо END або ELSE, якими керує зовнішня конструкція.
                    auto boundary = [&] {
                        return oneOf({K::Semicolon, K::End}) ||
                            (is(K::Else) && frame.kind == BodyKind::Then) ||
                            (pos_ > start && resumesStatement());
                    };
                    while (!atEnd() && !boundary())
                        ++pos_;
                    if (pos_ > start && resumesStatement())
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
                while (!atEnd() && !oneOf({K::Semicolon, K::End, K::Else}) && !resumesStatement())
                    ++pos_;
                if (is(K::Else) && frame.kind != BodyKind::Then)
                    ++pos_;
                frame.needsStatement = resumesStatement();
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

    // <присвоєння>: ім’я, знак ::= і вираз.
    Node parseAssignment()
    {
        const Node name = take();
        const Node assign = expect(K::Assign, "Після ідентифікатора очікується '::='");
        const Node expression = parseExpression();
        return branch("присвоєння", {name, assign, expression}, SyntaxRole::Assignment);
    }

    // <ввід>: INPUTLN і список імен.
    Node parseInput()
    {
        const Node key = take();
        const Node names = parseIdentifiers();
        return branch("ввід", {key, names}, SyntaxRole::Input);
    }

    // <вивід>: OUTPUTLN і список виразів або рядкових літералів.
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

    // Шукає продовження пошкодженого заголовка. Зупиняється на потрібному
    // слові, крапці з комою, END або на ключовому слові іншого оператора.
    void skipHeader(K wanted)
    {
        while (!atEnd() && !oneOf({wanted, K::Semicolon, K::End, K::Else, K::InputLn, K::OutputLn,
                                   K::Begin, K::If, K::For, K::Break}))
            ++pos_;
    }

    // Заголовок <умова>: IF, вираз і BEGIN. Повертає рамку першої гілки.
    // Помилка в заголовку не скасовує рамку, інакше END гілки закрив би зовнішній блок.
    BodyFrame openIf()
    {
        const Node key = take();
        Node condition = key;
        try
        {
            condition = parseExpression();
        }
        catch (const Diagnostic& error)
        {
            addDiagnostic(error);
            skipHeader(K::Begin);
        }
        // Якщо далі немає тіла, рамка чекала б на чужий END.
        if (atEnd() || oneOf({K::Semicolon, K::End, K::Else}))
            fail("Очікується BEGIN");
        return {BodyKind::Then, {key, condition, require(K::Begin, "Очікується BEGIN")}, {}};
    }

    // Заголовок <цикл>: FOR, лічильник, дві межі та DO. Повертає рамку тіла циклу.
    // Тіло циклу завжди закінчується END, тому рамку створюємо і після помилки.
    BodyFrame openFor()
    {
        std::vector<Node> header{take()};
        try
        {
            header.push_back(expect(K::Identifier, "Після FOR очікується ідентифікатор"));
            header.push_back(require(K::Assign, "У заголовку FOR очікується '::='"));
            header.push_back(parseExpression());
            header.push_back(require(K::Comma, "Між межами FOR очікується ','"));
            header.push_back(parseExpression());
            header.push_back(require(K::Do, "Після межі FOR очікується DO"));
        }
        catch (const Diagnostic& error)
        {
            addDiagnostic(error);
            skipHeader(K::Do);
            if (is(K::Do))
                ++pos_;
        }
        return {BodyKind::For, std::move(header), {}};
    }

    // Повертає пріоритет поточної бінарної операції або порожнє значення.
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

    // Додає готовий операнд. Перед цим приєднує до нього унарні знаки.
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

    // Згортає відкладені операції, пріоритет яких не менший за вказаний.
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

    // <вираз>. Пріоритети визначає стек відкладених операцій,
    // а вкладення дужок зберігає стек рамок.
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

// Запускає синтаксичний аналіз таблиці лексем.
ParseResult parse(const AnalysisResult& lexer)
{
    return Parser(lexer).run();
}

// Записує підсумок синтаксичної фази.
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

// Записує дерево. Листок має текст лексеми, посилання на таблицю та координати.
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
        // Внутрішній вузол показує назву правила, листок показує лексему.
        if (!node.rule.empty())
        {
            out << '<' << node.rule << ">\n";
            for (auto child = node.children.rbegin(); child != node.children.rend(); ++child)
                pending.emplace_back(*child, depth + 1);
        }
        else
        {
            const Token& token = lexer.tokens[node.token];
            out << tokenText(lexer, token);
            if (token.tableIndex)
                out << " (" << token.attribute << ')';
            out << " [" << token.line << ':' << token.column << "]\n";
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
