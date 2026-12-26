function buildAndSum(n) {
  var arr = [];
  for (var i = 0; i < n; i++) {
    arr.push((i * 17 + 3) % 1000);
  }
  var sum = 0;
  for (var r = 0; r < 10; r++) {
    for (var i = 0; i < n; i++) {
      sum += arr[i];
    }
  }
  return sum;
}
console.log(buildAndSum(200000));
