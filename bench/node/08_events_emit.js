// 08_events_emit.js — EventEmitter emit throughput (1,000,000 events)
const { EventEmitter } = require('node:events');
const ee = new EventEmitter();
let acc = 0;
ee.on('tick', (a, b) => {
  acc = (acc + a + b) | 0;
});
for (let i = 0; i < 1000000; i++) {
  ee.emit('tick', i, 1);
}
console.log(acc);
