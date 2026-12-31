// String / RegExp workload: regex tokenizer over a deterministic synthetic
// source-like document, keyword/string/number matching, and string builder replace.

function buildDoc(sections) {
  var parts = [];
  var words = ["alpha", "beta", "gamma", "delta", "epsilon", "func", "return", "if", "while", "var", "const", "module", "export", "class"];
  var s = 12345;
  for (var i = 0; i < sections; i++) {
    s = (s * 1103515245 + 12345) & 0x7fffffff;
    var w = words[s & 15];
    if ((i & 3) === 0) {
      parts.push("function " + w + "_" + i + "(x, y) { return (x * " + (i % 97) + " + y) / " + ((i % 13) + 1) + "; }");
    } else if ((i & 3) === 1) {
      parts.push('var s' + i + ' = "' + w + ':\\"quoted\\" value ' + (i * 7) + '";');
    } else if ((i & 3) === 2) {
      parts.push("if (x < " + (i % 50) + " && y >= " + (i % 23) + ") { total += " + w + "(" + i + "); }");
    } else {
      parts.push("/* comment " + w + " */ " + w + i + " = [" + (i % 9) + ", " + (i % 7) + ", " + (i % 5) + "];");
    }
  }
  return parts.join("\n");
}

var TOKEN_RE = /([A-Za-z_][A-Za-z0-9_]*)|(\d+(?:\.\d+)?)|("(?:[^"\\]|\\.)*")|([+\-*\/%=<>!&|]+)|(\s+)|([;,(){}\[\]])|(.)/g;

function tokenize(text) {
  var re = new RegExp(TOKEN_RE.source, "g");
  var ident = 0, num = 0, str = 0, op = 0, punct = 0, other = 0;
  var hash = 0;
  var m;
  while ((m = re.exec(text)) !== null) {
    if (m[1] !== undefined) {
      ident++;
      if (m[1] === "function" || m[1] === "return" || m[1] === "var") hash = (hash + 3) | 0;
    } else if (m[2] !== undefined) {
      num++;
      hash = (hash * 31 + m[2].length) | 0;
    } else if (m[3] !== undefined) {
      str++;
      hash = (hash + m[3].length * 7) | 0;
    } else if (m[4] !== undefined) {
      op++;
      hash = (hash ^ m[4].length) | 0;
    } else if (m[6] !== undefined) {
      punct++;
    } else if (m[7] !== undefined) {
      other++;
    }
    if (re.lastIndex === m.index) re.lastIndex++;
  }
  return ident + "," + num + "," + str + "," + op + "," + punct + "," + other + ":" + (hash | 0);
}

function buildAndReplace(doc, passes) {
  var total = 0;
  for (var p = 0; p < passes; p++) {
    var acc = "";
    var arr = doc.split("\n");
    for (var i = 0; i < arr.length; i++) {
      var line = arr[i];
      if ((i & 1) === 0) line = line.replace(/function\s+([A-Za-z_][A-Za-z0-9_]*)/g, "fn $1");
      if ((i & 3) === 1) line = line.replace(/"(?:[^"\\]|\\.)*"/g, '"x"');
      if ((i % 5) === 0) line = line.replace(/\b(\d+)\b/g, function (n) { return String((+n) + 1); });
      acc += line + "\n";
      total = (total + line.length) | 0;
    }
    total = (total + acc.length) | 0;
  }
  return total | 0;
}

function run() {
  var doc = buildDoc(1400);
  var tokHash = 0;
  for (var r = 0; r < 200; r++) {
    var res = tokenize(doc);
    tokHash = (tokHash + res.length) | 0;
    if (r === 0) var first = res;
  }
  var replaced = buildAndReplace(doc, 30);
  return first + "|len=" + doc.length + "|rep=" + replaced + "|h=" + tokHash;
}

var __log = typeof print === "function" ? print : function (s) { console.log(s); };
var __res = run();
if (__res !== "5950,2800,350,3850,7350,0:-95612850|len=65188|rep=3200400|h=7000") {
  throw new Error("string_regexp checksum mismatch: " + __res);
}
__log("string_regexp=" + __res);
