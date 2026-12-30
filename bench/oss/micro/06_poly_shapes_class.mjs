
class A { constructor(v) { this.x = v; this.a = 1; } val() { return this.x + this.a; } }
class B { constructor(v) { this.b = 2; this.x = v; } val() { return this.x + this.b; } }
class C { constructor(v) { this.c = 3; this.d = 4; this.x = v; } val() { return this.x + this.c; } }
class D { constructor(v) { this.e = 5; this.f = 6; this.g = 7; this.x = v; } val() { return this.x + this.e; } }
const objs = new Array(200000);
for (let i = 0; i < 200000; i++) {
  const r = i & 3;
  objs[i] = r === 0 ? new A(i) : r === 1 ? new B(i) : r === 2 ? new C(i) : new D(i);
}
let sum = 0;
for (let pass = 0; pass < 5; pass++) {
  for (let i = 0; i < objs.length; i++) {
    sum = (sum + objs[i].x + objs[i].val()) | 0;
  }
}
console.log(objs.length, sum);
