// 17_ws_chat_broadcast.mjs — RFC 6455 WebSocket chat broadcast (16 closed-loop clients, 6,400 delivered messages; modeled on bun.sh / oven-sh/bun/bench/websocket-server)
import http from "node:http";
import crypto from "node:crypto";

const CLIENTS = parseInt(process.env.CLIENTS || "16", 10);
const ROUNDS = parseInt(process.env.ROUNDS || "25", 10);
const GUID = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";

function encodeTextFrame(str) {
  const payload = Buffer.from(str, "utf8");
  const len = payload.length;
  let hdr;
  if (len < 126) {
    hdr = Buffer.from([0x81, len]);
  } else {
    hdr = Buffer.from([0x81, 126, (len >> 8) & 0xff, len & 0xff]);
  }
  return Buffer.concat([hdr, payload]);
}

const clients = [];
const server = http.createServer((req, res) => {
  res.writeHead(426);
  res.end();
});

server.on("upgrade", (req, socket, head) => {
  const key = req.headers["sec-websocket-key"];
  const accept = crypto.createHash("sha1").update(key + GUID).digest("base64");
  socket.write(
    "HTTP/1.1 101 Switching Protocols\r\n" +
      "Upgrade: websocket\r\n" +
      "Connection: Upgrade\r\n" +
      "Sec-WebSocket-Accept: " +
      accept +
      "\r\n\r\n"
  );
  const name = new URL(req.url, "http://localhost").searchParams.get("name") || "u";
  const entry = { socket, name, buf: Buffer.alloc(0) };
  clients.push(entry);

  function processBuf() {
    while (entry.buf.length >= 2) {
      const b0 = entry.buf[0];
      const b1 = entry.buf[1];
      const opcode = b0 & 0x0f;
      const masked = (b1 & 0x80) !== 0;
      let plen = b1 & 0x7f;
      let off = 2;
      if (plen === 126) {
        if (entry.buf.length < 4) return;
        plen = (entry.buf[2] << 8) | entry.buf[3];
        off = 4;
      }
      const need = off + (masked ? 4 : 0) + plen;
      if (entry.buf.length < need) return;
      let payload;
      if (masked) {
        const m0 = entry.buf[off];
        const m1 = entry.buf[off + 1];
        const m2 = entry.buf[off + 2];
        const m3 = entry.buf[off + 3];
        const m = [m0, m1, m2, m3];
        payload = Buffer.allocUnsafe(plen);
        for (let i = 0; i < plen; i++) payload[i] = entry.buf[off + 4 + i] ^ m[i & 3];
      } else {
        payload = entry.buf.subarray(off, off + plen);
      }
      entry.buf = entry.buf.subarray(need);
      if (opcode === 0x8) {
        socket.end();
        return;
      }
      if (opcode === 0x1) {
        const frame = encodeTextFrame(name + ": " + payload.toString("utf8"));
        for (let i = 0; i < clients.length; i++) {
          clients[i].socket.write(frame);
        }
      }
    }
  }

  socket.on("data", (chunk) => {
    entry.buf = entry.buf.length === 0 ? chunk : Buffer.concat([entry.buf, chunk]);
    processBuf();
  });
  if (head && head.length) {
    entry.buf = head;
    processBuf();
  }
});

server.listen(0, "127.0.0.1", () => {
  const port = server.address().port;
  const expectedPerClient = CLIENTS * ROUNDS;
  let openCount = 0;
  let totalReceived = 0;
  let doneClients = 0;
  const socks = [];

  for (let i = 0; i < CLIENTS; i++) {
    const ws = new WebSocket(`ws://127.0.0.1:${port}/?name=User${i}`);
    let rx = 0;
    ws.addEventListener("open", () => {
      openCount++;
      if (openCount === CLIENTS) {
        for (let r = 0; r < ROUNDS; r++) {
          for (let j = 0; j < socks.length; j++) {
            socks[j].send("Hello chat #" + r);
          }
        }
      }
    });
    ws.addEventListener("message", () => {
      rx++;
      totalReceived++;
      if (rx === expectedPerClient) {
        doneClients++;
        if (doneClients === CLIENTS) {
          for (const s of socks) s.close();
          for (const c of clients) c.socket.destroy();
          server.close();
          console.log(totalReceived);
        }
      }
    });
    socks.push(ws);
  }
});
