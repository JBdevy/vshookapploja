import { readFileSync, writeFileSync } from 'node:fs';

const catalog = JSON.parse(readFileSync(new URL('../assets/CatSynth.json', import.meta.url)));
const output = new URL('../native-engine/include/hook_keys/catsynth/BronzeSynthBank.hpp', import.meta.url);
const { controls, presets } = catalog;
const boundaries = [0, 4, 8, 12, 18, 22, 26, 34];
const floatLiteral = value => Number.isInteger(value) ? value + '.0f' : value + 'f';
const rows = presets.map(({ name, values, holdMs }) => {
  if (values.length !== controls.length || values.some((v, i) =>
      !Number.isFinite(v) || v < controls[i].min || v > controls[i].max) ||
      !Number.isFinite(holdMs) || holdMs < 0 || holdMs > 15000) {
    throw new Error('Invalid factory patch ' + name);
  }
  const groups = boundaries.slice(1).map((end, i) =>
    '        ' + values.slice(boundaries[i], end).map(floatLiteral).join(', '));
  return '    {{ // ' + name + '\n' + groups.join(',\n') + '\n    }}';
});
const header = [
  '// Generated from assets/CatSynth.json by scripts/generate-synth-bank.mjs.',
  '#pragma once',
  '#include <array>',
  '',
  'namespace jaras::audio::factory_bank {',
  'inline constexpr std::array<const char*, ' + presets.length + '> names{',
  '    ' + presets.map(p => JSON.stringify(p.name)).join(', '), '};',
  'inline constexpr std::array<float, names.size()> holdMilliseconds{',
  '    ' + presets.map(p => floatLiteral(p.holdMs)).join(', '), '};',
  'inline constexpr std::array<std::array<float, ' + controls.length + '>, names.size()> patches{{',
  rows.join(',\n'),
  '}};',
  '} // namespace jaras::audio::factory_bank',
  '',
].join('\n');
if (process.argv.includes('--check')) {
  if (readFileSync(output, 'utf8') !== header) throw new Error('Run node scripts/generate-synth-bank.mjs');
} else {
  writeFileSync(output, header);
}
