function sumLoop(n) {
  var s = 0;
  for (var i = 1; i <= n; i++) {
    s = (s + i) | 0;
  }
  return s;
}
console.log(sumLoop(50000000));
