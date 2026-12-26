// express_hello.mjs — unmodified Express 5.3.0 Hello World server (modeled directly on oven-sh/bun/bench/express/express.mjs)
import express from "express";

const app = express();
const port = Number(process.env.PORT || 0);
let i = 0;

app.get("/", (req, res) => {
  res.send("Hello World! (request number: " + i++ + ")");
});

const server = app.listen(port, "127.0.0.1", () => {
  console.log("READY " + server.address().port);
});
