// 03_buffer_ops.js — Buffer alloc, concat, base64/hex encode+decode, indexOf
let checksum = 0;
const chunk = Buffer.from('The quick brown fox jumps over the lazy dog 0123456789! ');
for (let i = 0; i < 15000; i++) {
  const b = Buffer.concat([chunk, chunk, chunk, chunk]);
  const b64 = b.toString('base64');
  const dec = Buffer.from(b64, 'base64');
  const hex = dec.toString('hex');
  checksum = (checksum + dec.indexOf('lazy') + hex.length) | 0;
}
console.log(checksum);
