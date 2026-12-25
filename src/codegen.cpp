// Тема курсового проєкту: «Розробка системних програмних модулів
// та компонент систем програмування». Транслятор вхідної мови V07.
// Модуль: генератор коду мовою C за деревом розбору.
// Автор: Волос Антон Володимирович, група КІ-304.
// Дата створення: 01.12.2026. Остання зміна: 25.12.2026.

#include "codegen.h"

#include <functional>
#include <iomanip>
#include <locale>
#include <ostream>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace
{
using Index = std::size_t;
using T = ValueType;
using K = Kind;

// Незмінна частина кожної згенерованої програми: заголовки та допоміжні функції.
constexpr std::string_view runtime = R"C(// Код C, згенерований транслятором V07. Волос А. В., 2026.
#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#endif

// Повідомляє про помилку з номером рядка програми V07 і завершує роботу.
static void v07_error(unsigned long long line, const char *message)
{
    fprintf(stderr, "Помилка виконання V07, рядок %llu: %s\n", line, message);
    exit(EXIT_FAILURE);
}

// Перевіряє, що цілий результат вміщується в INT32.
static int32_t v07_int(int64_t value, unsigned long long line)
{
    if (value < INT32_MIN || value > INT32_MAX)
        v07_error(line, "переповнення INT32");
    return (int32_t)value;
}

// Перевіряє, що дійсний результат є скінченним числом R32.
static float v07_real(float value, unsigned long long line)
{
    if (!isfinite(value))
        v07_error(line, "результат поза діапазоном R32");
    return value;
}

// Ділення з перевіркою дільника. Результат завжди має тип R32.
static float v07_div(float a, float b, unsigned long long line)
{
    if (b == 0.0f)
        v07_error(line, "ділення на нуль");
    return v07_real(a / b, line);
}

// Остача від ділення. Знак результату збігається зі знаком діленого.
static int32_t v07_mod(int32_t a, int32_t b, unsigned long long line)
{
    if (b == 0)
        v07_error(line, "остача від ділення на нуль");
    return (int32_t)((int64_t)a % b);
}

// Друкує R32 найменшою кількістю цифр, з якої відновлюється те саме значення.
static void v07_print_real(float value)
{
    char text[32];
    int digits;
    for (digits = 6; digits <= 9; ++digits)
    {
        snprintf(text, sizeof text, "%.*g", digits, (double)value);
        if (strtof(text, NULL) == value)
            break;
    }
    fputs(text, stdout);
}

// Читає одне значення до пробільного символу або кінця вводу.
static void v07_read(char token[128], unsigned long long line)
{
    int ch;
    size_t size = 0;
    do { ch = getchar(); } while (ch != EOF && isspace((unsigned char)ch));
    if (ch == EOF)
        v07_error(line, "недостатньо вхідних значень");
    while (ch != EOF && !isspace((unsigned char)ch))
    {
        if (size == 127 || ch == 0)
            v07_error(line, "некоректне або надто довге вхідне значення");
        token[size++] = (char)ch;
        ch = getchar();
    }
    token[size] = '\0';
}

// Читає значення INT32.
static int32_t v07_read_int(unsigned long long line)
{
    char token[128], *end;
    intmax_t value;
    v07_read(token, line);
    errno = 0;
    value = strtoimax(token, &end, 10);
    if (end == token || *end || errno || value < INT32_MIN || value > INT32_MAX)
        v07_error(line, "очікується значення INT32");
    return (int32_t)value;
}

// Читає скінченне значення R32.
static float v07_read_real(unsigned long long line)
{
    char token[128], *end;
    float value;
    v07_read(token, line);
    errno = 0;
    value = strtof(token, &end);
    if (end == token || *end || errno || !isfinite(value))
        v07_error(line, "очікується значення R32");
    return value;
}

// Читає TRUE або FALSE.
static bool v07_read_bool(unsigned long long line)
{
    char token[128];
    v07_read(token, line);
    if (strcmp(token, "TRUE") == 0) return true;
    if (strcmp(token, "FALSE") == 0) return false;
    v07_error(line, "очікується TRUE або FALSE");
    return false;
}

// Тіло програми V07.
int main(void)
{
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif
)C";

// Повертає тип C для типу V07.
const char* cType(T type)
{
    switch (type)
    {
    case T::Int32: return "int32_t";
    case T::R32: return "float";
    case T::Bool: return "bool";
    default: throw std::logic_error("Невідомий тип для генерації C-коду.");
    }
}

// Записує дійсну константу C. Дев’ять значущих цифр точно зберігають float.
std::string realConstant(float number)
{
    std::ostringstream text;
    text.imbue(std::locale::classic());
    text << std::scientific << std::setprecision(8) << number << 'f';
    return text.str();
}

// Записує текст як рядкову константу C. Друковані символи ASCII лишає без змін.
// Решту байтів, лапки, зворотну риску та знак питання записує трьома
// вісімковими цифрами, тому вони не змінюють синтаксис C.
std::string cString(std::string_view value)
{
    std::string result = "\"";
    for (unsigned char c : value)
    {
        if (c >= 0x20 && c < 0x7F && c != '"' && c != '\\' && c != '?')
        {
            result += static_cast<char>(c);
            continue;
        }
        result += '\\';
        result += static_cast<char>('0' + (c >> 6));
        result += static_cast<char>('0' + ((c >> 3) & 7));
        result += static_cast<char>('0' + (c & 7));
    }
    return result + '"';
}

// Готовий операнд: тип V07 і вираз C, який дає його значення.
struct Value { T type; std::string text; };

// Перетворює дерево на лінійну послідовність команд C з мітками.
class Generator
{
public:
    // Приймає результати трьох попередніх фаз.
    Generator(std::ostream& out, const AnalysisResult& input, const ParseResult& syntax, const SemanticResult& semantic)
        : out_(out), input_(input), syntax_(syntax), semantic_(semantic) {}

    // Записує всю програму: оголошення змінних, тіло та завершення.
    void run()
    {
        out_ << runtime;
        for (Index id = 0; id < input_.identifiers.size(); ++id)
        {
            if (const auto declaration = semantic_.declarations[id])
            {
                const auto kind = input_.tokens[*declaration].kind;
                const auto type = kind == K::Int32 ? T::Int32 : kind == K::R32 ? T::R32 : T::Bool;
                line(std::string(cType(type)) + " v_" + input_.identifiers[id].code + " = 0; // " +
                     input_.identifiers[id].value);
            }
        }
        emitStatement(syntax_.nodes[*syntax_.root].children.back(), 0);
        while (!statements_.empty())
        {
            auto next = std::move(statements_.back());
            statements_.pop_back();
            next();
        }
        line("return 0;");
        out_ << "}\n";
    }

private:
    std::ostream& out_;
    const AnalysisResult& input_;
    const ParseResult& syntax_;
    const SemanticResult& semantic_;
    // Відкладені дії. Остання додана дія виконується першою.
    std::vector<std::function<void()>> statements_;
    Index nextName_ = 0;   // Номер наступної тимчасової змінної.
    Index nextLabel_ = 1;  // Номер наступної мітки. Нуль означає «поза циклом».

    // Записує один рядок C з відступом.
    void line(const std::string& text) { out_ << "    " << text << '\n'; }
    // Складає ім’я мітки.
    static std::string label(Index n) { return "v07_label_" + std::to_string(n); }
    // Ставить мітку в поточному місці програми.
    void mark(Index n) { out_ << label(n) << ": ;\n"; }
    // Повертає лексему листка дерева.
    const Token& token(Index n) const { return input_.tokens[syntax_.nodes[n].token]; }
    // Складає ім’я змінної C, наприклад v_ID2. Воно не збігається зі словами мови C.
    std::string variable(const Token& t) const
    {
        return "v_" + input_.identifiers[t.tableIndex.value()].code;
    }
    // Повертає номер рядка V07 для повідомлень під час виконання.
    static std::string lineNo(const Token& t) { return std::to_string(t.line); }

    // Зберігає вираз у новій тимчасовій змінній.
    Value temp(T type, const std::string& expression)
    {
        std::string name = "v07_tmp_" + std::to_string(nextName_++);
        line(std::string(cType(type)) + " " + name + " = " + expression + ";");
        return {type, std::move(name)};
    }

    // Чи потребує операція короткого замикання.
    static bool logical(K kind) { return kind == K::LogicalAnd || kind == K::LogicalOr; }

    // Створює команду для бінарної операції над готовими операндами.
    Value binary(const Token& op, const Value& left, const Value& right)
    {
        std::string sign = op.lexeme;
        if (op.kind == K::LessEqual) sign = "<=";
        if (op.kind == K::GreaterEqual) sign = ">=";
        if (op.kind == K::Divide)
            return temp(T::R32, "v07_div((float)" + left.text + ", (float)" + right.text + ", " + lineNo(op) + ")");
        if (op.kind == K::Modulo)
            return temp(T::Int32, "v07_mod(" + left.text + ", " + right.text + ", " + lineNo(op) + ")");
        if (op.kind == K::Equal || op.kind == K::NotEqual || op.kind == K::LessEqual || op.kind == K::GreaterEqual)
            return temp(T::Bool, left.text + " " + sign + " " + right.text);
        if (left.type == T::R32 || right.type == T::R32)
            return temp(T::R32, "v07_real(" + left.text + " " + sign + " " + right.text + ", " + lineNo(op) + ")");
        return temp(T::Int32, "v07_int((int64_t)" + left.text + " " + sign + " " + right.text + ", " + lineNo(op) + ")");
    }

    // Застосовує унарні знаки від найближчого до операнда.
    Value unary(const std::vector<Index>& children, Value value)
    {
        for (Index i = children.size() - 1; i != 0;)
        {
            const auto& op = token(children[--i]);
            if (value.type == T::IntMinMagnitude)
                value = {T::Int32, "INT32_MIN"};
            else if (op.kind == K::LogicalNot)
                value = temp(T::Bool, "!" + value.text);
            else if (op.kind == K::Subtract)
                value = value.type == T::Int32
                    ? temp(T::Int32, "v07_int(-(int64_t)" + value.text + ", " + lineNo(op) + ")")
                    : temp(T::R32, "-" + value.text);
        }
        return value;
    }

    // Перетворює ім’я або константу на операнд C.
    Value leaf(Index n) const
    {
        const auto type = semantic_.types[n];
        const auto& t = token(n);
        switch (t.kind)
        {
        case K::Identifier: return {type, variable(t)};
        case K::True: return {T::Bool, "true"};
        case K::False: return {T::Bool, "false"};
        case K::IntegerLiteral:
            if (type == T::IntMinMagnitude)
                return {type, {}};
            return {type, "INT32_C(" + std::to_string(std::get<std::int32_t>(t.numericValue)) + ")"};
        case K::RealLiteral: return {type, realConstant(std::get<float>(t.numericValue))};
        default: throw std::logic_error("Очікується операнд для генерації.");
        }
    }

    // Генерує обчислення виразу та повертає його значення.
    // Дерево обходить за стеком завдань, проміжні значення тримає в другому стеку.
    Value expression(Index root)
    {
        enum class Action { Visit, Unary, Binary, LogicalStart, LogicalEnd };
        struct Task { Action action; Index node; Index target = 0; };
        std::vector<Task> work{{Action::Visit, root}};
        std::vector<Value> values;
        while (!work.empty())
        {
            const Task task = work.back();
            work.pop_back();
            const Index n = task.node;
            const auto& node = syntax_.nodes[n];
            const auto& c = node.children;
            switch (task.action)
            {
            case Action::Visit:
                if (node.rule.empty())
                    values.push_back(leaf(n));
                else if (node.role == SyntaxRole::Group)
                    work.push_back({Action::Visit, c[1]});
                else if (node.role == SyntaxRole::Unary)
                {
                    work.push_back({Action::Unary, n});
                    work.push_back({Action::Visit, c.back()});
                }
                else
                {
                    for (Index i = c.size() - 1; i > 0; i -= 2)
                    {
                        const Index op = c[i - 1];
                        const bool shortCircuit = logical(token(op).kind);
                        const Index target = shortCircuit ? nextLabel_++ : 0;
                        work.push_back({shortCircuit ? Action::LogicalEnd : Action::Binary, op, target});
                        work.push_back({Action::Visit, c[i]});
                        if (shortCircuit)
                            work.push_back({Action::LogicalStart, op, target});
                    }
                    work.push_back({Action::Visit, c[0]});
                }
                break;
            case Action::Unary:
                values.back() = unary(c, std::move(values.back()));
                break;
            case Action::LogicalStart:
                // Ліве значення стає результатом, якщо перехід обходить правий операнд.
                values.back() = temp(T::Bool, values.back().text);
                line(std::string("if (") + (token(n).kind == K::LogicalAnd ? "!" : "") +
                    values.back().text + ") goto " + label(task.target) + ";");
                break;
            case Action::Binary: case Action::LogicalEnd:
            {
                const Value right = std::move(values.back());
                values.pop_back();
                if (task.action == Action::Binary)
                    values.back() = binary(token(n), values.back(), right);
                else
                {
                    line(values.back().text + " = " + right.text + ";");
                    mark(task.target);
                }
                break;
            }
            }
        }
        return std::move(values.back());
    }

    // OUTPUTLN: друкує елементи через пробіл і завершує рядок.
    void emitOutput(const std::vector<Index>& children)
    {
        // Об’єкти виводяться по черзі, між ними записується пробіл.
        for (Index i = 1; i < children.size(); i += 2)
        {
            if (i > 1)
                line("putchar(' ');");
            const Index node = children[i];
            if (syntax_.nodes[node].rule.empty() && token(node).kind == K::StringLiteral)
            {
                // Індекс токена веде до дескриптора, який визначає повний текст у пулі.
                const auto text = input_.literalText(token(node).tableIndex.value());
                // Кілька викликів fwrite оминають межу довжини C-літерала.
                constexpr Index chunkSize = 512;
                for (Index offset = 0; offset < text.size(); offset += chunkSize)
                {
                    const auto chunk = text.substr(offset, chunkSize);
                    line("fwrite(" + cString(chunk) + ", 1, " + std::to_string(chunk.size()) + ", stdout);");
                }
            }
            else
            {
                const auto v = expression(node);
                if (v.type == T::Int32) line("printf(\"%\" PRId32, " + v.text + ");");
                if (v.type == T::R32) line("v07_print_real(" + v.text + ");");
                if (v.type == T::Bool) line("fputs(" + v.text + " ? \"TRUE\" : \"FALSE\", stdout);");
            }
        }
        line("putchar('\\n');");
    }

    // INPUTLN: для кожного імені викликає читання відповідного типу.
    void emitInput(const std::vector<Index>& children)
    {
        for (Index id : syntax_.nodes[children[1]].children)
        {
            if (token(id).kind != K::Identifier)
                continue;
            const auto type = semantic_.types[id];
            const char* read = type == T::Int32 ? "v07_read_int" : type == T::R32 ? "v07_read_real" : "v07_read_bool";
            line(variable(token(id)) + " = " + read + "(" + lineNo(token(children[0])) + ");");
        }
    }

    // IF: умовний перехід на другу гілку або на кінець конструкції.
    void emitIf(const std::vector<Index>& children, Index exitLoop)
    {
        const auto condition = expression(children[1]);
        const Index otherwise = nextLabel_++;
        line("if (!" + condition.text + ") goto " + label(otherwise) + ";");
        if (children.size() == 5)
        {
            const Index after = nextLabel_++;
            statements_.push_back([this, after] { mark(after); });
            emitStatement(children[4], exitLoop);
            statements_.push_back([this, otherwise, after] {
                line("goto " + label(after) + ";");
                mark(otherwise);
            });
        }
        else
            statements_.push_back([this, otherwise] { mark(otherwise); });
        emitStatement(children[2], exitLoop);
    }

    // FOR: мітка початку, перевірка межі, тіло, збільшення лічильника.
    void emitFor(const std::vector<Index>& children)
    {
        // Початок і кінець обчислюються одноразово. Прихований лічильник
        // забезпечує крок 1 незалежно від присвоєнь змінній FOR у тілі.
        const auto first = temp(T::Int32, expression(children[3]).text);
        const auto last = temp(T::Int32, expression(children[5]).text);
        const auto counter = "v07_index_" + std::to_string(nextName_++);
        const Index top = nextLabel_++, after = nextLabel_++;
        line("int64_t " + counter + " = " + first.text + ";");
        mark(top);
        line("if (" + counter + " >= " + last.text + ") goto " + label(after) + ";");
        line(variable(token(children[1])) + " = (int32_t)" + counter + ";");
        statements_.push_back([this, counter, top, after] {
            line("++" + counter + ";");
            line("goto " + label(top) + ";");
            mark(after);
        });
        emitStatement(children[7], after);
    }

    // Планує генерацію оператора. exitLoop є міткою виходу з найближчого циклу.
    void emitStatement(Index node, Index exitLoop)
    {
        // Майбутні дії зберігаються у векторі. Глибина конструкцій V07
        // не збільшує глибину викликів C++ і блоків у згенерованому C.
        statements_.push_back([this, node, exitLoop] {
            const auto& item = syntax_.nodes[node];
            const auto& c = item.children;
            // Коментар пов’язує команди C з рядком програми V07.
            if (item.role != SyntaxRole::Other)
                line("// Рядок V07: " + lineNo(token(c[0])));
            switch (item.role)
            {
            case SyntaxRole::Assignment:
                line(variable(token(c[0])) + " = " + expression(c[2]).text + ";");
                break;
            case SyntaxRole::Input: emitInput(c); break;
            case SyntaxRole::Output: emitOutput(c); break;
            case SyntaxRole::If: emitIf(c, exitLoop); break;
            case SyntaxRole::For: emitFor(c); break;
            case SyntaxRole::Break: line("goto " + label(exitLoop) + ";"); break;
            case SyntaxRole::Empty: line(";"); break;
            default:
                for (auto it = c.rbegin(); it != c.rend(); ++it)
                    if (!syntax_.nodes[*it].rule.empty())
                        emitStatement(*it, exitLoop);
                break;
            }
        });
    }
};
}

// Запускає генерацію коду.
void generateC(std::ostream& out, const AnalysisResult& input, const ParseResult& syntax,
               const SemanticResult& semantic)
{
    Generator(out, input, syntax, semantic).run();
}
