function Point(x, y, z) {
  this.x = x;
  this.y = y;
  this.z = z;
}
function run(n) {
  var p = new Point(1, 2, 3);
  var sum = 0;
  for (var i = 0; i < n; i++) {
    p.x = (p.x + 1) | 0;
    p.y = (p.y + p.x) | 0;
    p.z = (p.z ^ p.y) | 0;
    sum = (sum + p.z) | 0;
  }
  return sum;
}
console.log(run(5000000));
