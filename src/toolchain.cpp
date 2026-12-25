// Тема курсового проєкту: «Розробка системних програмних модулів
// та компонент систем програмування». Транслятор вхідної мови V07.
// Модуль: виклик MSBuild і MSVC для згенерованої програми.
// Автор: Волос Антон Володимирович, група КІ-304.
// Дата створення: 01.12.2026. Остання зміна: 25.12.2026.

#define NOMINMAX
#include <Windows.h>

#include "toolchain.h"

#include <algorithm>
#include <array>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace
{
using Path = std::filesystem::path;

// Шаблон проєкту MSBuild для одного файла program.c.
constexpr std::string_view project = R"XML(<?xml version="1.0" encoding="utf-8"?>
<Project DefaultTargets="Build" xmlns="http://schemas.microsoft.com/developer/msbuild/2003">
  <ItemGroup Label="ProjectConfigurations">
    <ProjectConfiguration Include="Release|x64"><Configuration>Release</Configuration><Platform>x64</Platform></ProjectConfiguration>
  </ItemGroup>
  <PropertyGroup Label="Globals">
    <ProjectGuid>{1109FB9D-035D-4ECC-9B31-B0C3782E0773}</ProjectGuid>
    <WindowsTargetPlatformVersion>10.0</WindowsTargetPlatformVersion>
  </PropertyGroup>
  <Import Project="$(VCTargetsPath)\Microsoft.Cpp.Default.props" />
  <PropertyGroup Label="Configuration">
    <ConfigurationType>Application</ConfigurationType>
    <UseDebugLibraries>false</UseDebugLibraries>
  </PropertyGroup>
  <Import Project="$(VCTargetsPath)\Microsoft.Cpp.props" />
  <PropertyGroup>
    <OutDir>$(MSBuildProjectDirectory)\</OutDir>
    <IntDir>$(MSBuildProjectDirectory)\obj\</IntDir>
    <TargetName>program</TargetName>
  </PropertyGroup>
  <ItemDefinitionGroup>
    <ClCompile>
      <CompileAs>CompileAsC</CompileAs>
      <LanguageStandard_C>stdc11</LanguageStandard_C>
      <WarningLevel>Level3</WarningLevel>
      <AdditionalOptions>/utf-8 %(AdditionalOptions)</AdditionalOptions>
      <ObjectFileName>$(OutDir)program.obj</ObjectFileName>
    </ClCompile>
    <Link><SubSystem>Console</SubSystem></Link>
  </ItemDefinitionGroup>
  <ItemGroup><ClCompile Include="program.c" /></ItemGroup>
  <Import Project="$(VCTargetsPath)\Microsoft.Cpp.targets" />
</Project>
)XML";

// Власник дескриптора Windows. Закриває його під час виходу з області видимості.
struct Handle
{
    HANDLE value;
    explicit Handle(HANDLE handle) : value(handle) {}
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    ~Handle() { if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value); }
};

// Читає змінну середовища. Якщо її немає, повертає порожній рядок.
std::wstring environment(const wchar_t* name)
{
    const DWORD length = GetEnvironmentVariableW(name, nullptr, 0);
    if (!length)
        return {};
    std::wstring value(length, L'\0');
    const auto count = GetEnvironmentVariableW(name, value.data(), length);
    if (!count || count >= length)
        return {};
    value.resize(count);
    return value;
}

// Бере аргумент у лапки за правилами командного рядка Windows.
// Аргументи передаються CreateProcessW без командного інтерпретатора.
std::wstring quoted(const std::wstring& argument)
{
    std::wstring result = L"\"";
    std::size_t slashes = 0;
    for (wchar_t ch : argument)
    {
        if (ch == L'\\')
        {
            ++slashes;
            continue;
        }
        result.append(ch == L'"' ? slashes * 2 + 1 : slashes, L'\\');
        result += ch;
        slashes = 0;
    }
    result.append(slashes * 2, L'\\');
    return result + L'"';
}

// Запускає програму, записує її вивід у журнал і повертає код завершення.
DWORD run(const Path& exe, const std::vector<std::wstring>& args,
          const Path& directory, const Path& log)
{
    SECURITY_ATTRIBUTES inheritable{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    Handle output(CreateFileW(log.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &inheritable,
                              CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
    Handle input(CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inheritable,
                             OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (output.value == INVALID_HANDLE_VALUE || input.value == INVALID_HANDLE_VALUE)
        throw std::runtime_error("Не вдалося відкрити файли процесу збірки.");

    std::wstring command = quoted(exe.wstring());
    for (const auto& arg : args)
        command += L" " + quoted(arg);
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = input.value;
    startup.hStdOutput = output.value;
    startup.hStdError = output.value;
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
                        nullptr, directory.c_str(), &startup, &process))
        throw std::runtime_error("Не вдалося запустити інструмент збірки.");
    const Handle job(process.hProcess), thread(process.hThread);
    DWORD status = 1;
    if (WaitForSingleObject(job.value, INFINITE) != WAIT_OBJECT_0 || !GetExitCodeProcess(job.value, &status))
        throw std::runtime_error("Не вдалося отримати результат збірки.");
    return status;
}

// Знаходить MSBuild.exe: спочатку за V07_MSBUILD, потім через vswhere.
Path msbuild(const Path& directory)
{
    const auto overridePath = environment(L"V07_MSBUILD");
    if (!overridePath.empty())
    {
        const auto path = std::filesystem::absolute(overridePath);
        if (std::filesystem::is_regular_file(path))
            return path;
        throw std::runtime_error("V07_MSBUILD має вказувати на MSBuild.exe.");
    }

    const Path installer = Path(environment(L"ProgramFiles(x86)")) /
        L"Microsoft Visual Studio/Installer/vswhere.exe";
    if (installer.is_absolute() && std::filesystem::is_regular_file(installer))
    {
        const auto log = directory / L"vswhere.txt";
        if (run(installer, {L"-latest", L"-products", L"*", L"-requires",
                L"Microsoft.Component.MSBuild", L"Microsoft.VisualStudio.Component.VC.Tools.x86.x64",
                L"-find", L"MSBuild\\Current\\Bin\\MSBuild.exe", L"-utf8"}, directory, log) == 0)
        {
            std::ifstream file(log, std::ios::binary);
            std::string selected;
            std::getline(file, selected);
            if (!selected.empty() && selected.back() == '\r') selected.pop_back();
            if (selected.compare(0, 3, "\xef\xbb\xbf") == 0) selected.erase(0, 3);
            const auto exe = std::filesystem::u8path(selected);
            if (!exe.empty() && std::filesystem::is_regular_file(exe))
                return exe;
        }
    }
    throw std::runtime_error("Не знайдено MSBuild з компонентами C/C++. Установіть їх або задайте V07_MSBUILD.");
}

// Обирає найновіший установлений набір інструментів MSVC для x64.
std::wstring platformToolset(const Path& build)
{
    const auto targets = build.parent_path().parent_path().parent_path() / L"Microsoft/VC";
    std::wstring choice;
    if (std::filesystem::is_directory(targets))
        for (const auto& version : std::filesystem::directory_iterator(targets))
        {
            const auto toolsets = version.path() / L"Platforms/x64/PlatformToolsets";
            if (!std::filesystem::is_directory(toolsets))
                continue;
            for (const auto& item : std::filesystem::directory_iterator(toolsets))
            {
                const auto name = item.path().filename().wstring();
                const bool native = name.size() >= 4 && name.front() == L'v' &&
                    std::all_of(name.begin() + 1, name.end(), [](wchar_t ch) { return ch >= L'0' && ch <= L'9'; });
                if (native && name > choice && std::filesystem::is_regular_file(item.path() / L"Toolset.props"))
                    choice = name;
            }
        }
    if (choice.empty())
        throw std::runtime_error("У вибраній інсталяції Visual Studio немає набору MSVC для x64.");
    return choice;
}
}

// Видаляє попередні продукти збірки. Папку без позначки транслятора не чіпає.
void clearBuildResults(const std::filesystem::path& directory, const std::filesystem::path& namedExecutable)
{
    namespace fs = std::filesystem;
    const auto attributes = GetFileAttributesW(directory.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES &&
        (GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND))
        return;
    if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY) ||
        (attributes & FILE_ATTRIBUTE_REPARSE_POINT))
        throw std::runtime_error("Папка збірки має бути звичайною папкою V07.");

    const auto marker = directory / L".v07-build";
    const auto legacy = directory / L"program.vcxproj";
    auto ownedFile = [](const fs::path& path, std::string_view expected) {
        const auto status = fs::symlink_status(path);
        if (!fs::is_regular_file(status))
            return false;
        std::ifstream file(path, std::ios::binary);
        std::string content(expected.size(), '\0');
        file.read(content.data(), static_cast<std::streamsize>(content.size()));
        return content == expected && file.peek() == std::char_traits<char>::eof();
    };
    if (!ownedFile(marker, "V07 build\n") && !ownedFile(legacy, project) && !fs::is_empty(directory))
        throw std::runtime_error("Наявна папка збірки не належить транслятору V07. Виберіть інше вихідне ім’я.");

    // Забираємо лише продукти V07. Сторонні файли поряд лишаються доступними.
    const auto objects = directory / L"obj";
    const auto isReparse = [](const fs::path& path) {
        const auto status = GetFileAttributesW(path.c_str());
        return status != INVALID_FILE_ATTRIBUTES && (status & FILE_ATTRIBUTE_REPARSE_POINT);
    };
    const std::array generated{marker, legacy, directory / L"program.c", directory / L"program.obj",
        directory / L"program.exe", directory / L"program.ilk", directory / L"program.pdb",
        directory / L"build.log", directory / L"vswhere.txt", namedExecutable};
    for (const auto& path : generated)
        if (isReparse(path) || (fs::exists(path) && !fs::is_regular_file(path)))
            throw std::runtime_error("На місці продукту збірки знайдено папку або посилання.");
    if (isReparse(objects) || (fs::exists(objects) && !fs::is_directory(objects)))
        throw std::runtime_error("Папка проміжних об’єктів є посиланням.");
    if (fs::is_directory(objects))
    {
        for (const auto& entry : fs::recursive_directory_iterator(objects))
            if (isReparse(entry.path()))
                throw std::runtime_error("Серед проміжних об’єктів знайдено посилання.");
        fs::remove_all(objects);
    }
    for (const auto& path : generated)
        if (path != marker)
            fs::remove(path);
}

// Створює проєкт, запускає MSBuild і перевіряє наявність результатів.
bool compileGeneratedC(const std::filesystem::path& directory)
{
    const auto projectFile = directory / L"program.vcxproj";
    std::ofstream file(projectFile, std::ios::binary);
    file << project;
    file.close();
    if (!file)
        throw std::runtime_error("Не вдалося зберегти проєкт збірки C.");
    const auto exe = msbuild(directory);
    const auto result = run(exe, {L"program.vcxproj", L"/nologo", L"/v:minimal", L"/t:Build",
                                 L"/p:Configuration=Release", L"/p:Platform=x64",
                                 L"/p:PlatformToolset=" + platformToolset(exe), L"/nr:false"},
                            directory, directory / L"build.log");
    return result == 0 && std::filesystem::is_regular_file(directory / L"program.obj") &&
           std::filesystem::is_regular_file(directory / L"program.exe");
}
