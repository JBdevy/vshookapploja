#pragma once

// Nome do acorde a partir das notas presas (BronzeChordName do Swift, mesma pontuação).

#include <set>
#include <string>
#include <vector>

namespace bk::chord {

std::string name(const std::vector<int>& held);

}  // namespace bk::chord
