// Курсовий проєкт з системного програмування. Транслятор V07.
// Волос Антон Володимирович, КІ-304. Версія від 01.12.2026.

#pragma once

#include "semantics.h"

void generateC(std::ostream& out, const AnalysisResult& input, const ParseResult& syntax,
               const SemanticResult& semantic);
