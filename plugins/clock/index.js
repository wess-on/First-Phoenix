// Часы в углу окна. Показывает, как плагин делает свой плавающий блок и обновляет его по таймеру.
let box = null;

function mount() {
  if (box) box.remove();
  const corner = api.settings.get('corner');
  box = api.floating({ corner, x: 14, y: corner.includes('bottom') ? 70 : 44 });
  box.el.style.cssText += 'background:rgba(10,16,12,.72);border:1px solid #2f4a38;border-radius:10px;padding:4px 10px;font:600 13px system-ui;pointer-events:none;';
  tick();
}

function tick() {
  if (!box) return;
  box.el.textContent = new Date().toLocaleTimeString([], {
    hour: '2-digit', minute: '2-digit', second: api.settings.get('seconds') ? '2-digit' : undefined,
    hour12: !api.settings.get('format24'),
  });
}

mount();
api.interval(tick, 1000);
api.settings.onChange((key) => { if (key === 'corner') mount(); else tick(); });
