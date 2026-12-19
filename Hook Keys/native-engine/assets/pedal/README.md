# Pedal Noise

`pedal-press.wav` (Pedal Down, pisar), `pedal-release.wav` (Pedal Up, soltar) e `release-noise.wav` (Release Noise) são embutidos no motor por
`scripts/generate-pedal-noise.py`, que gera `native-engine/include/hook_keys/PedalNoiseData.hpp`.
Depois de trocar um WAV (PCM 16-bit), rode o script de novo.

Se as gravações vierem do Salamander Grand Piano V3 (Alexander Holm, CC-BY 3.0,
https://github.com/sfzinstruments/SalamanderGrandPiano), o crédito ao autor precisa
aparecer no app ou na descrição da loja.
