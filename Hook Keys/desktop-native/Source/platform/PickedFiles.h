#pragma once

// O arquivo que a pessoa escolheu para abrir ou salvar. No Mac e no Windows é um arquivo comum; no Android o
// sistema entrega um endereço (content://), que vira uma cópia temporária (abrir) ou recebe a cópia (salvar).

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

namespace bk {

/// Os arquivos escolhidos (vazio = cancelou ou não deu para ler). No Android chega depois de copiar, sem travar a tela.
void openPicked(const juce::FileChooser& chooser, std::function<void(juce::Array<juce::File>)> done);

enum class Saved { cancelled, yes, failed };
/// Leva `source` para onde a pessoa escolheu; `where` é o caminho para a mensagem de erro.
void savePicked(const juce::FileChooser& chooser, const juce::File& source, const juce::String& extension,
                std::function<void(Saved, juce::String where)> done);

}  // namespace bk
