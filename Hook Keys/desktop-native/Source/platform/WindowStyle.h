#pragma once

// Barra de título escura como a do app do Mac (Catalyst): preta e sem o nome do app no Mac;
// modo escuro do Windows 10/11 no Windows.

#include <vector>

namespace juce { class Component; }

namespace bk {

/// Chamar depois que a janela já está na tela (precisa da janela nativa).
void applyDarkTitleBar(juce::Component& window);
/// Cor da barra de título (0xRRGGBB): no Mac as telas cheias passam por baixo dela (a Playlist).
void setTitleBarColor(juce::Component& window, unsigned int rgb);
/// Mac: um desenho atrás da barra de título, por cima da cor (BGRA pré-multiplicado, em pixels da tela,
/// do tamanho da barra); vazio tira. No Windows a legenda é do sistema e fica só a cor.
void setTitleBarPicture(juce::Component& window, const std::vector<unsigned char>& bgra, int width, int height);


}  // namespace bk
