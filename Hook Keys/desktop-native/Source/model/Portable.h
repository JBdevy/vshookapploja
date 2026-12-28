#pragma once

// Padrões do catálogo ("modules1To6", formato do web) para os ajustes de um módulo no formato Codable do
// Swift (BronzeModuleSettings), e a troca de timbre que aplica esses padrões. Porta do
// BronzeModuleSettings.fromPortable, applying(to:) e selectingLibrarySound do app do Mac.

#include <juce_core/juce_core.h>

#include <string>
#include <vector>

namespace bk::portable {

/// BronzeModuleSettings.fromPortable(values, moduleIndex): começa do factory e lê os valores do catálogo.
juce::var settingsFromPortable(const juce::var& values, int moduleIndex, const juce::var& factorySettings);

/// BronzeModuleSettings.applying(to:): troca os ajustes e mantém a rota, a extensão e os volumes de ruído do módulo.
juce::var applying(const juce::var& settings, const juce::var& module);

/// BronzePortableBackup.portableModule: o módulo no formato do backup (o que o Android e o Windows web leem)
/// com o "appleModule" exato, sem o soundFontKey (o timbre vai em timbreId).
juce::var portableModule(const juce::var& module, int index, int synthBankRevision);

/// Os efeitos do módulo: chave Codable (compressor…), chave do web (lofi…) e os parâmetros do web, na ordem do Mac.
struct ProcessorKeys { std::string key, webKey; std::vector<std::string> parameters; };
std::vector<ProcessorKeys> processorKeys();

/// BronzeModuleGain: o fader 0...1 em dB (0 = -90) e de volta.
double gainDecibels(double fader);
double faderFromDecibels(double decibels);

}  // namespace bk::portable
