function mandelbrot(size) {
  var sum = 0;
  for (var y = 0; y < size; y++) {
    var ci = 2.0 * y / size - 1.0;
    for (var x = 0; x < size; x++) {
      var cr = 2.0 * x / size - 1.5;
      var zr = 0.0, zi = 0.0;
      var iter = 0;
      while (iter < 50) {
        var tr = zr * zr - zi * zi + cr;
        var ti = 2.0 * zr * zi + ci;
        zr = tr;
        zi = ti;
        if (zr * zr + zi * zi > 4.0) break;
        iter++;
      }
      if (iter === 50) sum++;
    }
  }
  return sum;
}
console.log(mandelbrot(600));
