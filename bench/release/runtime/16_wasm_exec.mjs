// 16_wasm_exec.mjs — WebAssembly.instantiate + 400k-iteration i32 summation kernel
const wasmBytes = new Uint8Array([0, 97, 115, 109, 1, 0, 0, 0, 1, 6, 1, 96, 1, 127, 1, 127, 3, 2, 1, 0, 7, 7, 1, 3, 115, 117, 109, 0, 0, 10, 30, 1, 28, 1, 2, 127, 3, 64, 32, 1, 32, 2, 106, 33, 1, 32, 2, 65, 1, 106, 34, 2, 32, 0, 73, 13, 0, 11, 32, 1, 11]);
const { instance } = await WebAssembly.instantiate(wasmBytes);
const { sum } = instance.exports;
let total = 0;
for (let i = 0; i < 20; i++) {
  total = (total + sum(20000)) | 0;
}
console.log(total);
