// 18_http_loopback.js — real HTTP/1.1 server + 200 sequential client requests over loopback TCP
const http = require("node:http");
const server = http.createServer((req, res) => {
  res.writeHead(200, { "Content-Type": "text/plain" });
  res.end("ok:" + req.url);
});
server.listen(0, "127.0.0.1", () => {
  const port = server.address().port;
  let remaining = 200;
  let okCount = 0;
  function next() {
    if (remaining === 0) {
      server.close();
      console.log(okCount);
      return;
    }
    remaining--;
    http.get({ host: "127.0.0.1", port, path: "/r/" + remaining }, (res) => {
      let body = "";
      res.on("data", (chunk) => {
        body += chunk;
      });
      res.on("end", () => {
        if (res.statusCode === 200 && body.startsWith("ok:/r/")) okCount++;
        next();
      });
    });
  }
  next();
});
