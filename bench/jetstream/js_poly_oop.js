// Polymorphic OOP / megamorphic inline-cache workload (8 distinct object shapes).
// Cycles virtual method dispatch and property access across 8 unrelated shapes.

function ShapeA(v) { this.a = v | 0; this.b = (v ^ 0x1f) | 0; }
ShapeA.prototype.step = function (x) {
  this.a = (this.a + x + this.b) | 0;
  this.b = (this.b ^ (this.a >>> 3)) | 0;
  return (this.a + this.b) | 0;
};

function ShapeB(v) { this.p = (v * 3) | 0; this.q = (v + 7) | 0; this.r = (v ^ 0x55) | 0; }
ShapeB.prototype.step = function (x) {
  this.p = (this.p - x + this.r) | 0;
  this.q = (this.q ^ (this.p << 1)) | 0;
  this.r = (this.r + (this.q >>> 2)) | 0;
  return (this.p + this.q + this.r) | 0;
};

function ShapeC(v) { this.top = (v | 0); this.left = (v + 1) | 0; this.right = (v - 1) | 0; this.depth = (v & 15); }
ShapeC.prototype.step = function (x) {
  var t = (this.top ^ (this.left * 5)) | 0;
  this.left = (this.left + x + t) | 0;
  this.right = (this.right - (t >>> 4)) | 0;
  this.depth = (this.depth + 1) & 31;
  this.top = (t + this.right + this.depth) | 0;
  return this.top;
};

function ShapeD(v) { this.m0 = (v | 0); this.m1 = (v * 7) | 0; this.m2 = (v ^ 0xaa) | 0; this.m3 = (v + 13) | 0; this.m4 = (v - 5) | 0; }
ShapeD.prototype.step = function (x) {
  this.m0 = (this.m0 + this.m1 + x) | 0;
  this.m1 = (this.m1 ^ (this.m2 >>> 1)) | 0;
  this.m2 = (this.m2 + this.m3) | 0;
  this.m3 = (this.m3 - (this.m4 >>> 2)) | 0;
  this.m4 = (this.m4 + (this.m0 & 255)) | 0;
  return (this.m0 ^ this.m2 ^ this.m4) | 0;
};

function ShapeE(v) { this.x = (v | 0); this.y = (v + 2) | 0; this.z = (v - 2) | 0; this.w = (v * 11) | 0; this.u = (v ^ 0x33) | 0; }
ShapeE.prototype.step = function (x) {
  var t = (this.x + this.y + this.z + this.w + this.u + x) | 0;
  this.x = (this.y ^ t) | 0;
  this.y = (this.z + (t >>> 1)) | 0;
  this.z = (this.w - (t >>> 2)) | 0;
  this.w = (this.u ^ (t << 1)) | 0;
  this.u = (this.x + this.w) | 0;
  return (t + this.u) | 0;
};

function ShapeF(v) { this.count = (v & 1023); this.acc = (v | 0); }
ShapeF.prototype.step = function (x) {
  this.count = (this.count + 1) & 1023;
  this.acc = (this.acc + ((x ^ this.count) * 3)) | 0;
  return this.acc;
};

function ShapeG(v) { this.lo = (v | 0); this.hi = ((v * 17) | 0); this.mid = ((v * 5) | 0); this.tag = (v & 7); this.flags = (v ^ 0x77) | 0; this.seq = (v + 29) | 0; }
ShapeG.prototype.step = function (x) {
  this.lo = (this.lo + this.mid + x) | 0;
  this.hi = (this.hi ^ (this.lo >>> 2)) | 0;
  this.mid = (this.mid + (this.hi & 1023)) | 0;
  this.tag = (this.tag + 1) & 7;
  this.flags = (this.flags + this.seq) | 0;
  this.seq = (this.seq ^ (this.flags >>> 3)) | 0;
  return (this.lo + this.hi + this.mid + this.flags) | 0;
};

function ShapeH(v) { this.v = v | 0; this.k = 0; }
ShapeH.prototype.step = function (x) {
  this.k = (this.k + 1) | 0;
  this.v = (this.v + ((x * (this.k & 31)) | 0)) | 0;
  return this.v;
};

function run() {
  var ctors = [ShapeA, ShapeB, ShapeC, ShapeD, ShapeE, ShapeF, ShapeG, ShapeH];
  var n = 8192;
  var objs = new Array(n);
  for (var i = 0; i < n; i++) {
    objs[i] = new ctors[i & 7]((i * 2654435761) | 0);
  }
  var checksum = 0;
  var rounds = 3200;
  for (var r = 0; r < rounds; r++) {
    var x = (r * 37 + 11) | 0;
    for (var j = 0; j < n; j++) {
      checksum = (checksum + objs[j].step(x)) | 0;
    }
  }
  return checksum | 0;
}

var __log = typeof print === "function" ? print : function (s) { console.log(s); };
var h = run();
if (h !== 832219145) throw new Error("poly_oop checksum mismatch: " + h);
__log("poly_oop=" + h);
