// Heavy short-lived array & object allocation workload testing GC memory footprint
function churn(rounds, size) {
  var acc = 0;
  for (var r = 0; r < rounds; r++) {
    var arr = new Array(size);
    for (var i = 0; i < size; i++) {
      arr[i] = (i + r) | 0;
    }
    acc = (acc + arr[size - 1]) | 0;
  }
  return acc;
}
console.log(churn(60, 50000));
