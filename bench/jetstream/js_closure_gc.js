// Closure / GC pressure workload: allocation-heavy binary trees plus
// closure-heavy map/filter/reduce with short-lived functions and objects.

function TreeNode(left, right) {
  this.left = left;
  this.right = right;
}

function bottomUpTree(depth) {
  if (depth > 0) {
    return new TreeNode(bottomUpTree(depth - 1), bottomUpTree(depth - 1));
  }
  return new TreeNode(null, null);
}

function checkTree(node) {
  if (node.left === null) return 1;
  return 1 + checkTree(node.left) + checkTree(node.right);
}

function closureChurn(seed, n) {
  var total = 0;
  for (var i = 0; i < n; i++) {
    var k = (seed + i) | 0;
    var f = (function (base) {
      return function (x) {
        return ((x * 31 + base) ^ (base >>> 2)) | 0;
      };
    })(k);
    var g = (function (base2) {
      return function (x) {
        return ((x + base2) * 17) | 0;
      };
    })(k & 1023);
    total = (total + f(i & 7) + g(i & 15)) | 0;
  }
  return total | 0;
}

function makeFiltered(seed, n) {
  var arr = new Array(n);
  for (var i = 0; i < n; i++) arr[i] = (i * 1103515245 + seed) | 0;
  var threshold = (seed & 255) - 128;
  var mapped = arr.map(function (x) { return (x ^ (x >>> 5)) | 0; });
  var kept = mapped.filter(function (x) { return (x & 1) === 0 && x > threshold; });
  var sum = kept.reduce(function (a, x) { return (a + x) | 0; }, 0);
  return sum | 0;
}

function run() {
  var checksum = 0;
  var maxDepth = 15;
  var rounds = 36;
  for (var r = 0; r < rounds; r++) {
    var d = maxDepth - 2 + (r & 1);
    var tree = bottomUpTree(d);
    checksum = (checksum + checkTree(tree) + r) | 0;
  }
  for (var c = 0; c < 120; c++) {
    checksum = (checksum + closureChurn(c * 97 + 13, 20000)) | 0;
  }
  for (var m = 0; m < 140; m++) {
    checksum = (checksum + makeFiltered(m * 7919 + 5, 2048)) | 0;
  }
  return checksum | 0;
}

var __log = typeof print === "function" ? print : function (s) { console.log(s); };
var __h = run();
if (__h !== 1968659336) throw new Error("closure_gc checksum mismatch: " + __h);
__log("closure_gc=" + __h);
