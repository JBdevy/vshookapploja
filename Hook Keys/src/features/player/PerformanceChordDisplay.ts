import { detect } from '@tonaljs/chord-detect';
import { formatMidiNote } from '../midi/MidiInputService';

const NOTE_NAMES = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'] as const;
// Menor pontuação = leitura mais comum. A detecção pode devolver várias
// grafias corretas para o mesmo pitch-class set; essa ordem evita resultados
// tecnicamente possíveis, mas pouco úteis no palco (Em#5 em vez de C/E).
const CHORD_TYPE_PRIORITY = new Map<string, number>([
  ['M', 0], ['m', 0], ['7', 0], ['maj7', 0], ['m7', 0],
  ['dim', 0], ['dim7', 0], ['m7b5', 0], ['aug', 0], ['+', 0],
  ['sus2', 0], ['sus4', 0], ['5', 0], ['6', 0], ['m6', 0],
  ['6add9', 0], ['6/9', 0], ['Madd9', 0], ['add9', 0], ['madd9', 0],
  ['9', 0], ['maj9', 0], ['m9', 0], ['11', 0], ['maj11', 0], ['m11', 0],
  ['13', 0], ['maj13', 0], ['m13', 0], ['7sus4', 0], ['9sus4', 0],
  ['m/maj7', 1], ['mMaj7', 1], ['7b5', 1], ['7#5', 1], ['7b9', 1],
  ['7#9', 1], ['7#11', 1], ['7b13', 1], ['alt7', 1],
]);

function chordParts(symbol: string): RegExpMatchArray | null {
  return symbol.match(/^([A-G](?:#|b)?)(.*?)(?:\/([A-G](?:#|b)?))?$/);
}

function displayChord(symbol: string): string {
  const parts = chordParts(symbol);
  if (!parts) return symbol;
  const [, root, type, bass] = parts;
  // Cifra internacional: tríade maior é somente “C”; qualidade menor/extensões
  // continuam explícitas (Cm, C7, Cmaj7), e inversões usam baixo após a barra.
  const suffix = type === 'M' ? '' : type === 'Madd9' ? 'add9' : type;
  return `${root}${suffix}${bass ? `/${bass}` : ''}`;
}

function preferredChord(candidates: readonly string[]): string | undefined {
  return candidates
    .map((candidate, index) => ({
      candidate,
      index,
      priority: CHORD_TYPE_PRIORITY.get(chordParts(candidate)?.[2] ?? '') ?? 50,
    }))
    .sort((left, right) => left.priority - right.priority || left.index - right.index)[0]?.candidate;
}

/** Recognize held MIDI notes, not audio; runs only in the UI, never in the audio callback. */
export function performanceNotesLabel(notes: readonly number[]): string {
  const sortedNotes = [...new Set(notes)]
    .filter(note => Number.isInteger(note) && note >= 0 && note <= 127)
    .sort((left, right) => left - right);
  if (sortedNotes.length === 0) return '—';
  if (sortedNotes.length === 1) return formatMidiNote(sortedNotes[0]!);

  // Preserve the lowest note first so detection can distinguish the bass from
  // the root, while octave doublings do not change the chord's pitch-class set.
  const pitchClasses = [...new Set(sortedNotes.map(note => note % 12))];
  if (pitchClasses.length >= 3) {
    const candidates = detect(pitchClasses.map(pitch => NOTE_NAMES[pitch]!), { assumePerfectFifth: true });
    // Prefer an ordinary triad inversion over a rarer enharmonic interpretation
    // (for example C/E, rather than Em#5, for E-G-C).
    const chord = preferredChord(candidates);
    if (chord) return displayChord(chord);
  }

  // Unrecognized/ambiguous clusters remain notes instead of inventing a chord.
  const visibleNotes = sortedNotes.slice(0, 6).map(formatMidiNote).join(' · ');
  return sortedNotes.length > 6 ? `${visibleNotes} +${sortedNotes.length - 6}` : visibleNotes;
}

const BRONZE_CHORD_NOTES = ['C', 'C#', 'D', 'Eb', 'E', 'F', 'F#', 'G', 'Ab', 'A', 'Bb', 'B'] as const;

/**
 * Mesma leitura de acorde do app nativo (BronzeChordName no Swift): testa cada
 * nota como fundamental, monta terça, quinta, sétima e tensões e fica com a de
 * maior pontuação; o baixo pesa a favor e vira "/baixo" se não for a fundamental.
 */
export function bronzeChordName(held: readonly number[]): string {
  if (!held.length) return '';
  const bass = Math.min(...held);
  const classes = new Set(held.map(note => note % 12));
  const bassClass = bass % 12;
  if (classes.size === 1) return BRONZE_CHORD_NOTES[bassClass]!;
  let best: { score: number; text: string } | null = null;
  const roots = [...classes].sort((a, b) => (a === bassClass ? -1 : a) - (b === bassClass ? -1 : b));
  for (const root of roots) {
    const reading = readBronzeChord(new Set([...classes].map(value => (value - root + 12) % 12)));
    const bassTone = reading.tones.has((bassClass - root + 12) % 12);
    const score = reading.score + (root === bassClass ? 3 : bassTone ? 0 : -2);
    if (!best || score > best.score) {
      best = { score, text: BRONZE_CHORD_NOTES[root]! + reading.suffix + (root === bassClass ? '' : `/${BRONZE_CHORD_NOTES[bassClass]}`) };
    }
  }
  return best?.text ?? BRONZE_CHORD_NOTES[bassClass]!;
}

function readBronzeChord(iv: Set<number>): { score: number; suffix: string; tones: Set<number> } {
  const has = (n: number) => iv.has(n);
  const major = has(4), minor = has(3) && !has(4), third = major || minor;
  const sus4 = !third && has(5), sus2 = !third && !has(5) && has(2);
  const perfect = has(7);
  const dim = minor && has(6) && !perfect, aug = major && has(8) && !perfect;
  const dim7 = dim && has(9) && !has(10);
  const flat7 = has(10), major7 = !flat7 && has(11);
  const six = !flat7 && !major7 && !dim7 && has(9);
  const used = new Set<number>([0]);
  if (major) used.add(4);
  if (minor) used.add(3);
  if (sus4) used.add(5);
  if (sus2) used.add(2);
  if (perfect) used.add(7);
  if (dim) used.add(6);
  if (aug) used.add(8);
  if (dim7 || six) used.add(9);
  if (flat7) used.add(10);
  if (major7) used.add(11);
  const tones = new Set(used);
  const tensions: string[] = [];
  if (major && !perfect && !aug && has(6)) { tensions.push('b5'); used.add(6); }
  if (has(1)) { tensions.push('b9'); used.add(1); }
  if (has(2) && !sus2) { tensions.push('9'); used.add(2); }
  if (major && has(3)) { tensions.push('#9'); used.add(3); }
  if (has(5) && !sus4) { tensions.push('11'); used.add(5); }
  if (has(6) && !used.has(6)) { tensions.push('#11'); used.add(6); }
  if (has(8) && !aug) { tensions.push(perfect || minor ? 'b13' : '#5'); used.add(8); }
  if (has(9) && !used.has(9)) { tensions.push('13'); used.add(9); }
  if (has(11) && !used.has(11)) { tensions.push('7M'); used.add(11); }
  let score = (third ? 4 : sus4 || sus2 ? 2 : 0) + (perfect || dim || aug ? 3 : 0) + (flat7 || major7 || dim7 ? 1 : 0);
  score -= tensions.length + 3 * [...iv].filter(value => !used.has(value)).length;
  const seventh = flat7 ? '7' : major7 ? '7M' : '';
  let quality: string;
  if (dim7) quality = 'dim7';
  else if (dim) quality = flat7 ? 'm7(b5)' : major7 ? 'dim(7M)' : 'dim';
  else if (aug) quality = flat7 ? '7(#5)' : major7 ? '7M(#5)' : 'aug';
  else if (minor) quality = 'm' + (six ? '6' : seventh);
  else if (major) quality = six ? '6' : seventh;
  else if (sus4 || sus2) quality = seventh + (sus4 ? 'sus4' : 'sus2');
  else if (perfect && !tensions.length && !six && !seventh) quality = '5';
  else quality = (six ? '6' : seventh) + '(no3)';
  if (!tensions.length) return { score, suffix: quality, tones };
  if (tensions.length === 1 && tensions[0] === '9' && !seventh && !six && !dim7) {
    return { score, suffix: quality ? `${quality}(add9)` : 'add9', tones };
  }
  return { score, suffix: `${quality}(${tensions.join('/')})`, tones };
}
