
import Ajv from "ajv";

const ajv = new Ajv({ allErrors: false });
const validate = ajv.compile({
  type: "object",
  properties: {
    id: { type: "integer", minimum: 0 },
    name: { type: "string", minLength: 2, maxLength: 64 },
    active: { type: "boolean" },
    score: { type: "number", minimum: 0, maximum: 100 },
    tags: { type: "array", items: { type: "string" }, maxItems: 10 },
  },
  required: ["id", "name", "active"],
  additionalProperties: false,
});

let valid = 0;
let invalid = 0;
for (let i = 0; i < 50000; i++) {
  const obj = {
    id: i,
    name: i % 10 === 0 ? "x" : "item_" + i,
    active: (i & 1) === 0,
    score: (i * 13) % 101,
    tags: ["t1", "t2"],
  };
  if (validate(obj)) valid++; else invalid++;
}
console.log(valid, invalid);
