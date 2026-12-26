// 02_native_typescript.ts — zero-config native TypeScript execution (erasable TS, runs without flags on Aorta, Bun, Node 26)
interface User {
  id: number;
  name: string;
  role: "admin" | "member";
  score: number;
}

type Summary = {
  count: number;
  total: number;
  avg: number;
};

function summarize<T extends User>(items: readonly T[]): Summary {
  let total: number = 0;
  for (let i: number = 0; i < items.length; i++) {
    total += items[i].score;
  }
  return { count: items.length, total, avg: total / items.length };
}

const users: User[] = [];
for (let i: number = 0; i < 5000; i++) {
  users.push({
    id: i,
    name: "user_" + i,
    role: (i & 1) === 0 ? "admin" : "member",
    score: (i * 17) % 100,
  });
}

const summary: Summary = summarize(users);
console.log(JSON.stringify(summary));
