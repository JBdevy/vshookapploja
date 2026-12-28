#pragma once

// ZIP do backup e do Export preset/banco, compatível com o ZIPFoundation do Mac: entradas guardadas (sem
// compressão) ou deflate, e Zip64 quando um arquivo ou o ZIP passa de 4 GB. O ZipFile do JUCE não lê nem
// grava Zip64, por isso este leitor/gravador próprio.

#include <juce_core/juce_core.h>

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>

namespace bk::zip {

struct Entry {
  std::string name;
  std::uint64_t localOffset = 0, compressedSize = 0, size = 0;
  std::uint32_t crc = 0;
  int method = 0;  // 0 guardado, 8 deflate
};

class Reader {
public:
  /// Lê o diretório central. false: não é um ZIP que dê para ler.
  bool open(const juce::File& file);
  const std::map<std::string, Entry>& entries() const { return entries_; }
  const Entry* find(const std::string& name) const;
  /// O conteúdo inteiro de uma entrada pequena (manifest.json), conferindo o CRC.
  std::optional<juce::MemoryBlock> read(const Entry& entry, std::uint64_t maximum) const;
  /// Extrai para um arquivo, conferindo tamanho e CRC. `keepGoing` volta false para cancelar.
  bool extract(const Entry& entry, const juce::File& target, const std::function<bool()>& keepGoing = {}) const;

private:
  std::unique_ptr<juce::InputStream> openEntry(const Entry& entry) const;
  juce::File file_;
  std::map<std::string, Entry> entries_;
};

class Writer {
public:
  explicit Writer(const juce::File& target);
  ~Writer();
  bool ok() const { return output_ != nullptr && failed_ == false; }
  /// Dados na memória (o manifest), com deflate.
  bool add(const std::string& name, const juce::MemoryBlock& data);
  /// Um arquivo do disco, guardado sem compressão (como o addEntry(fileURL:) do Mac).
  bool add(const std::string& name, const juce::File& source, const std::function<bool()>& keepGoing = {});
  /// Grava o diretório central. Sem isto o arquivo fica incompleto.
  bool finish();

private:
  struct Written { std::string name; std::uint64_t offset, compressedSize, size; std::uint32_t crc; int method; };
  void writeLocalHeader(const std::string& name, int method, std::uint32_t crc, std::uint64_t compressedSize, std::uint64_t size);
  std::unique_ptr<juce::FileOutputStream> output_;
  std::vector<Written> written_;
  bool failed_ = false;
};

std::uint32_t crc32(std::uint32_t crc, const void* data, std::size_t size);

}  // namespace bk::zip
