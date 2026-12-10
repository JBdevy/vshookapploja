import SwiftUI

/// App que só carrega o Audio Unit do Bronze Keys no Mac. Instalado pelo PKG
/// "Bronze Keys AU", separado do app Bronze Keys.
@main
struct BronzeKeysAUHostApp: App {
    var body: some Scene {
        WindowGroup {
            VStack(spacing: 14) {
                Text("Bronze Keys AU")
                    .font(.title.bold())
                Text("O plugin está instalado. Na sua DAW ele aparece como Audio Unit de instrumento: Hook Developer › Bronze Keys.")
                    .multilineTextAlignment(.center)
                Text("Se o app Bronze Keys também estiver instalado, os dois usam a mesma biblioteca e os mesmos timbres baixados.")
                    .font(.footnote)
                    .foregroundStyle(.secondary)
                    .multilineTextAlignment(.center)
            }
            .padding(32)
            .frame(maxWidth: 460)
        }
    }
}
