// Numeric / TypedArray workload: 5-body N-body simulation using Float64Array
// (JetStream2 n-body kernel with fixed array layout).

var BODIES = 5;
var STRIDE = 7; // x,y,z,vx,vy,vz,mass

function run(steps) {
  var b = new Float64Array(BODIES * STRIDE);
  var i, o;
  var masses = [1.0, 0.001, 0.00028588598, 0.00004354486, 0.00005151399];
  var px = [0.0, 4.84143144246472090, 8.34336671824457987, 12.8943695621391310, 15.1111514016986312];
  var py = [0.0, -1.16032004402742839, 4.12479856412430479, -15.2235913861406081, -0.223307578892655734];
  var pz = [0.0, -0.103622044471123109, -0.403523417114321381, 1.08934498743249851, 1.83141740642365127];
  var vx = [0.0, 0.00166007664274403694, -0.00276775176008355362, 0.00147691654891435887, -0.000574253708452260168];
  var vy = [0.0, 0.00769901118419740425, -0.00544372439178882492, 0.00286066608686690381, -0.00299422705649456852];
  var vz = [0.0, -0.0000690460016972063023, 0.000123254705865008904, -0.0000965264045966243589, -0.0000426944618873587767];
  for (i = 0; i < BODIES; i++) {
    o = i * STRIDE;
    b[o] = px[i];
    b[o + 1] = py[i];
    b[o + 2] = pz[i];
    b[o + 3] = vx[i];
    b[o + 4] = vy[i];
    b[o + 5] = vz[i];
    b[o + 6] = masses[i] * 4.0 * Math.PI * Math.PI;
  }
  var dt = 0.01;
  var off = 0.0;
  for (i = 0; i < BODIES; i++) off += b[i * STRIDE + 3];
  b[3] = -off / b[6];

  var s = 0, i1, j, o1, o2, dx, dy, dz, d2, mag, ds;
  for (s = 0; s < steps; s++) {
    for (i1 = 0; i1 < BODIES; i1++) {
      o1 = i1 * STRIDE;
      for (j = i1 + 1; j < BODIES; j++) {
        o2 = j * STRIDE;
        dx = b[o1] - b[o2];
        dy = b[o1 + 1] - b[o2 + 1];
        dz = b[o1 + 2] - b[o2 + 2];
        d2 = dx * dx + dy * dy + dz * dz;
        mag = dt / (d2 * Math.sqrt(d2));
        ds = b[o2 + 6] * mag;
        b[o1 + 3] -= dx * ds;
        b[o1 + 4] -= dy * ds;
        b[o1 + 5] -= dz * ds;
        ds = b[o1 + 6] * mag;
        b[o2 + 3] += dx * ds;
        b[o2 + 4] += dy * ds;
        b[o2 + 5] += dz * ds;
      }
    }
    for (i1 = 0; i1 < BODIES; i1++) {
      o1 = i1 * STRIDE;
      b[o1] += dt * b[o1 + 3];
      b[o1 + 1] += dt * b[o1 + 4];
      b[o1 + 2] += dt * b[o1 + 5];
    }
  }
  var energy = 0.0;
  for (i1 = 0; i1 < BODIES; i1++) {
    o1 = i1 * STRIDE;
    energy += 0.5 * b[o1 + 6] * (b[o1 + 3] * b[o1 + 3] + b[o1 + 4] * b[o1 + 4] + b[o1 + 5] * b[o1 + 5]);
    for (j = i1 + 1; j < BODIES; j++) {
      o2 = j * STRIDE;
      dx = b[o1] - b[o2];
      dy = b[o1 + 1] - b[o2 + 1];
      dz = b[o1 + 2] - b[o2 + 2];
      energy -= (b[o1 + 6] * b[o2 + 6]) / Math.sqrt(dx * dx + dy * dy + dz * dz);
    }
  }
  return Math.round(energy * 1e6);
}

var __log = typeof print === "function" ? print : function (s) { console.log(s); };
var __energy = run(3200000);
if (__energy !== 275395562571) throw new Error("numeric_ta checksum mismatch: " + __energy);
__log("numeric_ta=" + __energy);
