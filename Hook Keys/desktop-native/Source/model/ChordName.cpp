#include "model/ChordName.h"

#include <algorithm>
#include <optional>

namespace bk::chord {

namespace {

const char* const kNotes[12] = {"C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"};

struct Reading {
  int score;
  std::string suffix;
  std::set<int> tones;
};

Reading read(const std::set<int>& iv) {
  auto has = [&](int n) { return iv.count(n) > 0; };
  const bool major = has(4), minor = has(3) && !has(4), third = major || minor;
  const bool sus4 = !third && has(5), sus2 = !third && !has(5) && has(2);
  const bool perfect = has(7);
  const bool dim = minor && has(6) && !perfect, aug = major && has(8) && !perfect;
  const bool dim7 = dim && has(9) && !has(10);
  const bool flat7 = has(10), major7 = !flat7 && has(11);
  const bool six = !flat7 && !major7 && !dim7 && has(9);
  std::set<int> used{0};
  if (major) used.insert(4);
  if (minor) used.insert(3);
  if (sus4) used.insert(5);
  if (sus2) used.insert(2);
  if (perfect) used.insert(7);
  if (dim) used.insert(6);
  if (aug) used.insert(8);
  if (dim7 || six) used.insert(9);
  if (flat7) used.insert(10);
  if (major7) used.insert(11);
  const std::set<int> tones = used;
  std::vector<std::string> tensions;
  if (major && !perfect && !aug && has(6)) { tensions.push_back("b5"); used.insert(6); }
  if (has(1)) { tensions.push_back("b9"); used.insert(1); }
  if (has(2) && !sus2) { tensions.push_back("9"); used.insert(2); }
  if (major && has(3)) { tensions.push_back("#9"); used.insert(3); }
  if (has(5) && !sus4) { tensions.push_back("11"); used.insert(5); }
  if (has(6) && !used.count(6)) { tensions.push_back("#11"); used.insert(6); }
  if (has(8) && !aug) { tensions.push_back(perfect || minor ? "b13" : "#5"); used.insert(8); }
  if (has(9) && !used.count(9)) { tensions.push_back("13"); used.insert(9); }
  if (has(11) && !used.count(11)) { tensions.push_back("7M"); used.insert(11); }
  int score = (third ? 4 : (sus4 || sus2) ? 2 : 0) + ((perfect || dim || aug) ? 3 : 0) + ((flat7 || major7 || dim7) ? 1 : 0);
  int unused = 0;
  for (int value : iv) if (!used.count(value)) ++unused;
  score -= static_cast<int>(tensions.size()) + 3 * unused;
  const std::string seventh = flat7 ? "7" : major7 ? "7M" : "";
  std::string quality;
  if (dim7) quality = "dim7";
  else if (dim) quality = flat7 ? "m7(b5)" : major7 ? "dim(7M)" : "dim";
  else if (aug) quality = flat7 ? "7(#5)" : major7 ? "7M(#5)" : "aug";
  else if (minor) quality = "m" + std::string(six ? "6" : seventh);
  else if (major) quality = six ? "6" : seventh;
  else if (sus4 || sus2) quality = seventh + (sus4 ? "sus4" : "sus2");
  else if (perfect && tensions.empty() && !six && seventh.empty()) quality = "5";
  else quality = std::string(six ? "6" : seventh) + "(no3)";
  if (tensions.empty()) return {score, quality, tones};
  if (tensions.size() == 1 && tensions[0] == "9" && seventh.empty() && !six && !dim7)
    return {score, quality.empty() ? "add9" : quality + "(add9)", tones};
  std::string joined;
  for (std::size_t i = 0; i < tensions.size(); ++i) joined += (i ? "/" : "") + tensions[i];
  return {score, quality + "(" + joined + ")", tones};
}

}  // namespace

std::string name(const std::vector<int>& held) {
  if (held.empty()) return "";
  const int bass = *std::min_element(held.begin(), held.end());
  std::set<int> classes;
  for (int note : held) classes.insert(note % 12);
  const int bassClass = bass % 12;
  if (classes.size() == 1) return kNotes[bassClass];
  std::vector<int> roots(classes.begin(), classes.end());
  std::sort(roots.begin(), roots.end(), [&](int a, int b) { return (a == bassClass ? -1 : a) < (b == bassClass ? -1 : b); });
  std::optional<std::pair<int, std::string>> best;
  for (int root : roots) {
    std::set<int> intervals;
    for (int value : classes) intervals.insert((value - root + 12) % 12);
    const auto reading = read(intervals);
    const bool bassTone = reading.tones.count((bassClass - root + 12) % 12) > 0;
    const int score = reading.score + (root == bassClass ? 3 : bassTone ? 0 : -2);
    if (!best || score > best->first)
      best = std::make_pair(score, std::string(kNotes[root]) + reading.suffix + (root == bassClass ? "" : "/" + std::string(kNotes[bassClass])));
  }
  return best ? best->second : kNotes[bassClass];
}

}  // namespace bk::chord
