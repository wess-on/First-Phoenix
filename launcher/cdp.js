// Минимальный клиент Chrome DevTools Protocol (CDP) без зависимостей.
// CDP — это тот же протокол, на котором работает вкладка DevTools: по нему можно
// выполнять код в странице, перехватывать сетевые запросы и получать события.
//
// Два способа связи (транспорта):
//   1. WebSocket на отладочный порт (--remote-debugging-port). Порт слушает 127.0.0.1, но его
//      теоретически может открыть любая программа на компьютере.
//   2. Pipe (--remote-debugging-pipe): связь по каналам процесса-родителя. Порта нет вообще,
//      подключиться к Discord может только запустивший его лаунчер. Безопаснее.
//
// В режиме pipe все окна идут по одному соединению, поэтому к окну подключаются через
// Target.attachToTarget с плоскими сессиями (flatten): в каждое сообщение добавляется sessionId.
// CdpSession скрывает эту разницу: у неё одинаковый интерфейс в обоих режимах.

// ---------- Транспорты ----------

// WebSocket (встроенный в Node 22+).
function wsTransport(url) {
  return new Promise((resolve, reject) => {
    const ws = new WebSocket(url);
    const t = { onMessage: null, onClose: null, send: (s) => ws.send(s), close: () => { try { ws.close(); } catch { /* уже закрыто */ } } };
    ws.onopen = () => resolve(t);
    ws.onerror = () => reject(new Error('не удалось подключиться к ' + url));
    ws.onmessage = (m) => t.onMessage && t.onMessage(m.data);
    ws.onclose = () => t.onClose && t.onClose();
  });
}

// Pipe: процесс запущен с stdio[3] (мы пишем ему команды) и stdio[4] (он пишет нам ответы).
// Каждое сообщение — JSON, оканчивающийся нулевым байтом.
function pipeTransport(child) {
  const toBrowser = child.stdio[3];
  const fromBrowser = child.stdio[4];
  const t = {
    onMessage: null,
    onClose: null,
    send: (s) => toBrowser.write(s + '\0'),
    close: () => { try { toBrowser.destroy(); fromBrowser.destroy(); } catch { /* уже закрыто */ } },
  };
  let buffer = '';
  fromBrowser.setEncoding('utf8');
  fromBrowser.on('data', (chunk) => {
    buffer += chunk;
    let end;
    while ((end = buffer.indexOf('\0')) >= 0) {
      const message = buffer.slice(0, end);
      buffer = buffer.slice(end + 1);
      if (message && t.onMessage) t.onMessage(message);
    }
  });
  fromBrowser.on('close', () => t.onClose && t.onClose());
  fromBrowser.on('error', () => {});
  toBrowser.on('error', () => {});
  return t;
}

// ---------- Соединение и сессии ----------

class CdpConnection {
  constructor(transport) {
    this.transport = transport;
    this.nextId = 0;
    this.pending = new Map();   // id запроса -> { resolve, reject }
    this.handlers = new Map();  // "sessionId|метод" -> [функции]
    this.closeHandlers = [];
    this.closed = false;
    transport.onMessage = (raw) => this.handleMessage(raw);
    transport.onClose = () => this.handleClose();
  }

  static async connectWs(url) {
    return new CdpConnection(await wsTransport(url));
  }

  static fromPipe(child) {
    return new CdpConnection(pipeTransport(child));
  }

  handleMessage(raw) {
    let data;
    try { data = JSON.parse(raw); } catch { return; }
    if (data.id !== undefined && this.pending.has(data.id)) {
      const { resolve, reject } = this.pending.get(data.id);
      this.pending.delete(data.id);
      if (data.error) reject(new Error(`${data.error.message} (${data.error.code})`));
      else resolve(data.result);
    } else if (data.method) {
      const key = (data.sessionId || '') + '|' + data.method;
      (this.handlers.get(key) || []).forEach((fn) => fn(data.params));
    }
  }

  handleClose() {
    this.closed = true;
    for (const { reject } of this.pending.values()) reject(new Error('соединение закрыто'));
    this.pending.clear();
    this.closeHandlers.forEach((fn) => fn());
  }

  send(method, params = {}, sessionId) {
    return new Promise((resolve, reject) => {
      if (this.closed) { reject(new Error('соединение закрыто')); return; }
      const id = ++this.nextId;
      this.pending.set(id, { resolve, reject });
      const message = { id, method, params };
      if (sessionId) message.sessionId = sessionId;
      this.transport.send(JSON.stringify(message));
    });
  }

  on(method, fn, sessionId) {
    const key = (sessionId || '') + '|' + method;
    if (!this.handlers.has(key)) this.handlers.set(key, []);
    this.handlers.get(key).push(fn);
  }

  onClose(fn) {
    this.closeHandlers.push(fn);
  }

  // Сессия конкретного окна (в режиме порта sessionId не нужен).
  session(sessionId) {
    return new CdpSession(this, sessionId);
  }

  close() {
    this.transport.close();
  }
}

// Интерфейс одного окна: send / on / onClose.
class CdpSession {
  constructor(connection, sessionId) {
    this.connection = connection;
    this.sessionId = sessionId;
  }

  send(method, params) {
    return this.connection.send(method, params, this.sessionId);
  }

  on(method, fn) {
    this.connection.on(method, fn, this.sessionId);
  }

  onClose(fn) {
    this.connection.onClose(fn);
  }

  close() {
    this.connection.close();
  }
}

// Удобный помощник для режима порта: подключиться к WebSocket окна и сразу получить сессию.
async function connectWsSession(url) {
  const connection = await CdpConnection.connectWs(url);
  return connection.session();
}

module.exports = { CdpConnection, CdpSession, connectWsSession };
