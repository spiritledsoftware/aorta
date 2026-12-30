
import { z } from "zod";

const ItemSchema = z.object({
  sku: z.string().min(3).max(20),
  qty: z.number().int().positive(),
  price: z.number().nonnegative(),
  tags: z.array(z.string()).max(5),
});
const OrderSchema = z.object({
  id: z.string().regex(/^ord_\d+$/),
  email: z.string().email(),
  status: z.enum(["pending", "paid", "shipped", "cancelled"]),
  items: z.array(ItemSchema).min(1),
  meta: z.record(z.string(), z.union([z.string(), z.number(), z.boolean()])).optional(),
});

const statuses = ["pending", "paid", "shipped", "cancelled"];
let okCount = 0;
let failCount = 0;
for (let i = 0; i < 8000; i++) {
  const payload = {
    id: i % 20 === 0 ? "bad_" + i : "ord_" + i,
    email: "user" + i + "@example.com",
    status: statuses[i & 3],
    items: [
      { sku: "SKU-" + (i % 500), qty: (i % 5) + 1, price: 19.99 + (i % 10), tags: ["a", "b"] },
      { sku: "SKU-" + ((i + 7) % 500), qty: 2, price: 4.5, tags: ["promo"] },
    ],
    meta: { source: "web", priority: i & 7, vip: (i & 1) === 0 },
  };
  const r = OrderSchema.safeParse(payload);
  if (r.success) okCount++; else failCount++;
}
console.log(okCount, failCount);
