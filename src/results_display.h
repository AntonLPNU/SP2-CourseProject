// Курсовий проєкт з системного програмування. Транслятор V07.
// Волос Антон Володимирович, КІ-304. Версія від 01.12.2026.

#pragma once

#include "lexer.h"

#include <iosfwd>

// Записує таблиці у довільний текстовий потік, зокрема у файл .token.
void writeTables(std::ostream& output, const AnalysisResult& result);

// Записує координати й причини помилок або повідомлення про їх відсутність.
void writeDiagnostics(std::ostream& output, const AnalysisResult& result);

// Показує таблиці та діагностику в консолі.
void displayResults(const AnalysisResult& result);
