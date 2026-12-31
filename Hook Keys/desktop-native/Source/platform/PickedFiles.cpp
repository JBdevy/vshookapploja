#include "platform/PickedFiles.h"

namespace bk {

#if JUCE_ANDROID
namespace {

juce::File copiesFolder() {
  static const juce::File folder = [] {
    const auto place = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("bronze-picked");
    place.deleteRecursively();  // cópias da última vez que o app abriu
    return place;
  }();
  return folder;
}

juce::File copyHere(const juce::URL& url) {
  if (url.isLocalFile()) return url.getLocalFile();
  const auto document = juce::AndroidDocument::fromDocument(url);
  if (!document) return {};
  auto name = juce::File::createLegalFileName(document.getInfo().getName());
  if (name.isEmpty()) name = "arquivo";
  const auto file = copiesFolder().getChildFile(juce::Uuid().toString()).getChildFile(name);
  if (!file.getParentDirectory().createDirectory()) return {};
  const auto in = document.createInputStream();
  bool ok = false;
  if (in != nullptr) {
    juce::FileOutputStream out(file);
    if (out.openedOk()) {
      out.writeFromInputStream(*in, -1);
      out.flush();
      ok = !out.getStatus().failed() && (document.getInfo().getSizeInBytes() <= 0 || out.getPosition() == document.getInfo().getSizeInBytes());
    }
  }
  if (!ok) file.getParentDirectory().deleteRecursively();
  return ok ? file : juce::File();
}

bool copyThere(const juce::File& source, const juce::URL& url) {
  if (url.isLocalFile()) return source.copyFileTo(url.getLocalFile());
  juce::FileInputStream in(source);
  const auto document = juce::AndroidDocument::fromDocument(url);
  const auto out = document ? document.createOutputStream() : nullptr;
  if (!in.openedOk() || out == nullptr) return false;
  const auto written = out->writeFromInputStream(in, -1);
  out->flush();
  return written == source.getSize();
}

}  // namespace

void openPicked(const juce::FileChooser& chooser, std::function<void(juce::Array<juce::File>)> done) {
  const auto urls = chooser.getURLResults();
  copiesFolder();
  juce::Thread::launch([urls, done = std::move(done)] {
    juce::Array<juce::File> files;
    for (const auto& url : urls)
      if (const auto file = copyHere(url); file != juce::File()) files.add(file);
    juce::MessageManager::callAsync([files, done] { done(files); });
  });
}

void savePicked(const juce::FileChooser& chooser, const juce::File& source, const juce::String&, std::function<void(Saved, juce::String)> done) {
  const auto urls = chooser.getURLResults();
  juce::Thread::launch([urls, source, done = std::move(done)] {
    const auto result = urls.isEmpty() ? Saved::cancelled : copyThere(source, urls.getReference(0)) ? Saved::yes : Saved::failed;
    juce::MessageManager::callAsync([result, source, done] { done(result, source.getFileName()); });
  });
}
#else
void openPicked(const juce::FileChooser& chooser, std::function<void(juce::Array<juce::File>)> done) { done(chooser.getResults()); }

void savePicked(const juce::FileChooser& chooser, const juce::File& source, const juce::String& extension,
                std::function<void(Saved, juce::String)> done) {
  auto target = chooser.getResult();
  juce::MessageManager::callAsync([target, source, extension, done = std::move(done)]() mutable {
    if (target == juce::File()) { done(Saved::cancelled, {}); return; }
    if (!target.hasFileExtension(extension)) target = target.withFileExtension(extension);
    target.deleteFile();
    done(source.moveFileTo(target) || source.copyFileTo(target) ? Saved::yes : Saved::failed, target.getFullPathName());
  });
}
#endif

}  // namespace bk
