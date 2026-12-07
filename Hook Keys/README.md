# Bronze Keys

Aplicativo Bronze Keys para reprodução de instrumentos SF2 por MIDI. O motor C++
é compartilhado entre as plataformas. O iOS já usa interface SwiftUI/UIKit nativa;
Android e desktop ainda usam a interface web enquanto seus hosts são migrados.

## iPad: desenvolvimento nativo no Mac

Abra a pasta no VS Code e `ios/App/App.xcodeproj` no Xcode. O código SwiftUI é
editado nos arquivos de `ios/App/App`; Vite/Node/Safari não mostram essa interface.
Preview no Canvas exige uma view com preview e um projeto que compile para o
destino escolhido. Para áudio/MIDI reais, execute no iPad pelo Xcode.

Preparação e limitações: [APPLE_NATIVE.md](APPLE_NATIVE.md).
Transferência para o Mac e separação das plataformas:
[NATIVE_PLATFORMS.md](NATIVE_PLATFORMS.md).

## Interface web atual: Android, desktop e navegador

1. Execute `npm install`.
2. Abra `iniciar-preview.bat` ou execute `npm run dev:qr`.
3. No celular ou tablet, use a mesma rede do computador e leia o QR code exibido.

O launcher abre somente uma página auxiliar com o QR code. O endereço lido aponta para o mesmo aplicativo servido pelo Vite; não existe uma segunda implementação da interface.

## Variáveis

- `HOOK_KEYS_PREVIEW_PORT`: porta preferida do preview local.

## Biblioteca de timbres

O catálogo completo acompanha o aplicativo e pode ser consultado offline desde a primeira abertura. Os timbres são baixados diretamente do R2 público. A categoria **User** reúne os SF2 importados no aparelho.

## Organização

- `src/features/sound-library`: catálogo de timbres e downloads do R2.
- `src/platform`: diferenças entre navegador, iOS e Android.
- `src/platform/native/HookKeysNative.ts`: ponte entre a interface web e o motor C++ no Android/desktop.
- `ios/App/App`: interface SwiftUI/UIKit, controles Skia e motor C++ direto, sem WebView.
- `native-engine`: núcleo C++ compartilhado pelos dois projetos nativos.

O navegador mostra somente a interface web ainda usada por Android/desktop, não
a interface nativa do iPad. O motor C++ recebe os três slots MIDI, carrega um SF2
diferente por módulo e aplica faixa, oitava, sustain, modulation, envelope,
cutoff, EQ, compressor, delay, reverb, volume do módulo e Master.

## Projetos nativos

Os projetos `android/` e `ios/` fazem parte desta base e devem ser versionados.
Para atualizar a interface web do Android e verificar os recursos do iOS:

```text
npm run native:sync
```

No iOS não se executa `cap sync ios`: o projeto não depende mais de Capacitor.
Use `npm run native:sync:ios` para validar áudio/projeto e
`npm run native:open:ios` no Mac para abrir o Xcode. A lista de recursos já
migrados e os que ainda faltam está em [APPLE_NATIVE.md](APPLE_NATIVE.md).

A inicialização reforça paisagem e tela ativa no runtime nativo. A orientação
também está fixada nos projetos: Android usa as duas posições horizontais e
iPhone/iPad aceitam somente paisagem, com tela cheia obrigatória no iPad. Isso
evita um quadro inicial em retrato antes do runtime carregar.

O iOS é compilado em macOS com Xcode. O Android exige o SDK 36, NDK e CMake 3.22.1 instalados pelo Android Studio; a versão mínima do aparelho é Android 11 (API 30).

## Assinatura do instalador macOS

O workflow desktop está na Hook Center, mas utiliza `scripts/macos-pkg-sign.mjs`
desta fonte. O certificado Installer é testado com um PKG mínimo sem payload e
sem timestamp antes de compilar o aplicativo. Isso diferencia problemas de
assinatura local de lentidão ao empacotar o aplicativo completo. O instalador
distribuído continua exigindo timestamp seguro, assinatura válida e notarização.

A importação inclui os intermediários Developer ID G1/G2 da [Apple PKI](https://www.apple.com/certificateauthority/)
e verifica a cadeia localmente. Timeout, isoladamente, não confirma chave
bloqueada. Em caso de timeout, o watchdog encerra também os helpers e guarda
um stack sample no artifact `Signing-Diagnostics-Hook-Keys-macOS`, separado dos
dois instaladores publicados na release.

`npm run test:macos-pkg-sign` testa identidade, timestamp e watchdog sem precisar
de Mac ou certificado real. A assinatura real só pode ser confirmada no runner
macOS com os secrets configurados.
