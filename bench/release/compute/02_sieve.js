function sieve(limit) {
  var flags = new Array(limit + 1);
  for (var i = 0; i <= limit; i++) flags[i] = 1;
  var count = 0;
  for (var i = 2; i <= limit; i++) {
    if (flags[i]) {
      count++;
      for (var j = i + i; j <= limit; j += i) {
        flags[j] = 0;
      }
    }
  }
  return count;
}
var total = 0;
for (var r = 0; r < 20; r++) total += sieve(100000);
console.log(total);
