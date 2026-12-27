// Tests del codec de ChirpStack. Correr con: node chirpstack/tests/test_codec.js
const assert = require("assert");
const fs = require("fs");
const path = require("path");
const vm = require("vm");

const CODEC = path.join(__dirname, "..", "codec.js");
const { decodeUplink } = require(CODEC);

// El mismo mensaje de referencia que usan los tests del firmware y del worker.
const GOLDEN = path.join(__dirname, "../../test/fixtures/lorawan.v1/all_valid.hex");
const golden = () => [...Buffer.from(fs.readFileSync(GOLDEN, "utf8").trim(), "hex")];
const decode = (bytes, fPort = 1) => decodeUplink({ fPort, bytes });

const GOLDEN_VALUES = {
  tension_l1_v: 231.5, tension_l2_v: 230.3, tension_l3_v: 229.8,
  tension_l12_v: 400.3, tension_l23_v: 401.5, tension_l31_v: 399.8,
  corriente_l1_a: 18.5, corriente_l2_a: 18, corriente_l3_a: 17.25,
  frecuencia_hz: 50.02, potencia_activa_kw: 12.5, energia_activa_kwh: 12345.68,
};

let corridos = 0;
function caso(nombre, fn) {
  fn();
  corridos++;
  console.log("ok   " + nombre);
}

caso("el mensaje de referencia da los 12 canales", () => {
  const r = decode(golden());
  assert.deepStrictEqual(r.data, GOLDEN_VALUES);
  assert.deepStrictEqual(r.warnings, []);
  assert.strictEqual(r.errors, undefined);
});

caso("un canal invalido no aparece, y los demas conservan su posicion", () => {
  const b = golden();
  b[11] &= ~0x01;                 // bit 0: tension L1
  const r = decode(b);
  const { tension_l1_v, ...resto } = GOLDEN_VALUES;
  assert.deepStrictEqual(r.data, resto);
  assert.strictEqual(r.warnings.length, 1);
  assert.match(r.warnings[0], /tension_l1_v/);
});

caso("sin ningun canal valido devuelve errors, sin data", () => {
  const b = golden();
  b[10] = b[11] = 0;
  const r = decode(b);
  assert.strictEqual(r.data, undefined);
  assert.strictEqual(r.errors.length, 1);
});

caso("un cero medido es un valor valido", () => {
  const b = golden();
  b[24] = b[25] = b[26] = 0;      // corriente L1
  assert.strictEqual(decode(b).data.corriente_l1_a, 0);
});

caso("la potencia puede ser negativa", () => {
  const b = golden();
  b.splice(35, 3, 0xff, 0xff, 0xff);
  assert.strictEqual(decode(b).data.potencia_activa_kw, -0.001);
  b.splice(35, 3, 0x80, 0x00, 0x00);
  assert.strictEqual(decode(b).data.potencia_activa_kw, -8388.608);
});

caso("la energia usa los 32 bits sin volverse negativa", () => {
  const b = golden();
  b.splice(38, 4, 0xff, 0xff, 0xff, 0xff);
  assert.strictEqual(decode(b).data.energia_activa_kwh, 42949672.95);
});

caso("rechaza largo, version, puerto y mascara desconocidos", () => {
  const version = golden();
  version[0] = 2;
  const mascara = golden();
  mascara[10] |= 0x10;            // bit 12: canal que esta version no define
  for (const r of [decode([]), decode(golden().slice(0, 41)), decode([...golden(), 0]),
    decode(version), decode(golden(), 2), decode(mascara)]) {
    assert.strictEqual(r.data, undefined);
    assert.strictEqual(r.errors.length, 1);
  }
});

caso("funciona sin module, como en ChirpStack", () => {
  const contexto = vm.createContext({ entrada: { fPort: 1, bytes: golden() } });
  vm.runInContext(fs.readFileSync(CODEC, "utf8"), contexto);
  const salida = vm.runInContext("JSON.stringify(decodeUplink(entrada).data)", contexto);
  assert.deepStrictEqual(JSON.parse(salida), GOLDEN_VALUES);
});

console.log(corridos + " casos ok");
