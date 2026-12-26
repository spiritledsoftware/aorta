// express_cold_start.mjs — cold-starting unmodified Express 5.3.0 to first HTTP 200 OK response (modeled on bun.sh Tab #1)
import express from "express";
import http from "node:http";

const app = express();
let i = 0;

app.get("/", (req, res) => {
  res.send("Hello World! (request number: " + i++ + ")");
});

const server = app.listen(0, "127.0.0.1", () => {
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
