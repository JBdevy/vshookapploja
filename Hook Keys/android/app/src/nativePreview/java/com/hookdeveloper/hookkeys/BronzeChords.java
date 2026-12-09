package com.hookdeveloper.hookkeys;

import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Set;
import java.util.TreeSet;

/**
 * BronzeChordName: advanced chord reading of the notes held on MIDI 1. Every held note is tried
 * as the root; third, fifth, seventh and tensions (b9, 9, #9, 11, #11, b13, 13) are read and the
 * best scoring reading wins. The bass scores for itself and becomes "/bass" when it is not the root.
 */
final class BronzeChords {
    private BronzeChords() {}

    private static final String[] NOTES = {"C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"};

    private static final class Reading {
        int score;
        String suffix;
        Set<Integer> tones;
    }

    static String name(Iterable<Integer> held) {
        int bass = Integer.MAX_VALUE;
        Set<Integer> classes = new TreeSet<>();
        for (int note : held) { bass = Math.min(bass, note); classes.add(note % 12); }
        if (classes.isEmpty()) return "";
        int bassClass = bass % 12;
        if (classes.size() == 1) return NOTES[bassClass];
        List<Integer> roots = new ArrayList<>();
        roots.add(bassClass);
        for (int value : classes) if (value != bassClass) roots.add(value);
        Integer bestScore = null;
        String best = NOTES[bassClass];
        for (int root : roots) {
            Set<Integer> intervals = new HashSet<>();
            for (int value : classes) intervals.add((value - root + 12) % 12);
            Reading reading = read(intervals);
            // Bass on the root scores for it; a bass on a tension (C/D read as Cadd9/D) against it.
            boolean bassTone = reading.tones.contains((bassClass - root + 12) % 12);
            int score = reading.score + (root == bassClass ? 3 : bassTone ? 0 : -2);
            if (bestScore == null || score > bestScore) {
                bestScore = score;
                best = NOTES[root] + reading.suffix + (root == bassClass ? "" : "/" + NOTES[bassClass]);
            }
        }
        return best;
    }

    private static Reading read(Set<Integer> iv) {
        boolean major = iv.contains(4), minor = iv.contains(3) && !iv.contains(4), third = major || minor;
        boolean sus4 = !third && iv.contains(5), sus2 = !third && !iv.contains(5) && iv.contains(2);
        boolean perfect = iv.contains(7);
        boolean dim = minor && iv.contains(6) && !perfect, aug = major && iv.contains(8) && !perfect;
        boolean dim7 = dim && iv.contains(9) && !iv.contains(10);
        boolean flat7 = iv.contains(10), major7 = !flat7 && iv.contains(11);
        boolean six = !flat7 && !major7 && !dim7 && iv.contains(9);
        Set<Integer> used = new HashSet<>();
        used.add(0);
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
        Set<Integer> tones = new HashSet<>(used);
        List<String> tensions = new ArrayList<>();
        if (major && !perfect && !aug && iv.contains(6)) { tensions.add("b5"); used.add(6); }
        if (iv.contains(1)) { tensions.add("b9"); used.add(1); }
        if (iv.contains(2) && !sus2) { tensions.add("9"); used.add(2); }
        if (major && iv.contains(3)) { tensions.add("#9"); used.add(3); }
        if (iv.contains(5) && !sus4) { tensions.add("11"); used.add(5); }
        if (iv.contains(6) && !used.contains(6)) { tensions.add("#11"); used.add(6); }
        if (iv.contains(8) && !aug) { tensions.add(perfect || minor ? "b13" : "#5"); used.add(8); }
        if (iv.contains(9) && !used.contains(9)) { tensions.add("13"); used.add(9); }
        if (iv.contains(11) && !used.contains(11)) { tensions.add("7M"); used.add(11); }
        int unexplained = 0;
        for (int value : iv) if (!used.contains(value)) unexplained++;
        Reading reading = new Reading();
        reading.tones = tones;
        reading.score = (third ? 4 : sus4 || sus2 ? 2 : 0) + (perfect || dim || aug ? 3 : 0) + (flat7 || major7 || dim7 ? 1 : 0)
            - tensions.size() - 3 * unexplained;
        String seventh = flat7 ? "7" : major7 ? "7M" : "";
        String quality;
        if (dim7) quality = "dim7";
        else if (dim) quality = flat7 ? "m7(b5)" : major7 ? "dim(7M)" : "dim";
        else if (aug) quality = flat7 ? "7(#5)" : major7 ? "7M(#5)" : "aug";
        else if (minor) quality = "m" + (six ? "6" : seventh);
        else if (major) quality = six ? "6" : seventh;
        else if (sus4 || sus2) quality = seventh + (sus4 ? "sus4" : "sus2");
        else if (perfect && tensions.isEmpty() && !six && seventh.isEmpty()) quality = "5";
        else quality = (six ? "6" : seventh) + "(no3)";
        if (tensions.isEmpty()) reading.suffix = quality;
        else if (tensions.size() == 1 && tensions.get(0).equals("9") && seventh.isEmpty() && !six && !dim7)
            reading.suffix = quality.isEmpty() ? "add9" : quality + "(add9)";
        else reading.suffix = quality + "(" + String.join("/", tensions) + ")";
        return reading;
    }
}
