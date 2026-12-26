// http_hello.mjs — bare node:http HTTP/1.1 Hello World server (modeled on oven-sh/bun/bench/snippets/http-hello.node.mjs)
import http from "node:http";

const port = Number(process.env.PORT || 0);
const server = http.createServer((req, res) => {
  res.writeHead(200, { "Content-Type": "text/plain" });
  res.end("Hello, World!");
});

server.listen(port, "127.0.0.1", () => {
  console.log("READY " + server.address().port);
});
