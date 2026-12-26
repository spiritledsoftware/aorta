var data = [];
for (var i = 0; i < 500; i++) {
  data.push({ id: i, name: "item_" + i, active: (i % 2) === 0, score: i * 1.5 });
}
var s = JSON.stringify(data);
var total = 0;
for (var r = 0; r < 30; r++) {
  var parsed = JSON.parse(s);
  total += parsed.length;
}
console.log(total);
