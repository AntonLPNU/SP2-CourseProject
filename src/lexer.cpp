// Курсовий проєкт з системного програмування. Транслятор V07.
// Волос Антон Володимирович, КІ-304. Версія від 01.12.2026.

#include "lexer.h"
#include "utf8.h"

#include <algorithm>
#include <charconv>
#include <functional>
#include <unordered_map>
#include <utility>

// Повертає українську назву лексичного класу для таблиці результатів.
std::string kindName(Kind kind)
{
    switch (kind)
    {
    case Kind::MainProgram: case Kind::Define: case Kind::Begin: case Kind::End:
    case Kind::InputLn: case Kind::OutputLn: case Kind::If: case Kind::Else:
    case Kind::For: case Kind::Do: case Kind::Break: return "Ключове слово";
    case Kind::Int32: case Kind::R32: case Kind::Bool: return "Ключове слово типу";
    case Kind::True: case Kind::False: return "Логічна константа";
    case Kind::Identifier: return "Ідентифікатор";
    case Kind::IntegerLiteral: return "Ціла константа";
    case Kind::RealLiteral: return "Дійсна константа";
    case Kind::StringLiteral: return "Рядковий літерал";
    case Kind::Assign: return "Оператор присвоєння";
    case Kind::Add: case Kind::Subtract: case Kind::Multiply:
    case Kind::Divide: case Kind::Modulo: return "Арифметичний оператор";
    case Kind::Equal: case Kind::NotEqual: case Kind::LessEqual:
    case Kind::GreaterEqual: return "Оператор порівняння";
    case Kind::LogicalNot: case Kind::LogicalAnd:
    case Kind::LogicalOr: return "Логічний оператор";
    case Kind::Semicolon: case Kind::Comma:
    case Kind::LeftParen: case Kind::RightParen: return "Розділювач";
    default: return "Невідома лексема";
    }
}

// Клас зберігає текст, позицію читання та результати одного запуску.
// Окремі методи scan* реалізують гілки скінченного автомата.
class Lexer
{
public:
    // Готує сканер до читання тексту з необов’язковим BOM.
    explicit Lexer(const std::string& source) : source_(source)
    {
        // Пропускаємо позначку UTF-8 на початку файла, якщо вона є.
        if (source_.size() >= 3 &&
            static_cast<unsigned char>(source_[0]) == 0xEF &&
            static_cast<unsigned char>(source_[1]) == 0xBB &&
            static_cast<unsigned char>(source_[2]) == 0xBF)
            pos_ = 3;
    }

    // Кожна гілка споживає щонайменше один байт до кінця файла.
    void scan()
    {
        // Переглядаємо файл зліва направо та обираємо перевірку за першим символом.
        while (pos_ < source_.size())
        {
            // Ця розвилка відповідає стану Start. Кожна гілка
            // споживає символи, після чого цикл знову обирає стан.
            const char ch = peek();
            if (!decodeUtf8(source_, pos_).bytes) scanInvalidByte();
            else if (isWhitespace(ch)) skipWhitespace();
            else if (ch == '$') scanIdentifier();
            else if (isDigit(ch)) scanNumber();
            else if (isAsciiLetter(ch)) scanWord();
            else if (ch == '"') scanString();
            else if (ch == '#') scanComment();
            else scanSymbol();
        }
    }

    // Повертаємо знайдені таблиці та помилки.
    AnalysisResult result()
    {
        return {std::move(tokens_), std::move(identifiers_), std::move(literals_),
                std::move(literalPool_), std::move(diagnostics_), line_, column_};
    }

private:
    std::string source_;
    // pos_ є індексом байта, а рядки і стовпці нумеруються від 1.
    std::size_t pos_ = 0, line_ = 1, column_ = 1;
    std::vector<Token> tokens_;
    std::vector<NamedValue> identifiers_;
    std::unordered_map<std::string, std::size_t> identifierIndex_;
    std::vector<LiteralDescriptor> literals_;
    std::string literalPool_;
    // Хеш-індекс зберігає номери дескрипторів, тому ріст буфера його не змінює.
    std::unordered_multimap<std::size_t, std::size_t> literalIndex_;
    std::vector<Diagnostic> diagnostics_;

    // Дивимося вперед без зміни позиції. За межами тексту
    // повертаємо нульовий символ, щоб завершити читання лексеми.
    char peek(std::size_t offset = 0) const
    {
        const std::size_t at = pos_ + offset;
        return at < source_.size() ? source_[at] : '\0';
    }
    // Перевіряє десяткову цифру без залежності від локалі.
    static bool isDigit(char c) { return c >= '0' && c <= '9'; }
    // Розпізнає допустиму першу літеру після $.
    static bool isLower(char c) { return c >= 'a' && c <= 'z'; }
    // Ключові слова використовують лише латинські літери ASCII.
    static bool isAsciiLetter(char c)
    {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
    }
    // Перевіряє пробіли, табуляцію та обидва символи переносу.
    static bool isWhitespace(char c)
    {
        return c == ' ' || c == '\t' || c == '\r' || c == '\n';
    }
    // Визначає межу кандидата, включно з хибними суфіксами.
    static bool isWordByte(char c) { return isAsciiLetter(c) || isDigit(c) || c == '_'; }

    // CRLF у Windows і LF у Unix збільшують номер рядка один раз.
    // Після переходу на новий рядок стовпець починається з 1.
    void advance()
    {
        if (pos_ >= source_.size()) return;
        if (peek() == '\r')
        {
            pos_ += (peek(1) == '\n') ? 2 : 1;
            ++line_; column_ = 1;
        }
        else if (peek() == '\n') { ++pos_; ++line_; column_ = 1; }
        else { pos_ += std::max<std::size_t>(1, decodeUtf8(source_, pos_).bytes); ++column_; }
    }
    // Пропускає пробільні символи з оновленням координат.
    void skipWhitespace()
    {
        while (pos_ < source_.size() && isWhitespace(peek())) advance();
    }
    // Додає розпізнану лексему до спільної таблиці.
    void addToken(Kind kind, const std::string& lexeme, std::size_t line,
                  std::size_t column, const std::string& attribute = "",
                  NumericValue numericValue = {}, std::optional<std::size_t> tableIndex = std::nullopt)
    {
        tokens_.push_back({line, column, kind, lexeme, attribute, numericValue, tableIndex});
    }
    // Невідомий фрагмент також записуємо у таблицю та додаємо пояснення помилки.
    void addUnknown(const std::string& lexeme, std::size_t line, std::size_t column,
                    const std::string& message)
    {
        diagnostics_.push_back({line, column, lexeme, message});
        addToken(Kind::Unknown, lexeme, line, column, message);
    }

    // Споживає пошкоджений байт, щоб сканування могло тривати.
    void scanInvalidByte()
    {
        // Споживаємо тільки пошкоджений байт, щоб не проковтнути роздільник.
        addUnknown(source_.substr(pos_, 1), line_, column_, "Некоректний байт UTF-8.");
        advance();
    }

    // Запам’ятовуємо початкові координати, щоб вказати їх
    // у таблиці лексем або в повідомленні про помилку.
    void scanIdentifier()
    {
        const std::size_t start = pos_, startLine = line_, startColumn = column_;
        advance(); // За таблицею варіанта перший символ ідентифікатора - '$'.
        bool valid = isLower(peek());
        if (valid)
        {
            advance();
            while (isLower(peek()) || isDigit(peek())) advance();
        }
        // Забираємо й неправильний суфікс, щоб видати одну
        // діагностику для всього імені, наприклад для $aB.
        // Перший роздільник або знак операції лишається для scan().
        while (isWordByte(peek()) || peek() == '$') { valid = false; advance(); }

        const std::string raw = source_.substr(start, pos_ - start);
        if (raw.size() > 4) valid = false; // Low4 рахуємо разом із початковим '$'.
        if (!valid)
        {
            addUnknown(raw, startLine, startColumn,
                "Ідентифікатор має починатися з '$', далі містити малу латинську літеру "
                "та мати не більше 4 символів разом із '$'.");
            return;
        }

        // Хеш-індекс знаходить повне ім’я, а вектор зберігає порядок появи.
        const auto [entry, inserted] = identifierIndex_.try_emplace(raw, identifiers_.size());
        if (inserted)
        {
            const auto code = "ID" + std::to_string(entry->second + 1);
            identifiers_.push_back({code, raw, startLine, 1, std::nullopt, std::nullopt});
        }
        else
            ++identifiers_[entry->second].occurrences;
        const std::string& code = identifiers_[entry->second].code;
        // Повторне ім’я отримує той самий IDn. Номер запису дає доступ до повного імені.
        addToken(Kind::Identifier, "@" + code, startLine, startColumn, code, {}, entry->second);
    }

    // Спершу читаємо слово цілком. Наприклад, BEGIN2
    // утворює одну помилкову лексему замість BEGIN і числа 2.
    void scanWord()
    {
        const std::size_t start = pos_, startLine = line_, startColumn = column_;
        while (isWordByte(peek())) advance();
        const std::string raw = source_.substr(start, pos_ - start);

        // Перелік ключових слів задано простою таблицею для послідовного пошуку.
        struct Keyword { const char* word; Kind kind; };
        static const Keyword keywords[] = {
            {"MAINPROGRAM", Kind::MainProgram}, {"DEFINE", Kind::Define},
            {"BEGIN", Kind::Begin}, {"END", Kind::End},
            {"INPUTLN", Kind::InputLn}, {"OUTPUTLN", Kind::OutputLn},
            {"IF", Kind::If}, {"ELSE", Kind::Else}, {"FOR", Kind::For},
            {"DO", Kind::Do}, {"BREAK", Kind::Break}, {"INT32", Kind::Int32},
            {"R32", Kind::R32}, {"BOOL", Kind::Bool}, {"TRUE", Kind::True},
            {"FALSE", Kind::False}, {"LE", Kind::LessEqual}, {"GE", Kind::GreaterEqual}
        };

        for (const Keyword& keyword : keywords)
        {
            if (raw == keyword.word)
            {
                addToken(keyword.kind, raw, startLine, startColumn);
                return;
            }
        }

        addUnknown(raw, startLine, startColumn,
            "Невідоме слово: ключові слова записуються великими літерами, "
            "ідентифікатор має починатися з '$'.");
    }

    // Початкові цифри утворюють цілу частину. Крапка
    // переводить автомат у гілку дійсного числа.
    // Знаки + і - обробляються окремо як оператори.
    void scanNumber()
    {
        const std::size_t start = pos_, startLine = line_, startColumn = column_;
        while (isDigit(peek())) advance();
        bool real = false, valid = true;
        if (peek() == '.')
        {
            real = true;
            advance();
            if (!isDigit(peek())) valid = false;
            while (isDigit(peek())) advance();
        }
        // E/e може з'явитися після цілої або дробової мантиси.
        // Знак відразу за E/e належить показнику степеня.
        if (peek() == 'e' || peek() == 'E')
        {
            real = true;
            advance();
            if (peek() == '+' || peek() == '-') advance();
            if (!isDigit(peek())) valid = false;
            while (isDigit(peek())) advance();
        }
        // Крапка поза числом не є роздільником V07. Друга крапка
        // або буквений суфікс роблять кандидата помилковим цілком.
        // На справжній межі, наприклад ';' або ')', зупиняємося,
        // щоб наступна ітерація scan() розпізнала цей символ.
        while (isWordByte(peek()) || peek() == '$' || peek() == '.')
        {
            valid = false;
            advance();
        }
        const std::string raw = source_.substr(start, pos_ - start);
        if (!valid)
        {
            addUnknown(raw, startLine, startColumn,
                "Некоректне число: дозволено одну десяткову крапку, після крапки та в експоненті потрібні цифри, суфікс недопустимий.");
            return;
        }
        const Kind kind = real ? Kind::RealLiteral : Kind::IntegerLiteral;
        // Зберігаємо точний десятковий запис і, якщо можливо,
        // машинне значення. Переповнення перевірить наступна фаза
        // з урахуванням унарного знака та контексту виразу.
        NumericValue numericValue;
        const char* const end = raw.data() + raw.size();
        if (real)
        {
            float value = 0;
            const auto converted = std::from_chars(raw.data(), end, value);
            if (converted.ec == std::errc{} && converted.ptr == end) numericValue = value;
        }
        else
        {
            std::int32_t value = 0;
            const auto converted = std::from_chars(raw.data(), end, value);
            if (converted.ec == std::errc{} && converted.ptr == end) numericValue = value;
        }
        addToken(kind, raw, startLine, startColumn, raw, numericValue);
    }

    // Повтор використовує наявний дескриптор. За збігу хешу звіряємо всі байти.
    std::size_t internLiteral(const std::string& value)
    {
        const auto hash = std::hash<std::string_view>{}(value);
        const auto [first, last] = literalIndex_.equal_range(hash);
        for (auto candidate = first; candidate != last; ++candidate)
        {
            const auto& literal = literals_[candidate->second];
            if (std::string_view(literalPool_).substr(literal.offset, literal.byteLength) == value)
                return candidate->second;
        }

        // Зміщення від початку буфера зберігається при його переміщенні в пам’яті.
        const auto index = literals_.size();
        literals_.push_back({literalPool_.size(), value.size()});
        literalPool_.append(value);
        literalIndex_.emplace(hash, index);
        return index;
    }

    // Декодує екранування, перевіряє межу й додає посилання на літерал.
    void scanString()
    {
        const std::size_t start = pos_, startLine = line_, startColumn = column_;
        advance(); // Відкривальна лапка.
        // Значення для таблиці літералів містить текст без зовнішніх лапок.
        std::string value;
        bool closed = false, valid = true, invalidUtf8 = false;
        while (pos_ < source_.size())
        {
            if (peek() == '"') { advance(); closed = true; break; }
            if (peek() == '\n' || peek() == '\r') { valid = false; break; }
            if (peek() == '\\')
            {
                advance();
                if (pos_ >= source_.size()) { valid = false; break; }
                const char escaped = peek();
                if (!decodeUtf8(source_, pos_).bytes)
                    invalidUtf8 = true;
                // Зворотна риска перед CR або LF не продовжує рядок.
                // Лишаємо перехід рядка для наступної ітерації scan().
                if (escaped == '\r' || escaped == '\n') { valid = false; break; }
                // У пам’яті потрібен символ, який отримає програма.
                // Вивід таблиць екранує його назад, щоб не розривати рядок.
                switch (escaped)
                {
                case '"': case '\\': value.push_back(escaped); break;
                case 'n': value.push_back('\n'); break;
                case 't': value.push_back('\t'); break;
                default: valid = false; break;
                }
                advance();
                continue;
            }
            const std::size_t old = pos_;
            if (!decodeUtf8(source_, pos_).bytes)
                invalidUtf8 = true;
            advance(); // UTF-8 символи зберігаються без транслітерації.
            value.append(source_, old, pos_ - old);
        }
        if (!closed || !valid || invalidUtf8)
        {
            addUnknown(source_.substr(start, pos_ - start), startLine, startColumn,
                invalidUtf8 ? "Некоректна послідовність UTF-8 у рядковому літералі."
                : !closed ? "Рядковий літерал не закрито подвійною лапкою."
                        : "Недопустимий символ або escape-послідовність у рядку.");
            return;
        }

        const auto index = internLiteral(value);
        const auto code = "LIT" + std::to_string(index + 1);
        addToken(Kind::StringLiteral, "@" + code, startLine, startColumn, code, {}, index);
    }

    // Коментар починається з ## і пропускається до кінця рядка.
    void scanComment()
    {
        const std::size_t start = pos_, startLine = line_, startColumn = column_;
        if (peek(1) != '#')
        {
            advance();
            addUnknown(source_.substr(start, pos_ - start), startLine, startColumn,
                       "Один '#' не є коментарем; початок коментаря - '##'.");
            return;
        }
        // Пропускаємо обидва решіткові знаки й решту рядка.
        // Символ переносу обробить skipWhitespace у наступній ітерації.
        advance(); advance();
        while (pos_ < source_.size() && peek() != '\n' && peek() != '\r')
        {
            if (decodeUtf8(source_, pos_).bytes)
                advance();
            else
                scanInvalidByte();
        }
    }

    // Перевіряє довші знаки перед однобайтовими.
    void scanSymbol()
    {
        const std::size_t start = pos_, startLine = line_, startColumn = column_;

        // Довші оператори перевіряємо раніше за одиночні символи.
        if (scanMultiSymbol("::=", 3, Kind::Assign, startLine, startColumn)) return;
        if (scanMultiSymbol("==", 2, Kind::Equal, startLine, startColumn)) return;
        if (scanMultiSymbol("!=", 2, Kind::NotEqual, startLine, startColumn)) return;
        if (scanMultiSymbol("!!", 2, Kind::LogicalNot, startLine, startColumn)) return;
        if (scanMultiSymbol("&&", 2, Kind::LogicalAnd, startLine, startColumn)) return;
        if (scanMultiSymbol("||", 2, Kind::LogicalOr, startLine, startColumn)) return;

        // Тут лишаються односимвольні оператори та розділювачі.
        // Невідомий символ також споживається, тож читання триває.
        Kind kind = Kind::Unknown;
        switch (peek())
        {
        case '+': kind = Kind::Add; break;
        case '-': kind = Kind::Subtract; break;
        case '*': kind = Kind::Multiply; break;
        case '/': kind = Kind::Divide; break;
        case '%': kind = Kind::Modulo; break;
        case ';': kind = Kind::Semicolon; break;
        case ',': kind = Kind::Comma; break;
        case '(': kind = Kind::LeftParen; break;
        case ')': kind = Kind::RightParen; break;
        default: break;
        }
        advance();
        const std::string raw = source_.substr(start, pos_ - start);
        if (raw == "&" || raw == "|")
            addUnknown(raw, startLine, startColumn,
                       "Оператор має складатися з двох однакових знаків: && або ||.");
        else if (kind == Kind::Unknown)
            addUnknown(raw, startLine, startColumn, "Невідомий символ або неповний оператор.");
        else
            addToken(kind, raw, startLine, startColumn);
    }

    // Перевіряє оператор із кількох символів і пересуває позицію після нього.
    bool scanMultiSymbol(const char* symbol, std::size_t length, Kind kind,
                         std::size_t line, std::size_t column)
    {
        // Невдала перевірка залишає позицію на місці,
        // щоб можна було перевірити наступний оператор.
        if (source_.compare(pos_, length, symbol) != 0)
            return false;

        std::string lexeme;
        for (std::size_t i = 0; i < length; ++i)
        {
            lexeme.push_back(peek());
            advance();
        }
        addToken(kind, lexeme, line, column);
        return true;
    }
};

// Запускає перегляд усього тексту та повертає зібрані результати.
AnalysisResult analyze(const std::string& source)
{
    Lexer lexer(source);
    lexer.scan();
    return lexer.result();
}
