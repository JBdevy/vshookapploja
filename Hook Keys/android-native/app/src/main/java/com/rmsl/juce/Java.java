package com.rmsl.juce;

import android.content.Context;

/** Porta de entrada do JUCE (o nome da classe e o da biblioteca são os que ele procura). */
public class Java {
    static { System.loadLibrary("juce_jni"); }
    public static native void initialiseJUCE(Context appContext);
}
