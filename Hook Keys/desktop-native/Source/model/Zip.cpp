#include "model/Zip.h"

#include <array>

namespace bk::zip {

namespace {

constexpr std::uint32_t kLocalSignature = 0x04034b50, kCentralSignature = 0x02014b50, kEndSignature = 0x06054b50;
constexpr std::uint32_t kZip64EndSignature = 0x06064b50, kZip64LocatorSignature = 0x07064b50;
constexpr std::uint64_t kMax32 = 0xffffffffull;
constexpr int kBufferSize = 1 << 20;

const std::array<std::uint32_t, 256>& crcTable() {
  static const auto table = [] {
    std::array<std::uint32_t, 256> values{};
    for (std::uint32_t n = 0; n < 256; ++n) {
      std::uint32_t c = n;
      for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xedb88320u ^ (c >> 1) : c >> 1;
      values[n] = c;
    }
    return values;
  }();
  return table;
}

std::uint16_t u16(const std::uint8_t* p) { return static_cast<std::uint16_t>(p[0] | (p[1] << 8)); }
std::uint32_t u32(const std::uint8_t* p) {
  return static_cast<std::uint32_t>(p[0]) | static_cast<std::uint32_t>(p[1]) << 8 | static_cast<std::uint32_t>(p[2]) << 16 |
         static_cast<std::uint32_t>(p[3]) << 24;
}
std::uint64_t u64(const std::uint8_t* p) { return static_cast<std::uint64_t>(u32(p)) | static_cast<std::uint64_t>(u32(p + 4)) << 32; }

bool readAt(juce::FileInputStream& input, std::uint64_t offset, void* buffer, int size) {
  return input.setPosition(static_cast<juce::int64>(offset)) && input.read(buffer, size) == size;
}

void put16(juce::MemoryOutputStream& out, std::uint32_t value) { out.writeShort(static_cast<short>(value & 0xffff)); }
void put32(juce::MemoryOutputStream& out, std::uint32_t value) { out.writeInt(static_cast<int>(value)); }
void put64(juce::MemoryOutputStream& out, std::uint64_t value) { out.writeInt64(static_cast<juce::int64>(value)); }

/// Hora e data no formato do DOS (a do ZIP).
std::pair<std::uint16_t, std::uint16_t> dosStamp() {
  const auto now = juce::Time::getCurrentTime();
  const auto time = static_cast<std::uint16_t>((now.getHours() << 11) | (now.getMinutes() << 5) | (now.getSeconds() / 2));
  const auto date = static_cast<std::uint16_t>(((std::max(1980, now.getYear()) - 1980) << 9) | ((now.getMonth() + 1) << 5) | now.getDayOfMonth());
  return {time, date};
}

}  // namespace

std::uint32_t crc32(std::uint32_t crc, const void* data, std::size_t size) {
  const auto& table = crcTable();
  crc = ~crc;
  const auto* bytes = static_cast<const std::uint8_t*>(data);
  for (std::size_t i = 0; i < size; ++i) crc = table[(crc ^ bytes[i]) & 0xff] ^ (crc >> 8);
  return ~crc;
}

// MARK: leitura

bool Reader::open(const juce::File& file) {
  entries_.clear();
  file_ = file;
  juce::FileInputStream input(file);
  if (!input.openedOk()) return false;
  const auto length = static_cast<std::uint64_t>(input.getTotalLength());
  if (length < 22) return false;
  // O fim do diretório central fica nos últimos 22 bytes + o comentário (até 64 KB).
  const auto tail = static_cast<int>(std::min<std::uint64_t>(length, 22 + 65535));
  juce::HeapBlock<std::uint8_t> buffer(static_cast<std::size_t>(tail));
  if (!readAt(input, length - static_cast<std::uint64_t>(tail), buffer.get(), tail)) return false;
  int end = -1;
  for (int i = tail - 22; i >= 0; --i)
    if (u32(buffer + i) == kEndSignature) { end = i; break; }
  if (end < 0) return false;
  const std::uint8_t* record = buffer + end;
  std::uint64_t count = u16(record + 10), directorySize = u32(record + 12), directoryOffset = u32(record + 16);
  if (count == 0xffff || directorySize == kMax32 || directoryOffset == kMax32) {
    // Zip64: o localizador fica logo antes do fim normal.
    const auto endOffset = length - static_cast<std::uint64_t>(tail) + static_cast<std::uint64_t>(end);
    if (endOffset < 20) return false;
    std::uint8_t locator[20];
    if (!readAt(input, endOffset - 20, locator, 20) || u32(locator) != kZip64LocatorSignature) return false;
    std::uint8_t zip64[56];
    if (!readAt(input, u64(locator + 8), zip64, 56) || u32(zip64) != kZip64EndSignature) return false;
    count = u64(zip64 + 32);
    directorySize = u64(zip64 + 40);
    directoryOffset = u64(zip64 + 48);
  }
  if (count > 100000 || directorySize > 64ull * 1024 * 1024 || directoryOffset + directorySize > length) return false;
  juce::HeapBlock<std::uint8_t> directory(static_cast<std::size_t>(directorySize) + 1);
  if (directorySize > 0 && !readAt(input, directoryOffset, directory.get(), static_cast<int>(directorySize))) return false;
  std::uint64_t position = 0;
  for (std::uint64_t index = 0; index < count; ++index) {
    if (position + 46 > directorySize) return false;
    const std::uint8_t* header = directory + position;
    if (u32(header) != kCentralSignature) return false;
    Entry entry;
    entry.method = u16(header + 10);
    entry.crc = u32(header + 16);
    entry.compressedSize = u32(header + 20);
    entry.size = u32(header + 24);
    const std::uint16_t nameLength = u16(header + 28), extraLength = u16(header + 30), commentLength = u16(header + 32);
    entry.localOffset = u32(header + 42);
    if (position + 46 + nameLength + extraLength + commentLength > directorySize) return false;
    entry.name = std::string(reinterpret_cast<const char*>(header + 46), nameLength);
    // Campo extra Zip64 (0x0001): só os valores que ficaram em 0xFFFFFFFF, nesta ordem.
    const std::uint8_t* extra = header + 46 + nameLength;
    for (int at = 0; at + 4 <= extraLength;) {
      const std::uint16_t id = u16(extra + at), size = u16(extra + at + 2);
      if (at + 4 + size > extraLength) break;
      if (id == 0x0001) {
        const std::uint8_t* value = extra + at + 4;
        int used = 0;
        auto next = [&](std::uint64_t& field) {
          if (field != kMax32 || used + 8 > size) return;
          field = u64(value + used);
          used += 8;
        };
        next(entry.size);
        next(entry.compressedSize);
        next(entry.localOffset);
      }
      at += 4 + size;
    }
    position += 46ull + nameLength + extraLength + commentLength;
    if (entry.name.empty() || entry.name.back() == '/') continue;  // pastas
    if (entry.method != 0 && entry.method != 8) return false;
    if (entries_.count(entry.name)) return false;  // nome repetido: arquivo suspeito
    entries_[entry.name] = entry;
  }
  return true;
}

const Entry* Reader::find(const std::string& name) const {
  const auto found = entries_.find(name);
  return found == entries_.end() ? nullptr : &found->second;
}

std::unique_ptr<juce::InputStream> Reader::openEntry(const Entry& entry) const {
  auto input = std::make_unique<juce::FileInputStream>(file_);
  if (!input->openedOk()) return nullptr;
  std::uint8_t header[30];
  if (!readAt(*input, entry.localOffset, header, 30) || u32(header) != kLocalSignature) return nullptr;
  const auto start = entry.localOffset + 30 + u16(header + 26) + u16(header + 28);
  auto region = std::make_unique<juce::SubregionStream>(input.release(), static_cast<juce::int64>(start),
                                                        static_cast<juce::int64>(entry.compressedSize), true);
  if (entry.method == 0) return region;
  return std::make_unique<juce::GZIPDecompressorInputStream>(region.release(), true, juce::GZIPDecompressorInputStream::deflateFormat,
                                                             static_cast<juce::int64>(entry.size));
}

std::optional<juce::MemoryBlock> Reader::read(const Entry& entry, std::uint64_t maximum) const {
  if (entry.size > maximum) return std::nullopt;
  auto stream = openEntry(entry);
  if (!stream) return std::nullopt;
  juce::MemoryBlock data;
  data.setSize(static_cast<std::size_t>(entry.size));
  if (entry.size > 0 && stream->read(data.getData(), static_cast<int>(entry.size)) != static_cast<int>(entry.size)) return std::nullopt;
  if (crc32(0, data.getData(), data.getSize()) != entry.crc) return std::nullopt;
  return data;
}

bool Reader::extract(const Entry& entry, const juce::File& target, const std::function<bool()>& keepGoing) const {
  auto stream = openEntry(entry);
  if (!stream) return false;
  target.deleteFile();
  std::uint32_t crc = 0;
  std::uint64_t written = 0;
  {
    juce::FileOutputStream output(target);
    if (!output.openedOk()) return false;
    juce::HeapBlock<char> buffer(kBufferSize);
    while (written < entry.size) {
      if (keepGoing && !keepGoing()) { output.flush(); target.deleteFile(); return false; }
      const int want = static_cast<int>(std::min<std::uint64_t>(kBufferSize, entry.size - written));
      const int got = stream->read(buffer.get(), want);
      if (got <= 0) break;
      crc = crc32(crc, buffer.get(), static_cast<std::size_t>(got));
      if (!output.write(buffer.get(), static_cast<std::size_t>(got))) { output.flush(); target.deleteFile(); return false; }
      written += static_cast<std::uint64_t>(got);
    }
    output.flush();
    if (output.getStatus().failed()) { target.deleteFile(); return false; }
  }
  if (written != entry.size || crc != entry.crc) { target.deleteFile(); return false; }
  return true;
}

// MARK: gravação

Writer::Writer(const juce::File& target) {
  target.deleteFile();
  output_ = std::make_unique<juce::FileOutputStream>(target);
  if (!output_->openedOk()) output_.reset();
}

Writer::~Writer() = default;

void Writer::writeLocalHeader(const std::string& name, int method, std::uint32_t crc, std::uint64_t compressedSize, std::uint64_t size) {
  const bool large = size >= kMax32 || compressedSize >= kMax32;
  const auto [time, date] = dosStamp();
  juce::MemoryOutputStream header;
  put32(header, kLocalSignature);
  put16(header, large ? 45 : 20);
  put16(header, 0x0800);  // nomes em UTF-8
  put16(header, static_cast<std::uint32_t>(method));
  put16(header, time);
  put16(header, date);
  put32(header, crc);
  put32(header, large ? static_cast<std::uint32_t>(kMax32) : static_cast<std::uint32_t>(compressedSize));
  put32(header, large ? static_cast<std::uint32_t>(kMax32) : static_cast<std::uint32_t>(size));
  put16(header, static_cast<std::uint32_t>(name.size()));
  put16(header, large ? 20 : 0);
  header.write(name.data(), name.size());
  if (large) {
    put16(header, 0x0001);
    put16(header, 16);
    put64(header, size);
    put64(header, compressedSize);
  }
  if (!output_->write(header.getData(), header.getDataSize())) failed_ = true;
}

bool Writer::add(const std::string& name, const juce::MemoryBlock& data) {
  if (!ok()) return false;
  juce::MemoryOutputStream compressed;
  {
    juce::GZIPCompressorOutputStream deflate(compressed, 6, juce::GZIPCompressorOutputStream::windowBitsRaw);
    deflate.write(data.getData(), data.getSize());
    deflate.flush();
  }
  const auto crc = crc32(0, data.getData(), data.getSize());
  const auto offset = static_cast<std::uint64_t>(output_->getPosition());
  writeLocalHeader(name, 8, crc, compressed.getDataSize(), data.getSize());
  if (!output_->write(compressed.getData(), compressed.getDataSize())) failed_ = true;
  written_.push_back({name, offset, compressed.getDataSize(), data.getSize(), crc, 8});
  return ok();
}

bool Writer::add(const std::string& name, const juce::File& source, const std::function<bool()>& keepGoing) {
  if (!ok()) return false;
  juce::FileInputStream input(source);
  if (!input.openedOk()) { failed_ = true; return false; }
  const auto size = static_cast<std::uint64_t>(input.getTotalLength());
  const auto offset = static_cast<std::uint64_t>(output_->getPosition());
  // O CRC só se sabe depois de ler: o cabeçalho sai com 0 e é corrigido no fim.
  writeLocalHeader(name, 0, 0, size, size);
  std::uint32_t crc = 0;
  std::uint64_t copied = 0;
  juce::HeapBlock<char> buffer(kBufferSize);
  while (copied < size && ok()) {
    if (keepGoing && !keepGoing()) { failed_ = true; return false; }
    const int got = input.read(buffer.get(), static_cast<int>(std::min<std::uint64_t>(kBufferSize, size - copied)));
    if (got <= 0) break;
    crc = crc32(crc, buffer.get(), static_cast<std::size_t>(got));
    if (!output_->write(buffer.get(), static_cast<std::size_t>(got))) failed_ = true;
    copied += static_cast<std::uint64_t>(got);
  }
  if (copied != size) failed_ = true;
  if (!ok()) return false;
  const auto end = output_->getPosition();
  juce::MemoryOutputStream value;
  put32(value, crc);
  if (!output_->setPosition(static_cast<juce::int64>(offset + 14)) || !output_->write(value.getData(), 4) || !output_->setPosition(end))
    failed_ = true;
  written_.push_back({name, offset, size, size, crc, 0});
  return ok();
}

bool Writer::finish() {
  if (!ok()) return false;
  const auto [time, date] = dosStamp();
  const auto directoryOffset = static_cast<std::uint64_t>(output_->getPosition());
  juce::MemoryOutputStream directory;
  for (const auto& file : written_) {
    juce::MemoryOutputStream extra;
    if (file.size >= kMax32) put64(extra, file.size);
    if (file.compressedSize >= kMax32) put64(extra, file.compressedSize);
    if (file.offset >= kMax32) put64(extra, file.offset);
    const bool large = extra.getDataSize() > 0;
    put32(directory, kCentralSignature);
    put16(directory, (3u << 8) | 45u);  // feito no Unix, versão 4.5
    put16(directory, large ? 45 : 20);
    put16(directory, 0x0800);
    put16(directory, static_cast<std::uint32_t>(file.method));
    put16(directory, time);
    put16(directory, date);
    put32(directory, file.crc);
    put32(directory, file.compressedSize >= kMax32 ? static_cast<std::uint32_t>(kMax32) : static_cast<std::uint32_t>(file.compressedSize));
    put32(directory, file.size >= kMax32 ? static_cast<std::uint32_t>(kMax32) : static_cast<std::uint32_t>(file.size));
    put16(directory, static_cast<std::uint32_t>(file.name.size()));
    put16(directory, large ? static_cast<std::uint32_t>(4 + extra.getDataSize()) : 0);
    put16(directory, 0);
    put16(directory, 0);
    put16(directory, 0);
    put32(directory, 0100644u << 16);  // -rw-r--r--
    put32(directory, file.offset >= kMax32 ? static_cast<std::uint32_t>(kMax32) : static_cast<std::uint32_t>(file.offset));
    directory.write(file.name.data(), file.name.size());
    if (large) {
      put16(directory, 0x0001);
      put16(directory, static_cast<std::uint32_t>(extra.getDataSize()));
      directory.write(extra.getData(), extra.getDataSize());
    }
  }
  const auto directorySize = static_cast<std::uint64_t>(directory.getDataSize());
  const auto count = static_cast<std::uint64_t>(written_.size());
  juce::MemoryOutputStream end;
  if (count >= 0xffff || directoryOffset >= kMax32 || directorySize >= kMax32) {
    const auto zip64Offset = directoryOffset + directorySize;
    put32(end, kZip64EndSignature);
    put64(end, 44);
    put16(end, (3u << 8) | 45u);
    put16(end, 45);
    put32(end, 0);
    put32(end, 0);
    put64(end, count);
    put64(end, count);
    put64(end, directorySize);
    put64(end, directoryOffset);
    put32(end, kZip64LocatorSignature);
    put32(end, 0);
    put64(end, zip64Offset);
    put32(end, 1);
  }
  put32(end, kEndSignature);
  put16(end, 0);
  put16(end, 0);
  put16(end, count >= 0xffff ? 0xffff : static_cast<std::uint32_t>(count));
  put16(end, count >= 0xffff ? 0xffff : static_cast<std::uint32_t>(count));
  put32(end, directorySize >= kMax32 ? static_cast<std::uint32_t>(kMax32) : static_cast<std::uint32_t>(directorySize));
  put32(end, directoryOffset >= kMax32 ? static_cast<std::uint32_t>(kMax32) : static_cast<std::uint32_t>(directoryOffset));
  put16(end, 0);
  if (!output_->write(directory.getData(), directory.getDataSize()) || !output_->write(end.getData(), end.getDataSize())) failed_ = true;
  output_->flush();
  if (output_->getStatus().failed()) failed_ = true;
  const bool success = ok();
  output_.reset();
  return success;
}

}  // namespace bk::zip
