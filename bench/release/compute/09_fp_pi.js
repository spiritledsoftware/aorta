// Tight floating-point arithmetic loop (pi approximation via Leibniz/Nilakantha)
function approxPi(n) {
  var pi = 3.0;
  var sign = 1.0;
  for (var i = 2.0; i < n; i += 2.0) {
    pi += sign * (4.0 / (i * (i + 1.0) * (i + 2.0)));
    sign = -sign;
  }
  return Math.round(pi * 1000000000);
}
console.log(approxPi(20000000));
