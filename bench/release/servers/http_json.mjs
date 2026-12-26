// http_json.mjs — node:http JSON REST API endpoint
import http from "node:http";

const port = Number(process.env.PORT || 0);
let seq = 0;

const server = http.createServer((req, res) => {
  const payload = JSON.stringify({
    ok: true,
    path: req.url,
    seq: ++seq,
    items: [1, 2, 3, 4, 5],
  });
  res.writeHead(200, {
    "Content-Type": "application/json",
    "Content-Length": Buffer.byteLength(payload),
  });
  res.end(payload);
});

server.listen(port, "127.0.0.1", () => {
  console.log("READY " + server.address().port);
});
