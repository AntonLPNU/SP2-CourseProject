// Тема курсового проєкту: «Розробка системних програмних модулів
// та компонент систем програмування». Транслятор вхідної мови V07.
// Модуль: точка входу, командний рядок і послідовність фаз.
// Автор: Волос Антон Володимирович, група КІ-304.
// Дата створення: 01.12.2026. Остання зміна: 25.12.2026.

#define NOMINMAX
#include <Windows.h>

#include "codegen.h"
#include "lexer.h"
#include "parser.h"
#include "results_display.h"
#include "semantics.h"
#include "toolchain.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <array>
#include <cwchar>
#include <optional>

// Читає вибраний файл як UTF-8 текст без перетворення символів.
static std::string readInputFile(const std::filesystem::path& path)
{
    // Бінарний режим зберігає байти UTF-8 і переноси рядків.
    // Позиції символів у тексті оновлює лексичний аналізатор.
    std::ifstream file(path, std::ios::binary);
    if (!file)
        throw std::runtime_error("Не вдалося відкрити вхідний файл.");

    return std::string(std::istreambuf_iterator<char>(file),
                       std::istreambuf_iterator<char>());
}

namespace fs = std::filesystem;

// Шляхи до всіх файлів одного запуску.
struct OutputPaths
{
    fs::path token, diagnostic, tree, build, executable, namedExecutable, lock;
};

// Одна база визначає весь комплект результатів і повторний запуск за тим самим шляхом.
static OutputPaths makeOutputPaths(const fs::path& input, fs::path selected)
{
    const bool explicitName = !selected.empty();
    if (!explicitName)
        selected = input.parent_path() / input.stem();
    else if (_wcsicmp(selected.extension().c_str(), L".exe") == 0)
        selected.replace_extension();

    const fs::path absolute = fs::absolute(selected);
    const std::wstring name = absolute.filename().wstring();
    if (name.empty() || name.back() == L'.' || name.back() == L' ' ||
        name.find_first_of(L"<>:\"/\\|?*") != std::wstring::npos)
        throw std::runtime_error("Некоректне базове ім’я результату.");
    // Варіант із кодом помилки не кидає системного винятку для неіснуючої папки.
    std::error_code missing;
    const fs::path parent = fs::canonical(absolute.parent_path(), missing);
    if (missing || !fs::is_directory(parent))
        throw std::runtime_error("Виберіть наявну папку для результатів.");
    const fs::path build = parent / (name + L"_V07");
    const fs::path namedExecutable = build / (name + L".exe");
    return {parent / (name + L".token"), parent / (name + L"_errors.txt"),
            parent / (name + L"_tree.txt"), build,
            explicitName ? namedExecutable : build / L"program.exe", namedExecutable,
            parent / (name + L".v07.lock")};
}

// Файл-замок. Не дає двом запускам одночасно писати ті самі результати.
// Windows видаляє його після закриття дескриптора.
class OutputLock
{
public:
    // Створює замок або повідомляє, що результати зайняті.
    explicit OutputLock(const fs::path& path)
        : handle_(CreateFileW(path.c_str(), GENERIC_WRITE | DELETE, 0, nullptr, CREATE_NEW,
                              FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr))
    {
        if (handle_ == INVALID_HANDLE_VALUE)
            throw std::runtime_error("Результати відкриті іншим запуском або недоступні для запису.");
    }
    OutputLock(const OutputLock&) = delete;
    OutputLock& operator=(const OutputLock&) = delete;
    // Звільняє замок.
    ~OutputLock() { CloseHandle(handle_); }

private:
    HANDLE handle_;
};

// Видаляє результати попереднього запуску. Чужі файли та вхідний файл не чіпає.
static void clearPreviousResults(const fs::path& input, const OutputPaths& output)
{
    const std::array paths{output.token, output.diagnostic, output.tree};
    for (const auto& path : paths)
    {
        const auto attributes = GetFileAttributesW(path.c_str());
        if (attributes != INVALID_FILE_ATTRIBUTES &&
            ((attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) ||
             fs::equivalent(input, path)))
            throw std::runtime_error("Вихідний файл є папкою, посиланням або збігається з вхідним.");
    }

    if (fs::is_directory(output.build))
    {
        const auto canonicalInput = fs::canonical(input);
        for (auto parent = canonicalInput.parent_path(); parent != parent.root_path(); parent = parent.parent_path())
            if (fs::equivalent(parent, output.build))
                throw std::runtime_error("Вхідний файл міститься в папці проміжних результатів.");
    }
    clearBuildResults(output.build, output.namedExecutable);
    for (const auto& path : paths)
        fs::remove(path);
}

// Зберігає таблиці, діагностики й дерево. Нульовий вказівник означає пропущену фазу.
static void saveResults(const OutputPaths& output, const AnalysisResult& result,
                        const ParseResult* syntax, const SemanticResult* semantic)
{
    std::ofstream tokens(output.token, std::ios::binary);
    std::ofstream diagnostics(output.diagnostic, std::ios::binary);
    std::ofstream tree(output.tree, std::ios::binary);
    if (!tokens || !diagnostics || !tree)
        throw std::runtime_error("Не вдалося відкрити файли для запису результатів.");

    writeTables(tokens, result, semantic);
    writeDiagnostics(diagnostics, result);
    writeSyntaxDiagnostics(diagnostics, syntax);
    if (semantic)
    {
        if (semantic->diagnostics.empty())
            diagnostics << "Семантичних помилок не виявлено.\n";
        else
            writeSemanticDiagnostics(diagnostics, *semantic);
    }
    else
        diagnostics << "Семантичний аналіз пропущено.\n";
    if (syntax)
        writeParseTree(tree, result, *syntax);
    else
        writeSyntaxDiagnostics(tree, nullptr);
    tokens.close();
    diagnostics.close();
    tree.close();
    if (!tokens || !diagnostics || !tree)
        throw std::runtime_error("Не вдалося зберегти результати аналізу.");
}

// Показує довідку з командного рядка.
static void printUsage()
{
    std::cout << "Використання: V07Translator.exe [--short | --full] "
                 "[--input файл.v07] [--output ім'я] [--help]\n"
                 "  --short   Показати стани фаз і діагностики (типовий режим).\n"
                 "  --full    Додати таблиці, дерево і типи в консоль.\n"
                 "  --input   Шлях до вхідного .v07. Без нього програма запитує шлях.\n"
                 "  --output  Базовий шлях результатів. Суфікс .exe можна вказати.\n"
                 "  --help    Показати довідку.\n"
                 "Проміжні результати зберігаються в обох режимах.\n"
                 "Сумісні форми: --release, --debug і шлях без --input.\n";
}

// Розібрані параметри командного рядка.
struct CommandOptions
{
    fs::path input;
    fs::path output;
    std::optional<bool> full;
    bool help = false;
};

// Розбирає параметри. Помилкові або повторені параметри відхиляє.
static CommandOptions parseOptions(int argc, wchar_t* argv[])
{
    CommandOptions options;
    for (int i = 1; i < argc; ++i)
    {
        const std::wstring_view arg = argv[i];
        if (arg == L"--help")
            options.help = true;
        else if (arg == L"--full" || arg == L"--short" || arg == L"--debug" || arg == L"--release")
        {
            if (options.full.has_value())
                throw std::runtime_error("Вкажіть один режим виводу.");
            options.full = arg == L"--full" || arg == L"--debug";
        }
        else if (arg == L"--input" || arg == L"--output")
        {
            auto& path = arg == L"--input" ? options.input : options.output;
            if (!path.empty() || ++i == argc || !*argv[i] ||
                std::wstring_view(argv[i]).rfind(L"--", 0) == 0)
                throw std::runtime_error("Для --input і --output потрібен один шлях на опцію.");
            path = argv[i];
        }
        else if (arg.empty() || arg.front() == L'-' || !options.input.empty())
            throw std::runtime_error("Некоректні аргументи. Використайте --help.");
        else
            options.input = argv[i];
    }
    return options;
}

// Windows-консоль читаємо як Unicode, перенаправлений потік як UTF-8.
static fs::path promptPath(const char* message)
{
    std::cout << message << std::flush;
    std::wstring text;
    const auto handle = GetStdHandle(STD_INPUT_HANDLE);
    DWORD mode;
    if (GetConsoleMode(handle, &mode))
    {
        text.resize(32768);
        DWORD read = 0;
        if (!ReadConsoleW(handle, text.data(), static_cast<DWORD>(text.size()), &read, nullptr))
            return {};
        text.resize(read);
    }
    else
    {
        std::string line;
        if (!std::getline(std::cin, line))
            return {};
        text = fs::u8path(line).wstring();
    }
    while (!text.empty() && (text.back() == L'\r' || text.back() == L'\n'))
        text.pop_back();
    if (text.size() >= 2 && text.front() == L'"' && text.back() == L'"')
        text = text.substr(1, text.size() - 2);
    return text;
}

// Чи є шлях наявним файлом із розширенням .v07.
static bool isInputFile(const fs::path& file)
{
    std::error_code error;
    return _wcsicmp(file.extension().c_str(), L".v07") == 0 && fs::is_regular_file(file, error);
}

// Показує в консолі підсумок однієї фази.
static void printStatus(const char* phase, std::size_t errors)
{
    std::cout << phase;
    if (errors == 0)
        std::cout << ": успішно.\n";
    else
        std::cout << ": помилок " << errors << ".\n";
}

// Дописує підсумок генерації або збірки у файл діагностик.
static void recordBuild(const fs::path& diagnostic, const char* phase,
                        bool success, const std::string& detail = {})
{
    std::ofstream diagnostics(diagnostic, std::ios::binary | std::ios::app);
    diagnostics << phase << (success ? ": успішно." : ": помилка.");
    if (!detail.empty())
        diagnostics << " " << detail;
    diagnostics << '\n';
    diagnostics.close();
    if (!diagnostics)
        throw std::runtime_error("Не вдалося доповнити файл діагностик.");
}

// Виконує фази по черзі. Помилка фази зупиняє запуск із власним кодом завершення.
int wmain(int argc, wchar_t* argv[])
{
    // Вивід UTF-8 не залежить від системної мовної локалі Windows.
    SetConsoleOutputCP(CP_UTF8);

    try
    {
        auto options = parseOptions(argc, argv);
        if (options.help)
        {
            printUsage();
            return 0;
        }
        const bool interactive = options.input.empty();
        if (interactive)
        {
            for (;;)
            {
                options.input = promptPath("Вхідний .v07 (Enter скасовує запуск): ");
                if (options.input.empty())
                    return 0;
                if (isInputFile(options.input))
                    break;
                std::cout << "Вкажіть шлях до наявного файла .v07.\n";
            }
            if (options.output.empty())
                options.output = promptPath("Базове ім'я результатів (Enter лишає ім'я джерела): ");
        }
        else if (!isInputFile(options.input))
            throw std::runtime_error("Вкажіть шлях до наявного файла .v07.");

        const auto source = readInputFile(options.input);
        const auto paths = makeOutputPaths(options.input, options.output);
        const OutputLock lock(paths.lock);
        // Очищуємо старі результати й перед помилковим аналізом нового джерела.
        clearPreviousResults(options.input, paths);

        const bool verbose = options.full.value_or(false);
        // Фази обмінюються даними в пам’яті. Режим змінює лише вивід.
        const AnalysisResult result = analyze(source);
        printStatus("Лексичний аналіз", result.diagnostics.size());
        if (verbose)
            writeTables(std::cout, result);
        if (!result.diagnostics.empty())
        {
            writeDiagnostics(std::cout, result);
            saveResults(paths, result, nullptr, nullptr);
            return 2;
        }

        const ParseResult syntax = parse(result);
        printStatus("Синтаксичний аналіз", syntax.diagnostics.size());
        if (!syntax.diagnostics.empty())
        {
            writeSyntaxDiagnostics(std::cout, &syntax);
            saveResults(paths, result, &syntax, nullptr);
            return 3;
        }
        if (verbose)
        {
            std::cout << "\n=== ДЕРЕВО РОЗБОРУ ===\n";
            writeParseTree(std::cout, result, syntax);
        }

        const SemanticResult semantic = checkSemantics(result, syntax);
        printStatus("Семантичний аналіз", semantic.diagnostics.size());
        if (verbose)
            writeNameTable(std::cout, result, &semantic);
        if (!semantic.diagnostics.empty())
            writeSemanticDiagnostics(std::cout, semantic);
        saveResults(paths, result, &syntax, &semantic);
        if (!semantic.diagnostics.empty())
            return 4;

        const auto& output = paths.build;
        try
        {
            fs::create_directory(output);
            std::ofstream marker(output / L".v07-build", std::ios::binary);
            marker << "V07 build\n";
            marker.close();
            if (!marker)
                throw std::runtime_error("Не вдалося позначити папку результатів.");
            std::ofstream c(output / L"program.c", std::ios::binary);
            if (!c)
                throw std::runtime_error("Не вдалося відкрити program.c.");
            generateC(c, result, syntax, semantic);
            c.close();
            if (!c)
                throw std::runtime_error("Не вдалося зберегти program.c.");
        }
        catch (const std::exception& error)
        {
            printStatus("Генерація C", 1);
            std::cout << error.what() << '\n';
            recordBuild(paths.diagnostic, "Генерація C", false, error.what());
            return 5;
        }
        printStatus("Генерація C", 0);
        recordBuild(paths.diagnostic, "Генерація C", true);

        try
        {
            if (!compileGeneratedC(output))
                throw std::runtime_error("MSBuild не створив program.obj і program.exe. Див. build.log.");
            if (paths.executable != output / L"program.exe" &&
                _wcsicmp(paths.executable.filename().c_str(), L"program.exe") != 0)
                fs::rename(output / L"program.exe", paths.executable);
        }
        catch (const std::exception& error)
        {
            printStatus("Компіляція й компонування", 1);
            std::cout << error.what() << '\n';
            const auto log = output / L"build.log";
            if (verbose && fs::is_regular_file(log))
            {
                std::ifstream stream(log, std::ios::binary);
                if (stream.peek() != std::char_traits<char>::eof())
                    std::cout << stream.rdbuf();
            }
            recordBuild(paths.diagnostic, "Компіляція й компонування", false,
                        std::string(error.what()) + " Папка: " + output.u8string());
            return 6;
        }
        printStatus("Компіляція й компонування", 0);
        recordBuild(paths.diagnostic, "Компіляція й компонування", true, "Папка: " + output.filename().u8string());
        if (verbose)
            std::cout << "Виконуваний файл: " << paths.executable.u8string() << '\n';
        return 0;
    }
    catch (const fs::filesystem_error& error)
    {
        // Системний текст винятку має кодування Windows, тому показуємо шлях і код.
        std::cerr << "Помилка доступу до файла: " << error.path1().u8string()
                  << " (код " << error.code().value() << ")\n";
        return 1;
    }
    catch (const std::exception& error)
    {
        // Код 1 відповідає винятку під час роботи, зокрема
        // коли вибраний файл не вдалося відкрити.
        std::cerr << "Помилка: " << error.what() << '\n';
        return 1;
    }
}
