
import { Hono } from "hono";

const app = new Hono();
app.use("*", async (c, next) => {
  c.header("x-powered-by", "bench");
  await next();
});
for (let r = 0; r < 12; r++) {
  app.get("/api/v1/resource-" + r + "/:id", (c) => {
    const id = c.req.param("id");
    const q = c.req.query("expand") || "none";
    return c.json({ r, id, q, ok: true });
  });
}
app.post("/api/v1/orders/:tenant", async (c) => {
  const tenant = c.req.param("tenant");
  const body = await c.req.json();
  return c.json({ tenant, sum: body.a + body.b, tag: body.tag });
});

let statusSum = 0;
let bodyLen = 0;
for (let i = 0; i < 1500; i++) {
  const res1 = await app.request("http://localhost/api/v1/resource-" + (i % 12) + "/" + i + "?expand=full");
  statusSum += res1.status;
  bodyLen += (await res1.text()).length;
  const res2 = await app.request("http://localhost/api/v1/orders/t" + (i & 7), {
    method: "POST",
    headers: { "content-type": "application/json" },
    body: JSON.stringify({ a: i, b: i * 2, tag: "k_" + (i & 15) }),
  });
  statusSum += res2.status;
  bodyLen += (await res2.text()).length;
}
console.log(statusSum, bodyLen);
