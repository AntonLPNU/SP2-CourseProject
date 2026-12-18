// Курсовий проєкт з системного програмування. Транслятор V07.
// Волос Антон Володимирович, КІ-304. Версія від 01.12.2026.

#pragma once

#include <filesystem>

void clearBuildResults(const std::filesystem::path& directory, const std::filesystem::path& namedExecutable);
bool compileGeneratedC(const std::filesystem::path& directory);
