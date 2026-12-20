// Заставка остаётся до минимального времени и готовности оформления.
function createStartupGate({ onReveal, minMs = 10000, maxMs = 30000, timers = globalThis }) {
  let minimumPassed = false;
  let ready = false;
  let finished = false;
  let minimumTimer;
  let timeoutTimer;
  const finish = (reason) => {
    if (finished) return;
    finished = true;
    timers.clearTimeout(minimumTimer);
    timers.clearTimeout(timeoutTimer);
    onReveal(reason);
  };
  minimumTimer = timers.setTimeout(() => { minimumPassed = true; if (ready) finish('ready'); }, minMs);
  timeoutTimer = timers.setTimeout(() => finish('timeout'), maxMs);
  return {
    ready() { ready = true; if (minimumPassed) finish('ready'); },
    unavailable() { finish('unavailable'); },
    cancel() { if (!finished) { finished = true; timers.clearTimeout(minimumTimer); timers.clearTimeout(timeoutTimer); } },
  };
}
module.exports = { createStartupGate };
