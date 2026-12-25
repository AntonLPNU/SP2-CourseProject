// Тема курсового проєкту: «Розробка системних програмних модулів
// та компонент систем програмування». Транслятор вхідної мови V07.
// Модуль: інтерфейс збірки згенерованої програми.
// Автор: Волос Антон Володимирович, група КІ-304.
// Дата створення: 01.12.2026. Остання зміна: 25.12.2026.

#pragma once

#include <filesystem>

// Видаляє попередні файли збірки, якщо папку створив транслятор.
void clearBuildResults(const std::filesystem::path& directory, const std::filesystem::path& namedExecutable);
// Збирає program.c. Повертає true, якщо створено program.obj і program.exe.
bool compileGeneratedC(const std::filesystem::path& directory);
