fn main() {
    let engine = "../native-engine";
    let mut build = cc::Build::new();
    build
        .cpp(true)
        .opt_level(2)
        .std("c++17")
        .include(format!("{engine}/include"))
        .include(format!("{engine}/third_party/TinySoundFont"))
        .include(format!("{engine}/third_party/FFTConvolver"))
        .include(format!("{engine}/third_party/lame"))
        .include(format!("{engine}/third_party/rnnoise"))
        .include("src")
        .file("src/native_engine_bridge.cpp")
        .file("src/desktop_track_decoder.cpp")
        .file(format!("{engine}/src/HookKeysEngine.cpp"))
        .file(format!("{engine}/src/ModuleEffects.cpp"))
        .file(format!("{engine}/src/EqSpectrum.cpp"))
        .file(format!("{engine}/src/NativeEngineRuntime.cpp"))
        .file(format!("{engine}/src/OrganModule.cpp"))
        .file(format!("{engine}/src/TinySoundFontImplementation.cpp"))
        .file(format!("{engine}/src/TinySoundFontModule.cpp"))
        .file(format!("{engine}/src/Utf8File.cpp"))
        .file(format!("{engine}/src/VoiceCaptureFeed.cpp"));
    build
        .file(format!("{engine}/third_party/FFTConvolver/AudioFFT.cpp"))
        .file(format!("{engine}/third_party/FFTConvolver/FFTConvolver.cpp"))
        .file(format!("{engine}/third_party/FFTConvolver/TwoStageFFTConvolver.cpp"))
        .file(format!("{engine}/third_party/FFTConvolver/Utilities.cpp"));
    if build.get_compiler().is_like_msvc() {
        build.flag("/EHsc").flag("/permissive-").flag("/wd4324");
    } else {
        build.flag("-fexceptions");
    }
    build.compile("hook_keys_engine");

    // RNNoise (o mesmo do Android): isolador de voz do Vocoder.
    let mut rnnoise = cc::Build::new();
    let rnnoise_root = format!("{engine}/third_party/rnnoise");
    rnnoise
        .include(&rnnoise_root)
        .std("c11")
        .opt_level(3)
        .define("DISABLE_DEBUG_FLOAT", None)
        .define("HAVE_STDINT_H", None)
        .warnings(false);
    for name in [
        "denoise", "rnn", "pitch", "kiss_fft", "celt_lpc", "nnet", "nnet_default",
        "parse_lpcnet_weights", "rnnoise_data", "rnnoise_tables",
    ] {
        rnnoise.file(format!("{rnnoise_root}/{name}.c"));
    }
    rnnoise.compile("bronze_rnnoise");

    // LAME 3.100 (o mesmo do Android) para exportar as gravações do Rec em MP3 320.
    let mut lame = cc::Build::new();
    let lame_root = format!("{engine}/third_party/lame");
    if lame.get_compiler().is_like_msvc() {
        lame.include("lame_win");
    }
    lame.include(&lame_root).define("HAVE_CONFIG_H", None).warnings(false);
    for name in [
        "bitstream", "encoder", "fft", "gain_analysis", "id3tag", "lame", "newmdct", "presets",
        "psymodel", "quantize", "quantize_pvt", "reservoir", "set_get", "tables", "takehiro",
        "util", "vbrquantize", "VbrTag", "version",
    ] {
        lame.file(format!("{lame_root}/{name}.c"));
    }
    lame.compile("bronze_lame");
    if std::env::var("CARGO_CFG_TARGET_OS").as_deref() == Ok("windows") {
        for library in ["mfplat", "mfreadwrite", "mfuuid", "ole32", "propsys"] {
            println!("cargo:rustc-link-lib={library}");
        }
    }
    if std::env::var("CARGO_CFG_TARGET_OS").as_deref() == Ok("macos") {
        // Permissão do microfone (a voz do Vocoder).
        cc::Build::new()
            .file("src/microphone_permission.m")
            .flag("-fobjc-arc")
            .compile("bronze_microphone");
        for framework in ["AudioToolbox", "AVFoundation", "CoreFoundation", "Foundation"] {
            println!("cargo:rustc-link-lib=framework={framework}");
        }
    }
    println!("cargo:rerun-if-changed=src/desktop_track_decoder.cpp");
    println!("cargo:rerun-if-changed=src/microphone_permission.m");
    println!("cargo:rerun-if-changed={engine}/third_party/rnnoise");
    println!("cargo:rerun-if-changed=lame_win");
    println!("cargo:rerun-if-changed={engine}/third_party/lame");
    println!("cargo:rerun-if-changed=src/native_engine_bridge.cpp");
    println!("cargo:rerun-if-changed={engine}/include");
    println!("cargo:rerun-if-changed={engine}/src");
    println!("cargo:rerun-if-changed={engine}/third_party/TinySoundFont/tsf.h");
    println!("cargo:rerun-if-changed={engine}/third_party/FFTConvolver");
    println!("cargo:rerun-if-changed={engine}/assets/hook-b3");
    println!("cargo:rerun-if-changed={engine}/assets/pads");
    tauri_build::build()
}
