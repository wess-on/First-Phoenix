// Общие стили Classic и экспорта для Phoenix.
const PRESET_STYLES = [
  { name: 'Matrix', patch: { accent: '#00e08a', bgStyle: 'grid', tint: 6, radius: 6, glow: true, font: 'consolas', particles: 'matrix', liveGlow: false, borderAnim: true, cursorLight: true } },
  { name: 'Sakura', patch: { accent: '#f472b6', bgStyle: 'aurora', tint: 10, radius: 20, glow: true, font: 'discord', particles: 'sakura', liveGlow: true, borderAnim: true, cursorLight: false } },
  { name: 'Cyberpunk', patch: { accent: '#facc15', bgStyle: 'grid', tint: 8, radius: 2, glow: true, font: 'trebuchet', particles: 'off', liveGlow: true, borderAnim: true, cursorLight: true } },
  { name: 'Ocean', patch: { accent: '#22d3ee', bgStyle: 'aurora', tint: 12, radius: 16, glow: true, font: 'segoe', particles: 'fireflies', liveGlow: true, borderAnim: false, cursorLight: true } },
  { name: 'Winter', patch: { accent: '#e5e7eb', bgStyle: 'glow', tint: 5, radius: 14, glow: true, font: 'discord', particles: 'snow', liveGlow: false, borderAnim: true, cursorLight: false } },
  { name: 'Sunset', patch: { accent: '#fb923c', bgStyle: 'aurora', tint: 12, radius: 18, glow: true, font: 'discord', particles: 'off', liveGlow: true, borderAnim: true, cursorLight: false } },
  { name: 'Чистый', patch: { accent: '#00e08a', bgStyle: 'flat', tint: 4, radius: 8, glow: false, font: 'discord', particles: 'off', liveGlow: false, borderAnim: false, cursorLight: false, animations: false, pageTransitions: false } },
];

module.exports = PRESET_STYLES;
