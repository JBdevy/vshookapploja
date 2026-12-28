import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';

const root = path.resolve(import.meta.dirname, '..');
const read = (relative) => fs.readFileSync(path.join(root, relative), 'utf8');

const info = read('ios/App/App/Info.plist');
const delegate = read('ios/App/App/AppDelegate.swift');
const engine = read('ios/App/App/HookKeysNativeEngine.mm');
const engineHeader = read('ios/App/App/HookKeysNativeEngine.h');
const nativeModel = read('ios/App/App/BronzeNativeAppModel.swift');
const nativeRoot = read('ios/App/App/BronzeNativeRootView.swift') + read('ios/App/App/BronzeNativePlayerView.swift') + read('ios/App/App/BronzeNativeModuleLayout.swift');
const nativeControls = read('ios/App/App/BronzeNativeControls.swift');
const nativeHost = read('ios/App/App/BronzeNativeHostingController.swift');
const skia = read('ios/App/App/BronzeSkiaControlView.mm');
const project = read('ios/App/App.xcodeproj/project.pbxproj');
const releaseWorkflow = read('../.github/workflows/hook-keys-release.yml');
const skiaRevision = read('scripts/skia-apple.revision').trim();
const skiaBuild = read('scripts/build-skia-apple.sh');

const definitions = [...project.matchAll(/^\s*([A-F0-9]{24})\s+\/\*[^\n]*?\*\/\s*=\s*\{/gm)].map(match => match[1]);
assert.equal(new Set(definitions).size, definitions.length,
  'cada objeto Xcode precisa de um UUID único, inclusive configurações e arquivos Swift');
const sessionRef = project.match(/([A-F0-9]{24}) \/\* BronzeNativeSession\.swift \*\/ = \{isa = PBXFileReference;[^\n]+path = BronzeNativeSession\.swift;/)?.[1];
assert.ok(sessionRef, 'a sessão precisa ser um arquivo Swift real, não uma referência a xcconfig');
assert.match(project, new RegExp(`fileRef = ${sessionRef} /\\* BronzeNativeSession\\.swift \\*/`));
assert.doesNotMatch(nativeRoot, /\? \.secondary : \.green/,
  'a cor condicional precisa de tipos ShapeStyle compatíveis');

assert.doesNotMatch(info, /UIMainStoryboardFile/,
  'o storyboard não pode instanciar a WebView antes da escolha do root nativo');
assert.doesNotMatch(info, /BronzeNativeUIEnabled|CAPACITOR/);
assert.match(delegate, /rootViewController = BronzeNativeHostingController\(\)/);
assert.doesNotMatch(delegate + project, /Capacitor|CapApp-SPM|HookKeysBridgeViewController|SessionVaultPlugin|HookKeysNativePlugin/,
  'iOS deve iniciar e vincular exclusivamente a interface nativa');
assert.match(delegate, /isIdleTimerDisabled = true/,
  'UIKit mantém a tela ligada, sem o antigo plugin KeepAwake');
assert.match(engine, /MIDIInputPortCreate/);
assert.match(engine, /AVAudioSourceNode/);
assert.match(engine, /runtime->setNativeArpeggiator/);
assert.match(nativeRoot, /BronzeNativeArpeggiatorEditor/);
assert.match(nativeModel, /autoFaderEnabled: arp.enabled && arp.autoFaderEnabled/);
assert.match(nativeModel, /arpeggiator: moduleArpeggiators\[index\]/);
assert.match(nativeModel, /sendArpeggiator\(module.arpeggiator/);
assert.match(nativeModel, /performance: modulePerformance\[index\], tone: moduleTones\[index\]/);
assert.match(nativeModel, /sendPerformanceGlide\(module.performance/);
assert.match(nativeRoot, /BronzeNativeToneEditor/);
assert.match(nativeRoot, /BronzeNativePerformanceEditor/);
assert.match(engine, /runtime->setModuleTone/);
assert.match(engine, /runtime->setModulePerformance/);
const startupBoundary = engine.slice(engine.indexOf('- (BOOL)startWithBufferFrames:'),
  engine.indexOf('- (void)recordStartupStage:(NSString *)stage {'));
assert.match(startupBoundary, /@try[\s\S]*startAudioWithBufferFrames/,
  'a abertura do grafo precisa capturar NSException, não apenas NSError');
assert.match(startupBoundary, /@catch \(NSException \*exception\)/);
assert.match(startupBoundary, /catch \(const std::exception& exception\)/);
assert.doesNotMatch(startupBoundary, /\[self stop\]/,
  'a recuperação não pode readquirir o mutex de controle que já está bloqueado');
assert.match(startupBoundary, /_audioState\.reset\(\)/);
assert.match(engine, /\[BronzeStartup\]/);
assert.match(releaseWorkflow, /-resultBundlePath/);
assert.match(releaseWorkflow, /name: Bronze-Keys-iOS-diagnostics/);
assert.match(releaseWorkflow, /Bronze-Keys\.xcarchive\/dSYMs/,
  'os símbolos da build precisam ser preservados para simbolicar o crash do iPad');
assert.doesNotMatch(engine, /reservedPadNote/,
  'canal MIDI 10 precisa entrar no runtime C++, não parar no callback visual');
assert.match(engineHeader, /loadEffectAtPath/);
assert.match(nativeModel, /loadBundledEffects\(\)/);
assert.match(nativeModel, /applyOrganFactoryDefaults\(\)/);
assert.match(nativeModel, /configureModuleEnvelope/,
  'os knobs do envelope nativo precisam alterar diretamente o motor C++');
assert.match(nativeModel, /let meter = self\.moduleLevels\[index\]\s+(?:if self\.mainScreenCovered \{ meter\.update\(\.zero\); continue \}\s+)?meter\.update\(/,
  'cada medidor atualiza somente seus próprios observadores');
assert.doesNotMatch(nativeModel, /@Published[^\n]*var moduleLevels/,
  'os medidores não devem invalidar toda a superfície do player');
assert.match(nativeRoot, /BronzeSkiaControl/);
assert.doesNotMatch(nativeRoot, /value:\s*\.constant/,
  'controles da tela nativa não podem ser apenas demonstrativos');
assert.match(nativeRoot, /BronzePerformanceKeyboard/);
assert.match(nativeModel, /fromSlot:\s*route/,
  'o teclado da tela deve enviar MIDI pela entrada selecionada');
assert.match(nativeControls, /isMultipleTouchEnabled = true/);
// Teclado inteiro A-1 a C7; com a tela dividida (playlist ou Pads + FX ao lado) só C1 a C6.
assert.match(nativeControls, /static let fullRange = 21\.\.\.108/);
assert.match(nativeControls, /static let splitRange = 36\.\.\.96/);
assert.match(nativeControls, /accessibilityLabel = "Teclado de \\\(noteRange\.count\) teclas"/);
assert.match(nativeRoot,
  /range: sidebarOpen \? BronzePerformanceKeyboardView\.splitRange : BronzePerformanceKeyboardView\.fullRange/);
assert.doesNotMatch(nativeControls, /bronze\.keyboardFullRange/);
assert.match(nativeControls, /touchesCancelled/,
  'o teclado nativo precisa soltar notas quando o sistema cancela o toque');
assert.match(nativeModel, /configureMetronomeEnabled/,
  'o transporte nativo precisa controlar o metrônomo do runtime C++');
assert.match(nativeRoot, /model.toggleMetronome\(\)/);
assert.match(nativeRoot, /model.setTimeSignature\(\s*numerator: numerator \? value : model.timeSignatureNumerator/);
assert.match(nativeRoot, /denominator: numerator \? model.timeSignatureDenominator : value/);
for (const event of ['sceneWillResignActive', 'sceneDidEnterBackground']) {
  const body = delegate.match(new RegExp(`func ${event}[^}]+}`))?.[0] ?? '';
  assert.match(body, /bronzeKeysReleaseTouches/, 'background releases touch input');
  assert.doesNotMatch(body, /bronzeKeysStopAllNotes/, 'background must preserve continuous pads and FX');
}
const background = nativeModel.match(/func prepareForBackground\(\)[\s\S]*?\n    }/)?.[0] ?? '';
assert.match(background, /stopPerformanceNotes/);
assert.doesNotMatch(background, /stopAllNotes|panic\(/);
assert.match(nativeModel, /storeActivePreset\(\)/);

assert.match(engineHeader, /setOrganRotaryFast/);
assert.match(engineHeader, /setOrganCabinetEnabled/);
assert.match(nativeRoot, /toggleOrganRotarySpeed/);
assert.match(nativeRoot, /toggleOrganCabinet/);
assert.match(nativeRoot, /BronzeNativeEqualizerEditor\(model: model, moduleIndex: model.selectedModule\)/);
assert.match(nativeControls, /override func touchesMoved[\s\S]*?graph\?\.position/);
assert.match(nativeControls, /override func touchesMoved[\s\S]*?graph\?\.quality/);
assert.match(nativeRoot, /BronzeEQGraphInput\(centers: centers[\s\S]*?position: \{ index, location in\s*(?:BronzeInteraction\.write \{ )?editBand\(index\)/,
  'o arraste precisa enviar o EQ enquanto move, não somente ao soltar');
assert.match(nativeModel, /equalizer: moduleEqualizers\[index\]/);
assert.match(nativeModel, /sendEqualizer\(module.equalizer, moduleIndex: index, engine: engine\)/);
assert.match(engine, /runtime->setModuleEqualizer/);
assert.match(engine, /runtime->setModuleReverb/);
assert.match(engineHeader, /NS_SWIFT_NAME\(configureReverb\(_:enabled:impulse:mix:decay:lowCut:mod:\)\)/);
assert.match(nativeRoot, /BronzeNativeReverbEditor\(model: model, moduleIndex: model.selectedModule\)/);
assert.match(nativeRoot, /Text\("Convolution"\)/);
assert.match(nativeModel, /reverb: moduleReverbs\[index\]/);
assert.match(nativeModel, /engine.configureReverb\(index, enabled: module.reverb.enabled/,
  'restaurar sessão e preset precisa aplicar o reverb ao motor');
assert.match(nativeModel, /pendingReverbs\[moduleIndex\] = reverb/,
  'somente o valor mais recente aguarda a preparação do IR');
assert.match(nativeModel, /audioQueue.async \{ \[weak self\] in\s*let success = engine.configureReverb/,
  'preparar convolução não pode bloquear a thread da interface');
assert.match(nativeModel, /!isApplyingSnapshot, !updatingEffects, loadingSoundFontModule/,
  'troca de preset não pode ultrapassar uma alteração pendente de reverb ou Delay');
assert.match(nativeRoot, /BronzeNativeDelayEditor\(model: model, moduleIndex: model.selectedModule\)/);
assert.match(nativeModel, /Self.sendDelay\(module.delay, moduleIndex: index, engine: engine\)/);
assert.match(nativeModel, /pendingDelays\[moduleIndex\] = delay/);
assert.match(nativeModel, /audioQueue.async \{ \[weak self\] in\s*let success = Self.sendDelay/);
assert.match(nativeModel, /nonisolated private static func sendDelay/,
  'o envio ao motor precisa funcionar na fila de áudio sem isolamento MainActor');
assert.match(engine, /runtime->setModuleDelay/);
assert.match(engine, /runtime->setModuleSoundEffects/);
assert.match(nativeRoot, /BronzeNativeProcessorEditor\(model: model/);
assert.match(nativeRoot, /model.selectedModule != 6 \|\| kind.allowedOnOrgan/);
assert.match(read("ios/App/App/BronzeNativeSession.swift"), /var allowedOnOrgan: Bool \{ self != \.compressor && self != \.vibes \}/);
assert.match(nativeRoot, /moduleTab\("Chorus"[^\n]*\n\s*moduleTab\("Wah"[^\n]*\n\s*moduleTab\("Phaser"[^\n]*\n\s*moduleTab\("Amp"/);
assert.match(nativeRoot, /ScrollView\(\.horizontal, showsIndicators: false\)/);
assert.match(nativeRoot, /moduleTabsIndicator\(width: bar\.size\.width\)/, 'a barra de abas mostra a barrinha de rolagem');
assert.match(nativeRoot, /Text\("\\\(account\.libraryTotalSounds\) timbres"\)/, 'a biblioteca bloqueada mostra o total de timbres');
assert.match(read('src/features/player/PlayerScreen.ts'), /<b>\$\{this\.libraryTotalSounds\}/, 'o Android mostra o total de timbres mesmo bloqueado');
assert.match(read('ios/App/App/BronzeNativePlayerView.swift'), /catalogSound\(forModule: index\)\?\.color \?\? 0x7254bb/, 'o botão do timbre usa a cor do timbre');
assert.match(read('src/features/player/PlayerScreen.ts'), /classList\.toggle\('has-sound-color'/, 'o Android pinta o botão do timbre com a cor do timbre');
assert.match(read('src/features/player/PlayerScreen.ts'), /currentCategory === \(sound\?\.category \?\? 'user'\) && !switchesOwnDefaults/, 'o Android reaplica os ajustes próprios do timbre na mesma categoria');
assert.match(nativeModel, /Self.sendSoundEffects\(module.soundEffects \?\? BronzeSoundEffects\(\)/);
assert.match(nativeModel, /soundEffects: moduleSoundEffects\[index\]/);
assert.match(nativeModel, /pendingSoundEffects\[moduleIndex\] = effects/);
assert.match(nativeRoot, /settings\.vinylEnabled \? "ON" : "OFF"/);
assert.match(nativeRoot, /\$0\.vinylEnabled\.toggle\(\)/,
  'o botão Noise deve continuar controlando o vinil do processador');
assert.match(nativeRoot, /BronzeNativePulseEditor\(model: model/);
assert.match(nativeModel, /Self.sendPulse\(module.pulse \?\? BronzePulse\(\)/);
assert.match(nativeModel, /pulse: modulePulses\[index\]/);
assert.match(nativeModel, /measureBeats: Float\(pulse.measureBeats\(numerator: numerator, denominator: denominator\)\)/);
assert.match(nativeRoot, /BronzeNativeSynthEditor\(model: model\)/);
assert.match(nativeModel, /synth: index == 7 \? synth : nil/);
assert.match(nativeModel, /Self.sendSynth\(modules\[7\].synth \?\? BronzeSynth\(\)/);
assert.match(nativeModel, /engine\.configureCatSynth\(sound\.catPatch\.map \{ NSNumber\(value: \$0\) \}, holdMs: Float\(sound\.holdMs\), options: sound\.engineOptions\)/);
assert.match(nativeModel, /decay: Float\(module.reverb.decay\)/);
assert.match(nativeRoot, /\$0\.setMix\(/);
// Time do reverb (cauda do IR, 10-100%) também no iPad/iPhone: pedido do usuário em 2026-12-18.
assert.match(nativeRoot, /BronzeParameterCard\(title: "Time"/);
assert.match(nativeRoot, /\$0\.setDecay\(0\.1 \+ n \* 0\.9\)/);
assert.match(nativeRoot, /repetition\?\.cancel\(\)/);
assert.match(nativeModel, /setModuleEnabledMask\(mask\)/);
assert.match(engineHeader, /NS_SWIFT_NAME\(setModuleEnabledMask\(_:\)\)/);
assert.match(nativeRoot, /toggleModuleSolo\(index\)/);
assert.match(nativeModel, /startAccessingSecurityScopedResource\(\)/);
assert.match(nativeModel, /stopAccessingSecurityScopedResource\(\)/);
assert.match(nativeRoot, /fileImporter\(/);
assert.match(nativeModel, /loadSoundFont\(atPath:/);
assert.match(nativeModel, /if loopPlaylistSelected \|\| \(loopPlaying && selectedLoop\?\.isLoop == true\) \{ metronomeEnabled = false \}/);
assert.doesNotMatch(nativeModel, /metronomeEnabled \|\| syncLoop/);
assert.match(nativeModel, /selectedLoop.isLoop \? tempo \/ 120 : 1/);
assert.match(nativeModel, /volume: metronomeEnabled && mixer.enabled\[3\] \? pow\(10, outputDb\(3\) \/ 20\) : 0/);
assert.match(nativeModel, /syncMetronome: false/);
assert.match(nativeModel, /playbackRate: tempo \/ 120/);
assert.match(nativeModel, /bankIndex: activePadBank, enabled: false/);
assert.match(nativeModel, /bankIndex: selectedPadBank, enabled: true/);
assert.match(nativeModel, /guard !pressedEffects\.contains\(index\)/,
  'mover o dedo dentro do FX não pode dispará-lo novamente');
assert.match(nativeRoot, /model\?\.setPadFilter\(low: isLow, normalized: value\)/,
  'Low Cut e High Cut dos pads ficam nos dois modais flutuantes do Filter');
assert.match(nativeRoot, /Button \{ showPadFilter = true \} label: \{[\s\S]*?Text\("Filter"\)/);
for (const loop of ['Beat 4-4', 'Beat 4-4 2', 'Beat 6-8']) {
  assert.ok(fs.existsSync(path.join(root, 'public/assets/loops', `${loop}.mp3`)),
    `loop nativo precisa estar empacotado: ${loop}`);
}
// O painel do Velocity (BronzeVelocityPopController) tem o próprio controlador; a view principal não.
assert.doesNotMatch(read('ios/App/App/BronzeNativeRootView.swift') + read('ios/App/App/BronzeNativePlayerView.swift'), /UIHostingController/,
  'a view principal não deve gerenciar o controlador de hospedagem do iOS e do Mac Catalyst');
assert.match(nativeHost, /UIHostingController<BronzeNativeRootView>/);
assert.match(skia, /SkCanvas/);
assert.match(skia, /BRONZE_KEYS_REQUIRE_SKIA/);
assert.match(skiaRevision, /^[0-9a-f]{40}$/);
assert.match(skiaBuild, /cd "\$SKIA_ROOT"\s+bin\/gn gen "out\/\$name"/,
  'o GN precisa rodar dentro da raiz que contém o arquivo .gn do Skia');
assert.match(project, /common\.xcconfig/);
assert.match(releaseWorkflow, /build-skia-apple\.sh/);
assert.match(releaseWorkflow, /Skia\.xcframework/);
for (const file of [
  'BronzeNativeAppModel.swift', 'BronzeNativeSession.swift', 'BronzeNativeControls.swift',
  'BronzeNativeRootView.swift', 'BronzeNativeHostingController.swift',
  'BronzeSkiaControlView.mm'
]) {
  assert.match(project, new RegExp(file.replace('.', '\\.')),
    `${file} precisa fazer parte do target iOS`);
}

const effects = fs.readdirSync(path.join(root, 'public/assets/fx/fx-1'))
  .filter((name) => name.toLowerCase().endsWith('.mp3'));
assert.equal(effects.length, 12, 'o banco Church precisa dos doze FX empacotados');

console.log('APPLE_NATIVE_FOUNDATION_OK: root sem storyboard, Core MIDI/Core Audio direto, FX no C++ e controles Skia preparados');
