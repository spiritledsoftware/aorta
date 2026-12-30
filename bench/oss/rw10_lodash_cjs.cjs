
const _ = require("lodash");
const rows = [];
for (let i = 0; i < 10000; i++) {
  rows.push({
    id: i,
    dept: "d" + (i % 20),
    score: (i * 97) % 1000,
    nested: { a: i & 7, b: [i, i + 1] },
  });
}
const grouped = _.groupBy(rows, "dept");
const sorted = _.orderBy(rows, ["dept", "score"], ["asc", "desc"]);
const cloned = _.cloneDeep(sorted.slice(0, 1500));
const uniq = _.uniqBy(rows, (r) => r.score);
console.log(Object.keys(grouped).length, sorted[0].score, cloned.length, uniq.length);
