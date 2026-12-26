// 05_http_cold_start.mjs — cold-starting a real node:http JSON server to first 200 OK response
import http from "node:http";

const server = http.createServer((req, res) => {
  res.writeHead(200, { "Content-Type": "application/json" });
  res.end('{"status":"ok"}');
});

server.listen(0, "127.0.0.1", () => {
  const port = server.address().port;
  http.get(`http://127.0.0.1:${port}/`, (res) => {
    let body = "";
    res.on("data", (c) => {
      body += c;
    });
    res.on("end", () => {
      console.log(res.statusCode + ":" + body);
      server.close();
    });
  });
});
