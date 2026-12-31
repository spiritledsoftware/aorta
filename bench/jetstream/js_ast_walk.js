// AST / recursive tree-walk workload: tokenize + recursive-descent parse a
// generated expression program into AST nodes, then evaluate and walk the AST.

function Lexer(src) {
  this.src = src;
  this.pos = 0;
  this.len = src.length;
}

Lexer.prototype.next = function () {
  var s = this.src, n = this.len, p = this.pos;
  while (p < n) {
    var c = s.charCodeAt(p);
    if (c === 32 || c === 9 || c === 10 || c === 13) { p++; continue; }
    break;
  }
  if (p >= n) { this.pos = p; return { t: "eof", v: "" }; }
  var c = s.charAt(p);
  if (c >= "0" && c <= "9") {
    var q = p + 1;
    while (q < n && s.charAt(q) >= "0" && s.charAt(q) <= "9") q++;
    this.pos = q;
    return { t: "num", v: parseInt(s.slice(p, q), 10) };
  }
  if ((c >= "a" && c <= "z") || (c >= "A" && c <= "Z") || c === "_") {
    var q2 = p + 1;
    while (q2 < n) {
      var d = s.charAt(q2);
      if ((d >= "a" && d <= "z") || (d >= "A" && d <= "Z") || (d >= "0" && d <= "9") || d === "_") q2++;
      else break;
    }
    this.pos = q2;
    return { t: "id", v: s.slice(p, q2) };
  }
  this.pos = p + 1;
  return { t: c, v: c };
};

function Parser(src) {
  this.lex = new Lexer(src);
  this.tok = this.lex.next();
}

Parser.prototype.advance = function () {
  var cur = this.tok;
  this.tok = this.lex.next();
  return cur;
};

Parser.prototype.peek = function (t) {
  return this.tok.t === t;
};

Parser.prototype.expect = function (t) {
  if (this.tok.t !== t) throw new Error("expected " + t + " got " + this.tok.t);
  return this.advance();
};

Parser.prototype.parseProgram = function () {
  var stmts = [];
  while (!this.peek("eof")) {
    stmts.push(this.parseStmt());
  }
  return { type: "Program", body: stmts };
};

Parser.prototype.parseStmt = function () {
  if (this.peek("id") && this.tok.v === "var") {
    this.advance();
    var name = this.expect("id").v;
    this.expect("=");
    var init = this.parseExpr();
    this.expect(";");
    return { type: "VarDecl", name: name, init: init };
  }
  var expr = this.parseExpr();
  this.expect(";");
  return { type: "ExprStmt", expr: expr };
};

Parser.prototype.parseExpr = function () {
  return this.parseTernary();
};

Parser.prototype.parseTernary = function () {
  var cond = this.parseCompare();
  if (this.peek("?")) {
    this.advance();
    var a = this.parseExpr();
    this.expect(":");
    var b = this.parseTernary();
    return { type: "Cond", test: cond, consequent: a, alternate: b };
  }
  return cond;
};

Parser.prototype.parseCompare = function () {
  var left = this.parseAdd();
  while (this.peek("<") || this.peek(">")) {
    var op = this.advance().t;
    var right = this.parseAdd();
    left = { type: "Binary", op: op, left: left, right: right };
  }
  return left;
};

Parser.prototype.parseAdd = function () {
  var left = this.parseMul();
  while (this.peek("+") || this.peek("-")) {
    var op = this.advance().t;
    var right = this.parseMul();
    left = { type: "Binary", op: op, left: left, right: right };
  }
  return left;
};

Parser.prototype.parseMul = function () {
  var left = this.parseUnary();
  while (this.peek("*") || this.peek("/") || this.peek("%")) {
    var op = this.advance().t;
    var right = this.parseUnary();
    left = { type: "Binary", op: op, left: left, right: right };
  }
  return left;
};

Parser.prototype.parseUnary = function () {
  if (this.peek("-")) {
    this.advance();
    return { type: "Unary", op: "-", arg: this.parseUnary() };
  }
  if (this.peek("!")) {
    this.advance();
    return { type: "Unary", op: "!", arg: this.parseUnary() };
  }
  return this.parsePrimary();
};

Parser.prototype.parsePrimary = function () {
  if (this.peek("num")) {
    return { type: "Num", value: this.advance().v };
  }
  if (this.peek("id")) {
    var name = this.advance().v;
    if (this.peek("(")) {
      this.advance();
      var args = [];
      if (!this.peek(")")) {
        args.push(this.parseExpr());
        while (this.peek(",")) {
          this.advance();
          args.push(this.parseExpr());
        }
      }
      this.expect(")");
      return { type: "Call", name: name, args: args };
    }
    return { type: "Var", name: name };
  }
  if (this.peek("(")) {
    this.advance();
    var e = this.parseExpr();
    this.expect(")");
    return e;
  }
  throw new Error("unexpected token " + this.tok.t);
};

function evalNode(node, env) {
  switch (node.type) {
    case "Program": {
      var last = 0;
      for (var i = 0; i < node.body.length; i++) last = evalNode(node.body[i], env);
      return last;
    }
    case "VarDecl":
      env[node.name] = evalNode(node.init, env);
      return env[node.name];
    case "ExprStmt":
      return evalNode(node.expr, env);
    case "Num": return node.value;
    case "Var": return env[node.name] !== undefined ? env[node.name] : 1;
    case "Unary": {
      var v = evalNode(node.arg, env);
      return node.op === "-" ? -v : !v;
    }
    case "Binary": {
      var l = evalNode(node.left, env);
      var r = evalNode(node.right, env);
      switch (node.op) {
        case "+": return l + r;
        case "-": return l - r;
        case "*": return l * r;
        case "/": return (l / r) | 0;
        case "%": return l % r;
        case "<": return l < r;
        case ">": return l > r;
      }
      return 0;
    }
    case "Cond": return evalNode(node.test, env) ? evalNode(node.consequent, env) : evalNode(node.alternate, env);
    case "Call": {
      var a = node.args.length > 0 ? evalNode(node.args[0], env) : 0;
      var b = node.args.length > 1 ? evalNode(node.args[1], env) : 0;
      if (node.name === "max") return a > b ? a : b;
      if (node.name === "min") return a < b ? a : b;
      return (a + b) | 0;
    }
  }
  return 0;
}

function walkCount(node) {
  var count = 1;
  for (var k in node) {
    var v = node[k];
    if (v && typeof v === "object") {
      if (v instanceof Array) {
        for (var i = 0; i < v.length; i++) {
          if (v[i] && v[i].type) count += walkCount(v[i]);
        }
      } else if (v.type) {
        count += walkCount(v);
      }
    }
  }
  return count;
}

function makeSource(stmts) {
  var out = [];
  var s = 987654321;
  for (var i = 0; i < stmts; i++) {
    s = (s * 1103515245 + 12345) & 0x7fffffff;
    var a = s % 97;
    var b = (s >>> 7) % 53;
    var c = (s >>> 13) % 29;
    out.push("var v" + i + " = max(" + a + " + " + b + " * " + (c + 1) + ", " + (a - c) + ") " +
      (i % 3 === 0 ? "- min(v" + (i > 0 ? i - 1 : 0) + " % 17, " + (b + 3) + ")" : "+ v" + (i > 0 ? i - 1 : 0) + " / " + ((c % 5) + 2)) +
      (i % 5 === 0 ? " < 100 ? " + a + " + " + b + " : " + c + " * 2" : "") + ";");
  }
  return out.join("\n");
}

function run(rounds) {
  var src = makeSource(140);
  var checksum = 0;
  var nodes = 0;
  for (var r = 0; r < rounds; r++) {
    var p = new Parser(src);
    var ast = p.parseProgram();
    if (r === 0) nodes = walkCount(ast);
    var val = evalNode(ast, {});
    checksum = (checksum + ((val | 0) + r)) | 0;
  }
  return (checksum | 0) + ":" + nodes + ":" + src.length;
}

var __log = typeof print === "function" ? print : function (s) { console.log(s); };
var __res = run(360);
if (__res !== "202140:2055:7122") throw new Error("ast_walk checksum mismatch: " + __res);
__log("ast_walk=" + __res);
